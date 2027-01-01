#include "usbwire.h"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <string>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

using namespace UsbWire;

static constexpr uint32_t BLOCK = 512;
static constexpr uint32_t CBW_SIZE = 31;

static const std::vector<uint8_t> DEVICE {
    18, 1, 0x00, 0x02, 0, 0, 0, 64, 0x09, 0x12, 0x01, 0x00, 0x00, 0x01, 1, 2, 3, 1,
};

static const std::vector<uint8_t> CONFIG {
    9, 2, 32, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 2, 8, 6, 0x50, 0,
    7, 5, 0x81, 2, 0x00, 0x02, 0,
    7, 5, 0x02, 2, 0x00, 0x02, 0,
};

struct Waiting
{
    uint32_t number;
    uint32_t length;
};

class Stick
{
public:
    Stick(int fd, uint8_t *disk, uint64_t size, std::string control)
        : m_Fd(fd)
        , m_Disk(disk)
        , m_Blocks(uint32_t(size / BLOCK))
        , m_Control(std::move(control))
    {
    }

    void serve()
    {
        uint8_t head[HEAD_SIZE];
        while (take(head, sizeof(head))) {
            Command command;
            if (!readCommand(head, command)) {
                printf("stick: bad packet\n");
                return;
            }
            if (command.kind == Unlink) {
                unlink(command);
                continue;
            }
            std::vector<uint8_t> data(command.in ? 0 : command.length);
            if (!take(data.data(), data.size())) {
                return;
            }
            if (command.endpoint == 0) {
                control(command, data);
            }
            else if (command.in) {
                m_Reads.push_back({ command.number, command.length });
                pump();
            }
            else {
                write(command, data);
                pump();
            }
        }
    }

private:
    enum State
    {
        Ready,
        DataIn,
        DataOut,
        Status,
        Hung,
    };

    bool take(uint8_t *to, size_t size)
    {
        while (size > 0) {
            ssize_t count = recv(m_Fd, to, size, 0);
            if (count <= 0) {
                return false;
            }
            to += count;
            size -= size_t(count);
        }
        return true;
    }

    void say(const uint8_t *from, size_t size)
    {
        while (size > 0) {
            ssize_t count = send(m_Fd, from, size, MSG_NOSIGNAL);
            if (count <= 0) {
                return;
            }
            from += count;
            size -= size_t(count);
        }
    }

    void answer(uint32_t number, int32_t status, const uint8_t *data, uint32_t size, bool in)
    {
        std::vector<uint8_t> all(HEAD_SIZE);
        writeSubmitAnswer(all.data(), number, status, size);
        if (in && size > 0) {
            all.insert(all.end(), data, data + size);
        }
        say(all.data(), all.size());
    }

    bool flag(const char *name)
    {
        std::string path = m_Control + '/' + name;
        return ::unlink(path.c_str()) == 0;
    }

    bool badSpot(uint32_t from, uint32_t count)
    {
        FILE *file = fopen((m_Control + "/bad").c_str(), "re");
        unsigned spot = 0;
        bool bad = file && fscanf(file, "%u", &spot) == 1 && spot >= from && spot < from + count;
        if (file) {
            fclose(file);
        }
        return bad;
    }

    void unlink(const Command &command)
    {
        auto found = std::find_if(m_Reads.begin(), m_Reads.end(), [&](const Waiting &one) { return one.number == command.target; });
        uint8_t head[HEAD_SIZE];
        bool there = found != m_Reads.end();
        if (there) {
            m_Reads.erase(found);
        }
        printf("stick: unlink %s\n", there ? "done" : "too late");
        writeUnlinkAnswer(head, command.number, there ? -ECONNRESET : 0);
        say(head, sizeof(head));
    }

    void control(const Command &command, const std::vector<uint8_t> &)
    {
        const uint8_t *setup = command.setup;
        std::vector<uint8_t> reply;
        bool good = true;
        uint16_t value = uint16_t(setup[2] | setup[3] << 8);
        if (setup[0] == 0x80 && setup[1] == 6) {
            switch (value >> 8) {
            case 1:
                reply = DEVICE;
                break;
            case 2:
                reply = CONFIG;
                break;
            case 3:
                reply = text(value & 0xff);
                break;
            default:
                good = false;
            }
        }
        else if (setup[0] == 0xa1 && setup[1] == 0xfe) {
            reply = { 0 };
        }
        else if (setup[0] == 0x80 && setup[1] == 8) {
            reply = { 1 };
        }
        else if ((setup[0] & 0x80) && setup[1] == 0) {
            reply = { 0, 0 };
        }
        else if (setup[0] == 0x21 && setup[1] == 0xff) {
            printf("stick: bulk reset\n");
            m_State = Ready;
            m_StalledIn = m_StalledOut = false;
            m_Data.clear();
        }
        else if (setup[0] == 0x00 && setup[1] == 9) {
            printf("stick: configured\n");
            m_State = Ready;
            m_StalledIn = m_StalledOut = false;
            m_Data.clear();
        }
        else if (setup[0] == 0x02 && setup[1] == 1) {
            (setup[4] & 0x80 ? m_StalledIn : m_StalledOut) = false;
        }
        else if (setup[1] != 9 && setup[1] != 11 && setup[1] != 1 && setup[1] != 3) {
            good = false;
        }
        reply.resize(std::min<size_t>(reply.size(), command.length));
        answer(command.number, good ? 0 : -EPIPE, reply.data(), command.in ? uint32_t(reply.size()) : command.length, command.in);
        pump();
    }

    static std::vector<uint8_t> text(int number)
    {
        if (number == 0) {
            return { 4, 3, 0x09, 0x04 };
        }
        const char *words = number == 1 ? "Test" : number == 2 ? "Software Stick" : "RZ0000000001";
        std::vector<uint8_t> all { uint8_t(2 + 2 * strlen(words)), 3 };
        for (const char *letter = words; *letter; letter++) {
            all.push_back(uint8_t(*letter));
            all.push_back(0);
        }
        return all;
    }

    void write(const Command &command, const std::vector<uint8_t> &data)
    {
        if (m_StalledOut) {
            answer(command.number, -EPIPE, nullptr, 0, false);
            return;
        }
        if (m_State == DataOut) {
            size_t part = std::min<size_t>(data.size(), m_Left);
            if (m_To) {
                memcpy(m_To, data.data(), part);
                m_To += part;
            }
            m_Left -= uint32_t(part);
            if (m_Left == 0) {
                m_State = Status;
            }
        }
        else if (data.size() == CBW_SIZE && read32(data.data()) == 0x55534243) {
            order(data.data());
        }
        else {
            printf("stick: %zu unexpected bytes\n", data.size());
            m_StalledIn = m_StalledOut = true;
            answer(command.number, -EPIPE, nullptr, 0, false);
            return;
        }
        answer(command.number, 0, nullptr, uint32_t(data.size()), false);
    }

    void fail(uint8_t sense, uint8_t code)
    {
        m_Failed = true;
        m_Sense = sense;
        m_Code = code;
    }

    void order(const uint8_t *block)
    {
        memcpy(m_Tag, block + 4, 4);
        m_Expected = uint32_t(block[8] | block[9] << 8 | block[10] << 16) | uint32_t(block[11]) << 24;
        bool in = block[12] & 0x80;
        const uint8_t *scsi = block + 15;
        uint32_t from = read32(scsi + 2);
        uint32_t count = read16(scsi + 7);
        bool stall = false;
        m_Failed = false;
        m_Data.clear();
        m_From = nullptr;
        m_To = nullptr;
        m_Left = 0;
        m_Sent = 0;

        switch (scsi[0]) {
        case 0x00:
        case 0x1b:
        case 0x1e:
        case 0x35:
            break;
        case 0x03:
            m_Data.assign(18, 0);
            m_Data[0] = 0x70;
            m_Data[2] = m_Sense;
            m_Data[7] = 10;
            m_Data[12] = m_Code;
            m_Sense = m_Code = 0;
            break;
        case 0x12:
            if (scsi[1] & 1) {
                fail(5, 0x24);
                stall = true;
                break;
            }
            m_Data.assign(36, ' ');
            m_Data[0] = 0;
            m_Data[1] = 0x80;
            m_Data[2] = 4;
            m_Data[3] = 2;
            m_Data[4] = 31;
            m_Data[5] = m_Data[6] = m_Data[7] = 0;
            memcpy(&m_Data[8], "Test    Software Stick  1.00", 28);
            break;
        case 0x1a:
            m_Data = { 3, 0, 0, 0 };
            break;
        case 0x25:
            m_Data.resize(8);
            write32(&m_Data[0], m_Blocks - 1);
            write32(&m_Data[4], BLOCK);
            break;
        case 0x28:
            if (uint64_t(from) + count > m_Blocks) {
                fail(5, 0x21);
                stall = true;
            }
            else if (badSpot(from, count)) {
                printf("stick: bad spot\n");
                fail(3, 0x11);
                stall = true;
            }
            else if (flag("hang")) {
                printf("stick: silent from now on\n");
                m_State = Hung;
                return;
            }
            else {
                m_From = m_Disk + uint64_t(from) * BLOCK;
                m_Left = count * BLOCK;
            }
            break;
        case 0x2a:
            if (uint64_t(from) + count > m_Blocks) {
                fail(5, 0x21);
            }
            else {
                m_To = m_Disk + uint64_t(from) * BLOCK;
            }
            break;
        default:
            fail(5, 0x20);
            stall = true;
        }

        if (m_Expected == 0) {
            m_State = Status;
        }
        else if (in) {
            if (!m_From) {
                m_From = m_Data.data();
                m_Left = uint32_t(std::min<size_t>(m_Data.size(), m_Expected));
            }
            m_Left = std::min(m_Left, m_Expected);
            m_State = DataIn;
            if (stall) {
                m_StalledIn = true;
                m_State = Status;
            }
        }
        else {
            m_Left = m_Expected;
            m_State = DataOut;
        }
    }

    void pump()
    {
        while (!m_Reads.empty()) {
            Waiting one = m_Reads.front();
            if (m_StalledIn) {
                m_Reads.pop_front();
                answer(one.number, -EPIPE, nullptr, 0, true);
            }
            else if (m_State == DataIn) {
                uint32_t part = std::min(one.length, m_Left);
                m_Reads.pop_front();
                answer(one.number, 0, m_From, part, true);
                m_From += part;
                m_Left -= part;
                m_Sent += part;
                if (part < one.length || m_Sent == m_Expected) {
                    m_State = Status;
                }
            }
            else if (m_State == Status) {
                uint8_t status[13] = { 'U', 'S', 'B', 'S', m_Tag[0], m_Tag[1], m_Tag[2], m_Tag[3] };
                uint32_t rest = m_To ? 0 : m_Expected - std::min(m_Expected, m_Sent);
                status[8] = uint8_t(rest);
                status[9] = uint8_t(rest >> 8);
                status[10] = uint8_t(rest >> 16);
                status[11] = uint8_t(rest >> 24);
                status[12] = m_Failed;
                m_Reads.pop_front();
                answer(one.number, 0, status, std::min<uint32_t>(one.length, 13), true);
                m_State = Ready;
            }
            else {
                return;
            }
        }
    }

    int m_Fd;
    uint8_t *m_Disk;
    uint32_t m_Blocks;
    std::string m_Control;
    std::deque<Waiting> m_Reads;
    State m_State = Ready;
    bool m_StalledIn = false;
    bool m_StalledOut = false;
    bool m_Failed = false;
    uint8_t m_Sense = 0;
    uint8_t m_Code = 0;
    uint8_t m_Tag[4] = {};
    uint32_t m_Expected = 0;
    uint32_t m_Left = 0;
    uint32_t m_Sent = 0;
    const uint8_t *m_From = nullptr;
    uint8_t *m_To = nullptr;
    std::vector<uint8_t> m_Data;
};

int main(int count, char **words)
{
    setvbuf(stdout, nullptr, _IOLBF, 0);
    if (count != 4) {
        fprintf(stderr, "stick <port> <disk file> <control folder>\n");
        return 2;
    }
    int disk = open(words[2], O_RDWR | O_CLOEXEC);
    struct stat info = {};
    if (disk < 0 || fstat(disk, &info) != 0) {
        perror("disk file");
        return 2;
    }
    void *memory = mmap(nullptr, size_t(info.st_size), PROT_READ | PROT_WRITE, MAP_SHARED, disk, 0);
    if (memory == MAP_FAILED) {
        perror("disk file");
        return 2;
    }

    int door = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    int on = 1;
    setsockopt(door, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_port = htons(uint16_t(atoi(words[1])));
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(door, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0 || listen(door, 1) != 0) {
        perror("port");
        return 2;
    }
    printf("stick: waiting\n");
    for (;;) {
        int fd = accept4(door, nullptr, nullptr, SOCK_CLOEXEC);
        if (fd < 0) {
            continue;
        }
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
        uint8_t ask[ASK_SIZE];
        Ask one;
        if (recv(fd, ask, sizeof(ask), MSG_WAITALL) == ssize_t(sizeof(ask)) && readAsk(ask, one)) {
            Identity identity;
            identity.path = "/sys/devices/software/" + one.busid;
            identity.busid = one.busid;
            identity.bus = 1;
            identity.device = 2;
            identity.speed = 3;
            identity.vendor = 0x1209;
            identity.product = 0x0001;
            identity.release = 0x0100;
            identity.configuration = 1;
            identity.configurations = 1;
            identity.interfaces = 1;
            uint8_t told[TELL_SIZE];
            writeImport(told, 0, identity);
            if (send(fd, told, sizeof(told), MSG_NOSIGNAL) == ssize_t(sizeof(told))) {
                printf("stick: plugged in\n");
                Stick(fd, static_cast<uint8_t *>(memory), uint64_t(info.st_size), words[3]).serve();
                printf("stick: pulled out\n");
            }
        }
        close(fd);
    }
}
