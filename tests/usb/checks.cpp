#include "fakeport.h"
#include "usbengine.h"
#include "usbscout.h"
#include "usbtls.h"
#include "usbwire.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fcntl.h>
#include <poll.h>
#include <random>
#include <sys/socket.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

using namespace UsbWire;
using Clock = std::chrono::steady_clock;

static int s_Good = 0;
static int s_Bad = 0;
static const char *s_Part = "";

static void check(bool good, const char *what, int line)
{
    (good ? s_Good : s_Bad)++;
    if (!good) {
        printf("FAIL  %s: %s (line %d)\n", s_Part, what, line);
    }
}

#define CHECK(what) check((what), #what, __LINE__)
#define ANSWER(one, number, status) expect((one), (number), (status), __LINE__)
#define CALLS(rig, ...) called((rig).device.said(), { __VA_ARGS__ }, __LINE__)

static long long since(Clock::time_point then)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - then).count();
}

static std::vector<uint8_t> submit(uint32_t number, bool in, uint32_t endpoint, uint32_t length, uint32_t flags = 0,
                                   std::vector<uint8_t> setup = std::vector<uint8_t>(8), uint32_t packets = 0)
{
    std::vector<uint8_t> head(HEAD_SIZE);
    write32(&head[0], Submit);
    write32(&head[4], number);
    write32(&head[8], 0x00010005);
    write32(&head[12], in);
    write32(&head[16], endpoint);
    write32(&head[20], flags);
    write32(&head[24], length);
    write32(&head[32], packets);
    memcpy(&head[40], setup.data(), 8);
    return head;
}

static std::vector<uint8_t> unlinking(uint32_t number, uint32_t target)
{
    std::vector<uint8_t> head(HEAD_SIZE);
    write32(&head[0], Unlink);
    write32(&head[4], number);
    write32(&head[20], target);
    return head;
}

static std::vector<uint8_t> asking(const std::string &busid, uint16_t version = VERSION, uint16_t code = ASK_IMPORT)
{
    std::vector<uint8_t> ask(ASK_SIZE);
    write16(&ask[0], version);
    write16(&ask[2], code);
    memcpy(&ask[8], busid.data(), std::min<size_t>(busid.size(), BUSID_SIZE));
    return ask;
}

struct Answer
{
    uint32_t kind = 0;
    uint32_t number = 0;
    int32_t status = 0;
    uint32_t actual = 0;
    uint32_t packets = 0;
    uint32_t errors = 0;
};

static void expect(const Answer &one, uint32_t number, int32_t status, int line)
{
    bool good = one.number == number && one.status == status;
    check(good, "the answer", line);
    if (!good) {
        printf("      got number %u, status %d, not number %u, status %d\n", one.number, one.status, number, status);
    }
}

static void called(const std::vector<std::string> &calls, const std::vector<std::string> &wanted, int line)
{
    check(calls == wanted, "the calls to the device", line);
    if (calls != wanted) {
        for (const std::string &one : calls) {
            printf("      called: %s\n", one.c_str());
        }
    }
}

class Rig
{
public:
    explicit Rig(bool greet = true, int greetingLimit = 30000)
        : m_Greet(greet)
    {
        int pair[2];
        if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair) != 0) {
            abort();
        }
        m_Peer = pair[0];
        m_Pipe.reset(new UsbFdPipe(pair[1]));
        m_Port.reset(new FakePort(device));
        m_Engine.reset(new UsbEngine(*m_Port, *m_Pipe, stop, "1-2"));
        m_Engine->setGreetingLimit(greetingLimit);
        m_Engine->onStarted([this]() { started++; });
    }

    ~Rig()
    {
        stop.ring();
        finish();
        if (m_Peer >= 0) {
            close(m_Peer);
        }
    }

    void start()
    {
        m_Thread = std::thread([this]() {
            end = m_Engine->run();
            settled = m_Engine->settled();
            done.ring();
        });
        if (m_Greet) {
            tell(asking("1-2"));
            std::vector<uint8_t> answer(TELL_SIZE);
            CHECK(hear(answer.data(), answer.size()));
            CHECK(read16(&answer[2]) == TELL_IMPORT);
            CHECK(started == 0);
        }
    }

    bool tell(const std::vector<uint8_t> &bytes)
    {
        size_t at = 0;
        Clock::time_point then = Clock::now();
        while (at < bytes.size()) {
            ssize_t count = send(m_Peer, bytes.data() + at, bytes.size() - at, MSG_NOSIGNAL | MSG_DONTWAIT);
            if (count > 0) {
                at += size_t(count);
                then = Clock::now();
                continue;
            }
            if ((errno != EAGAIN && errno != EINTR) || done.rung() || since(then) > 10000) {
                return false;
            }
            pollfd one { m_Peer, POLLOUT, 0 };
            poll(&one, 1, 50);
        }
        return true;
    }

    bool hear(uint8_t *to, size_t size, int patience = 5000)
    {
        size_t at = 0;
        while (at < size) {
            pollfd one { m_Peer, POLLIN, 0 };
            if (poll(&one, 1, patience) <= 0) {
                return false;
            }
            ssize_t count = recv(m_Peer, to + at, size - at, 0);
            if (count <= 0) {
                return false;
            }
            at += size_t(count);
        }
        return true;
    }

    void drain()
    {
        uint8_t piece[65536];
        pollfd one { m_Peer, POLLIN, 0 };
        if (poll(&one, 1, 5) > 0 && recv(m_Peer, piece, sizeof(piece), MSG_DONTWAIT) <= 0) {
            usleep(1000);
        }
    }

    bool quiet(int milliseconds)
    {
        pollfd one { m_Peer, POLLIN, 0 };
        return poll(&one, 1, milliseconds) == 0;
    }

    Answer answer(std::vector<uint8_t> *data = nullptr)
    {
        uint8_t head[HEAD_SIZE] = {};
        Answer one;
        if (!hear(head, sizeof(head))) {
            return one;
        }
        one.kind = read32(head);
        one.number = read32(head + 4);
        one.status = int32_t(read32(head + 20));
        one.actual = read32(head + 24);
        one.packets = read32(head + 32);
        one.errors = read32(head + 36);
        if (data) {
            data->resize(one.actual);
            CHECK(hear(data->data(), data->size()));
        }
        return one;
    }

    void hangUp()
    {
        close(m_Peer);
        m_Peer = -1;
    }

    bool finish(int patience = 6000)
    {
        if (!m_Thread.joinable()) {
            return true;
        }
        bool inTime = done.wait(patience);
        if (!inTime) {
            stop.ring();
        }
        m_Thread.join();
        return inTime;
    }

    size_t mostHeld() const { return m_Engine->mostHeld(); }

    FakeDevice device;
    UsbBell stop;
    UsbBell done;
    std::atomic_int started { 0 };
    UsbEngine::End end = UsbEngine::Broken;
    bool settled = false;

private:
    int m_Peer = -1;
    bool m_Greet;
    std::unique_ptr<UsbFdPipe> m_Pipe;
    std::unique_ptr<FakePort> m_Port;
    std::unique_ptr<UsbEngine> m_Engine;
    std::thread m_Thread;
};

static std::vector<uint8_t> pattern(size_t size, uint32_t seed)
{
    std::vector<uint8_t> bytes(size);
    std::mt19937 random(seed);
    for (uint8_t &one : bytes) {
        one = uint8_t(random());
    }
    return bytes;
}

static void wire()
{
    s_Part = "wire";
    for (const char *good : { "1-2", "1-2.3", "12-14.1.2.3" }) {
        CHECK(goodBusid(good));
    }
    for (const char *bad : { "", "1", "1-", "-1", "1-2.", "1-2..3", "a-1", "1-2/..", "usb1", "1-2 ", "1111111111-22222222222.33333333333" }) {
        CHECK(!goodBusid(bad));
    }

    Identity one;
    one.path = "/sys/x";
    one.busid = "1-2";
    one.bus = 1;
    one.device = 5;
    one.speed = 3;
    one.vendor = 0x1234;
    one.product = 0x5678;
    one.release = 0x0100;
    one.deviceClass = 1;
    one.deviceSubClass = 2;
    one.deviceProtocol = 3;
    one.configuration = 4;
    one.configurations = 5;
    one.interfaces = 6;
    std::vector<uint8_t> told(TELL_SIZE);
    writeImport(told.data(), 0, one);
    CHECK(TELL_SIZE == 320);
    const uint8_t start[] = { 1, 0x11, 0, 3, 0, 0, 0, 0, '/', 's', 'y', 's', '/', 'x', 0 };
    CHECK(memcmp(told.data(), start, sizeof(start)) == 0);
    CHECK(memcmp(&told[264], "1-2", 4) == 0);
    const uint8_t tail[] = { 0, 0, 0, 1, 0, 0, 0, 5, 0, 0, 0, 3, 0x12, 0x34, 0x56, 0x78, 1, 0, 1, 2, 3, 4, 5, 6 };
    CHECK(memcmp(&told[296], tail, sizeof(tail)) == 0);

    uint8_t head[HEAD_SIZE];
    writeSubmitAnswer(head, 0x01020304, -EPIPE, 513);
    const uint8_t expected[] = { 0, 0, 0, 3, 1, 2, 3, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 0xff, 0xe0, 0, 0, 2, 1 };
    CHECK(memcmp(head, expected, sizeof(expected)) == 0);
    writeUnlinkAnswer(head, 9, -ECONNRESET);
    CHECK(read32(head) == 4 && read32(head + 4) == 9 && int32_t(read32(head + 20)) == -104);

    std::vector<uint8_t> bytes = FakePort::descriptors();
    CHECK(!UsbShape::read(bytes.data(), bytes.size()).config(1)->storage());
    bytes[18 + 9 + 5] = 8;
    CHECK(UsbShape::read(bytes.data(), bytes.size()).config(1)->storage());
    CHECK(UsbTls::escape("My stick/+\xc3\xa9") == "My%20stick%2F%2B%C3%A9");
}

static void greeting()
{
    s_Part = "greeting";
    for (const std::vector<uint8_t> &wrong : { asking("1-3"), asking("1-2", 0x0100), asking("1-2", VERSION, 0x8005), asking("../../etc"), std::vector<uint8_t>(ASK_SIZE, 0xff) }) {
        Rig rig(false);
        rig.start();
        rig.tell(wrong);
        CHECK(rig.finish());
        CHECK(rig.end == UsbEngine::PeerWrong);
    }
    {
        Rig rig(false, 200);
        rig.start();
        CHECK(rig.finish(2000));
        CHECK(rig.end == UsbEngine::PeerSilent);
    }
    {
        Rig rig(false);
        rig.start();
        std::vector<uint8_t> ask = asking("1-2");
        for (uint8_t one : ask) {
            rig.tell({ one });
            usleep(200);
        }
        std::vector<uint8_t> answer(TELL_SIZE);
        CHECK(rig.hear(answer.data(), answer.size()));
        CHECK(read32(&answer[4]) == 0);
        rig.hangUp();
        CHECK(rig.finish());
        CHECK(rig.end == UsbEngine::PeerLeft && rig.started == 0);
    }
}

static void bulk()
{
    s_Part = "bulk out";
    {
        Rig rig;
        rig.device.largest = 128 * 1024;
        rig.start();
        std::vector<uint8_t> data = pattern(1000000, 1);
        rig.tell(submit(7, false, 2, uint32_t(data.size()), ZERO_PACKET));
        rig.tell(data);
        Answer one = rig.answer();
        CHECK(one.kind == SubmitAnswer && one.number == 7 && one.status == 0 && one.actual == data.size());
        CHECK(rig.started == 1);
        rig.tell(submit(8, false, 2, 0));
        one = rig.answer();
        CHECK(one.number == 8 && one.status == 0 && one.actual == 0);
        rig.stop.ring();
        CHECK(rig.finish());
        CHECK(rig.device.heard[2] == std::string(data.begin(), data.end()));
        CHECK(rig.device.sent.size() == 9);
        for (size_t i = 0; i < rig.device.sent.size(); i++) {
            CHECK(rig.device.sent[i].tail == (i == 7));
        }
    }

    s_Part = "bulk in";
    {
        Rig rig;
        rig.device.largest = 64 * 1024;
        size_t at = 0;
        std::vector<uint8_t> data = pattern(150000, 2);
        rig.device.answer = [&](UsbPiece &piece) {
            piece.actual = uint32_t(std::min<size_t>(piece.size, data.size() - at));
            memcpy(piece.data, data.data() + at, piece.actual);
            at += piece.actual;
        };
        rig.start();
        rig.tell(submit(1, true, 1, 400000));
        rig.tell(submit(2, true, 1, 13));
        std::vector<uint8_t> got;
        Answer one = rig.answer(&got);
        CHECK(one.number == 1 && one.status == 0 && got == data);
        one = rig.answer(&got);
        CHECK(one.number == 2 && one.status == 0 && one.actual == 0);
        rig.tell(submit(3, true, 1, 64, SHORT_NOT_OK));
        rig.answer(&got);
        rig.stop.ring();
        CHECK(rig.finish());
        CHECK(rig.device.sent.back().strict && !rig.device.sent.front().strict);
    }

    s_Part = "stall";
    {
        Rig rig;
        rig.device.answer = [](UsbPiece &piece) {
            piece.status = -EPIPE;
            piece.actual = 0;
        };
        rig.start();
        rig.tell(submit(1, true, 1, 512));
        Answer one = rig.answer();
        CHECK(one.status == -EPIPE && one.actual == 0);
        rig.tell(submit(2, false, 0, 0, 0, { 0x02, 1, 0, 0, 0x81, 0, 0, 0 }));
        one = rig.answer();
        CHECK(one.number == 2 && one.status == 0);
        rig.stop.ring();
        CHECK(rig.finish());
        CHECK(rig.device.calls == std::vector<std::string> { "unstall 129" });
    }

    s_Part = "little memory";
    {
        Rig rig;
        rig.device.memory = 100 * 1024;
        rig.start();
        std::vector<uint8_t> data = pattern(900000, 3);
        rig.tell(submit(1, false, 2, uint32_t(data.size())));
        rig.tell(data);
        Answer one = rig.answer();
        CHECK(one.status == 0 && one.actual == data.size());
        rig.stop.ring();
        CHECK(rig.finish());
        CHECK(rig.device.heard[2] == std::string(data.begin(), data.end()));
    }

    s_Part = "one megabyte at a time, slowly";
    struct Way
    {
        uint32_t largest;
        size_t memory;
    };
    for (const Way &way : { Way { 1024 * 1024, size_t(-1) }, Way { 128 * 1024, size_t(-1) }, Way { 16 * 1024, size_t(-1) }, Way { 1024 * 1024, 100 * 1024 } }) {
        Rig rig;
        rig.device.largest = way.largest;
        rig.device.memory = way.memory;
        std::vector<uint8_t> data = pattern(1024 * 1024, 4);
        size_t at = 0;
        rig.device.answer = [&](UsbPiece &piece) {
            if (piece.endpoint & 0x80) {
                memcpy(piece.data, data.data() + at, piece.size);
                at = (at + piece.size) % data.size();
            }
        };
        rig.start();
        static constexpr size_t STEP = 64 * 1024;
        uint32_t number = 0;
        for (int round = 0; round < 3; round++) {
            rig.tell(submit(++number, true, 1, uint32_t(data.size())));
            std::vector<uint8_t> got(HEAD_SIZE + data.size());
            bool whole = true;
            for (size_t from = 0; from < got.size() && whole; from += STEP) {
                usleep(2000);
                whole = rig.hear(&got[from], std::min(STEP, got.size() - from));
            }
            CHECK(whole && read32(&got[4]) == number && read32(&got[20]) == 0 && read32(&got[24]) == data.size());
            CHECK(memcmp(&got[HEAD_SIZE], data.data(), data.size()) == 0);

            rig.tell(submit(++number, false, 2, uint32_t(data.size())));
            for (size_t from = 0; from < data.size(); from += STEP) {
                usleep(2000);
                rig.tell(std::vector<uint8_t>(data.begin() + long(from), data.begin() + long(from + STEP)));
            }
            Answer one = rig.answer();
            ANSWER(one, number, 0);
            CHECK(one.actual == data.size());
        }
        rig.stop.ring();
        CHECK(rig.finish());
        std::string once(data.begin(), data.end());
        CHECK(rig.device.heard[2] == once + once + once);
        CHECK(rig.mostHeld() == data.size());
    }
}

static void orders()
{
    s_Part = "control";
    Rig rig;
    rig.device.answer = [](UsbPiece &piece) {
        if (piece.kind == UsbEndpointShape::Control && piece.data[0] & 0x80) {
            memset(piece.data + 8, 0x5a, piece.size - 8);
            piece.actual = 18;
        }
    };
    rig.start();
    std::vector<uint8_t> got;
    rig.tell(submit(1, true, 0, 255, 0, { 0x80, 6, 0, 1, 0, 0, 255, 0 }));
    Answer one = rig.answer(&got);
    CHECK(one.status == 0 && got == std::vector<uint8_t>(18, 0x5a));
    rig.tell(submit(2, false, 0, 0, 0, { 0x00, 5, 9, 0, 0, 0, 0, 0 }));
    rig.tell(submit(3, false, 0, 0, 0, { 0x00, 9, 1, 0, 0, 0, 0, 0 }));
    rig.tell(submit(4, false, 0, 0, 0, { 0x01, 11, 2, 0, 1, 0, 0, 0 }));
    rig.tell(submit(5, false, 0, 0, 0, { 0x23, 3, 4, 0, 1, 0, 0, 0 }));
    rig.tell(submit(6, false, 0, 3, 0, { 0x40, 1, 0, 0, 0, 0, 3, 0 }));
    rig.tell({ 1, 2, 3 });
    rig.tell(submit(7, false, 0, 5, 0, { 0x40, 1, 0, 0, 0, 0, 3, 0 }));
    rig.tell({ 1, 2, 3, 4, 5 });
    for (uint32_t number = 2; number <= 5; number++) {
        ANSWER(rig.answer(), number, 0);
    }
    Answer sent = rig.answer();
    Answer wrong = rig.answer();
    if (sent.number == 7) {
        std::swap(sent, wrong);
    }
    ANSWER(sent, 6, 0);
    ANSWER(wrong, 7, -EINVAL);
    CHECK(rig.device.sent.size() == 2);

    s_Part = "refused";
    rig.tell(submit(10, true, 9, 100));
    one = rig.answer();
    CHECK(one.number == 10 && one.status == -ENOENT);
    rig.tell(submit(11, true, 4, 1000, 0, std::vector<uint8_t>(8), 4));
    rig.tell(std::vector<uint8_t>(4 * PACKET_SIZE, 1));
    one = rig.answer();
    CHECK(one.number == 11 && one.packets == 4 && one.errors == 4 && one.actual == 0);
    std::vector<uint8_t> packets(4 * PACKET_SIZE);
    CHECK(rig.hear(packets.data(), packets.size()));
    CHECK(read32(&packets[0]) == 0x01010101 && read32(&packets[8]) == 0 && int32_t(read32(&packets[12])) == -EXDEV);
    rig.tell(submit(12, false, 2, 20 * 1024 * 1024));
    std::vector<uint8_t> big(1024 * 1024);
    for (int i = 0; i < 20; i++) {
        rig.tell(big);
    }
    one = rig.answer();
    CHECK(one.number == 12 && one.status == -EMSGSIZE);
    rig.tell(submit(13, true, 0, 255, 0, { 0x80, 6, 0, 1, 0, 0, 255, 0 }));
    CHECK(rig.answer(&got).number == 13);
    rig.tell(submit(14, false, 2, 70 * 1024 * 1024));
    CHECK(rig.finish());
    CHECK(rig.end == UsbEngine::PeerWrong && rig.settled);
    CALLS(rig, "setting 1 2", "reset", "renew");
}

static void configurations()
{
    s_Part = "configuration";
    Rig rig;
    rig.start();
    uint32_t number = 0;
    auto order = [&](uint8_t type, uint8_t request, uint8_t value) {
        rig.tell(submit(++number, type & 0x80, 0, type & 0x80 ? 18 : 0, 0, { type, request, value, uint8_t(type & 0x80 ? 1 : 0), 0, 0, uint8_t(type & 0x80 ? 18 : 0), 0 }));
        std::vector<uint8_t> got;
        ANSWER(rig.answer(&got), number, 0);
    };
    auto carry = [&](bool in) {
        rig.tell(submit(++number, in, in ? 1 : 2, 512));
        if (!in) {
            rig.tell(std::vector<uint8_t>(512));
        }
        std::vector<uint8_t> got;
        ANSWER(rig.answer(in ? &got : nullptr), number, 0);
    };
    order(0x80, 6, 0);
    order(0x00, 9, 1);
    order(0x00, 9, 1);
    CALLS(rig);
    order(0x00, 9, 2);
    CALLS(rig, "configure 2");
    for (bool in : { false, true }) {
        carry(in);
        order(0x00, 9, 1);
        CALLS(rig, "renew");
        order(0x00, 9, 1);
        CALLS(rig);
    }
    order(0x01, 11, 0);
    order(0x00, 9, 1);
    CALLS(rig, "setting 0 0");
    order(0x01, 11, 1);
    order(0x00, 9, 1);
    CALLS(rig, "setting 0 1", "renew");
    carry(false);
    order(0x23, 3, 4);
    order(0x00, 9, 1);
    CALLS(rig, "reset");
    carry(false);
    order(0x00, 9, 0);
    CALLS(rig);

    s_Part = "clean for the next connection";
    rig.hangUp();
    CHECK(rig.finish());
    CHECK(rig.end == UsbEngine::PeerLeft);
    CALLS(rig, "renew");
    for (bool stopped : { false, true }) {
        Rig other;
        other.start();
        if (stopped) {
            other.tell(submit(1, true, 1, 512));
            std::vector<uint8_t> got;
            ANSWER(other.answer(&got), 1, 0);
            other.stop.ring();
        }
        else {
            other.hangUp();
        }
        CHECK(other.finish());
        CALLS(other);
    }
}

static void unlinks()
{
    s_Part = "unlink";
    Rig rig;
    rig.device.hold = true;
    rig.device.largest = 16 * 1024;
    rig.start();
    rig.tell(submit(1, true, 1, 40000));
    rig.tell(submit(2, true, 1, 512));
    rig.tell(submit(3, false, 0, 0, 0, { 0x00, 9, 1, 0, 0, 0, 0, 0 }));
    rig.tell(unlinking(20, 2));
    Answer one = rig.answer();
    CHECK(one.number == 3 && one.status == 0);
    one = rig.answer();
    CHECK(one.kind == UnlinkAnswer && one.number == 20 && one.status == -ECONNRESET);
    rig.tell(unlinking(21, 1));
    one = rig.answer();
    CHECK(one.kind == UnlinkAnswer && one.number == 21 && one.status == -ECONNRESET);
    CHECK(rig.quiet(100));
    rig.tell(unlinking(22, 77));
    one = rig.answer();
    CHECK(one.number == 22 && one.status == 0);

    {
        std::lock_guard<std::mutex> lock(rig.device.lock);
        rig.device.stubborn = true;
    }
    rig.tell(submit(4, true, 1, 100));
    usleep(50000);
    rig.tell(unlinking(23, 4));
    std::vector<uint8_t> got;
    one = rig.answer(&got);
    CHECK(one.kind == SubmitAnswer && one.number == 4 && one.actual == 100);
    one = rig.answer();
    CHECK(one.kind == UnlinkAnswer && one.number == 23 && one.status == 0);

    rig.tell(submit(5, true, 1, 100));
    rig.tell(submit(5, true, 1, 100));
    CHECK(rig.finish());
    CHECK(rig.end == UsbEngine::PeerWrong && rig.settled);
}

static void limits()
{
    s_Part = "bounded memory";
    {
        Rig rig;
        rig.device.hold = true;
        rig.start();
        std::vector<uint8_t> big(1024 * 1024);
        std::atomic_int sent { 0 };
        std::thread writer([&]() {
            for (uint32_t i = 0; i < 100; i++) {
                if (!rig.tell(submit(i, false, 2, uint32_t(big.size()))) || !rig.tell(big)) {
                    return;
                }
                sent++;
            }
        });
        usleep(1000000);
        CHECK(sent < 50);
        rig.device.release();
        for (uint32_t i = 0; i < 100; i++) {
            Answer one = rig.answer();
            CHECK(one.number == i && one.status == 0);
        }
        writer.join();
        rig.stop.ring();
        CHECK(rig.finish());
        CHECK(rig.mostHeld() <= 33 * 1024 * 1024);
    }

    s_Part = "bounded memory, nobody reads";
    {
        Rig rig;
        rig.start();
        static constexpr uint32_t COUNT = 60;
        for (uint32_t i = 0; i < COUNT; i++) {
            rig.tell(submit(i, true, 1, 1024 * 1024));
        }
        usleep(500000);
        {
            std::lock_guard<std::mutex> guard(rig.device.lock);
            CHECK(rig.device.sent.size() >= 12 && rig.device.sent.size() < 32);
        }
        std::vector<uint8_t> got;
        for (uint32_t i = 0; i < COUNT; i++) {
            ANSWER(rig.answer(&got), i, 0);
            CHECK(got.size() == 1024 * 1024);
        }
        rig.stop.ring();
        CHECK(rig.finish());
    }

    s_Part = "device leaves";
    {
        Rig rig;
        rig.device.hold = true;
        rig.start();
        for (uint32_t i = 0; i < 20; i++) {
            rig.tell(submit(i, true, 1, 65536));
        }
        usleep(50000);
        rig.device.leave();
        CHECK(rig.finish(2000));
        CHECK(rig.end == UsbEngine::DeviceLeft && rig.settled);
    }

    s_Part = "stop and hang up";
    {
        Rig rig;
        rig.device.hold = true;
        rig.start();
        rig.tell(submit(1, true, 1, 65536));
        rig.tell(submit(2, true, 3, 64));
        usleep(50000);
        Clock::time_point then = Clock::now();
        rig.stop.ring();
        CHECK(rig.finish(2000));
        CHECK(rig.end == UsbEngine::Stopped && rig.settled && since(then) < 1000);
    }
    {
        Rig rig;
        rig.device.hold = true;
        rig.start();
        rig.tell(submit(1, true, 1, 65536));
        rig.hangUp();
        CHECK(rig.finish(2000));
        CHECK(rig.end == UsbEngine::PeerLeft && rig.settled);
    }
}

static void hostile(int seconds, uint32_t seed)
{
    s_Part = "hostile input";
    Clock::time_point until = Clock::now() + std::chrono::seconds(seconds);
    unsigned long rounds = 0;
    unsigned long commands = 0;
    printf("      hostile input, seed %u\n", seed);
    while (Clock::now() < until) {
        std::mt19937 random(seed + uint32_t(rounds++));
        Rig rig(random() % 8 != 0);
        rig.device.largest = 16384u << random() % 5;
        rig.device.memory = random() % 4 == 0 ? 200000 : size_t(-1);
        rig.device.hold = random() % 4 == 0;
        uint32_t mood = uint32_t(random());
        rig.device.answer = [mood](UsbPiece &piece) mutable {
            mood = mood * 1103515245 + 12345;
            uint32_t pick = mood >> 16;
            piece.status = pick % 7 == 0 ? -EPIPE : pick % 11 == 0 ? -EOVERFLOW : 0;
            piece.actual = pick % 3 == 0 ? pick % (piece.actual + 1) : piece.actual;
        };
        rig.start();
        std::vector<uint8_t> all;
        int count = int(random() % 40);
        for (int i = 0; i < count; i++) {
            commands++;
            uint32_t number = uint32_t(random() % 30);
            uint32_t length = uint32_t(random() % 5 == 0 ? random() % 300000 : random() % 2000);
            std::vector<uint8_t> setup(8);
            for (uint8_t &one : setup) {
                one = uint8_t(random() % 4 == 0 ? random() : random() % 12);
            }
            std::vector<uint8_t> one;
            switch (random() % 6) {
            case 0:
                one = unlinking(uint32_t(100 + random() % 50), number);
                break;
            case 1:
                one = submit(number, random() % 2, 0, random() % 2 ? setup[6] : length, uint32_t(random()), setup);
                break;
            case 2:
                one = submit(number, random() % 2, uint32_t(random() % 20), length, uint32_t(random()), setup, uint32_t(random() % 1100));
                break;
            default:
                one = submit(number + 200 + uint32_t(i), random() % 2, uint32_t(1 + random() % 4), length, random() % 2 ? SHORT_NOT_OK : ZERO_PACKET);
                break;
            }
            bool out = read32(&one[12]) == 0;
            if (random() % 12 == 0) {
                one[random() % one.size()] = uint8_t(random());
            }
            if (random() % 16 == 0) {
                one.resize(random() % (one.size() + 1));
            }
            all.insert(all.end(), one.begin(), one.end());
            if (out && random() % 2) {
                all.resize(all.size() + length, uint8_t(random()));
            }
        }
        std::thread reader([&]() {
            while (!rig.done.rung()) {
                rig.drain();
            }
        });
        size_t at = 0;
        while (at < all.size()) {
            size_t part = std::min<size_t>(all.size() - at, 1 + random() % 70000);
            if (!rig.tell(std::vector<uint8_t>(all.begin() + long(at), all.begin() + long(at + part)))) {
                break;
            }
            at += part;
        }
        if (random() % 3 == 0) {
            rig.device.leave();
        }
        else {
            rig.stop.ring();
        }
        CHECK(rig.finish(5000));
        reader.join();
        CHECK(rig.settled);
        CHECK(rig.mostHeld() <= 48 * 1024 * 1024);
    }
    printf("      %lu broken conversations with %lu packets\n", rounds, commands);

    s_Part = "hostile descriptors";
    std::mt19937 random(seed);
    size_t interfaces = 0;
    for (int i = 0; i < 200000; i++) {
        std::vector<uint8_t> bytes = FakePort::descriptors();
        for (int k = int(random() % 6); k > 0; k--) {
            bytes[random() % bytes.size()] = uint8_t(random());
        }
        bytes.resize(random() % (bytes.size() + 1));
        UsbShape shape = UsbShape::read(bytes.data(), bytes.size());
        for (const UsbConfigShape &config : shape.configs) {
            interfaces += config.numbers().size() + config.isochronous();
        }
    }
    CHECK(interfaces > 0);
}

class Tree
{
public:
    struct Interface
    {
        int type;
        int subType;
        int protocol;
        int endpointKind = 2;
        std::string text = std::string();
    };

    Tree()
    {
        char name[] = "/tmp/rzgc-usb-XXXXXX";
        root = mkdtemp(name);
        write("/proc/swaps", "Filename Type Size Used Priority\n");
        mounts = "1 0 8:1 / / rw - ext4 /dev/sda1 rw\n";
        save();
    }

    ~Tree()
    {
        std::string line = "rm -rf '" + root + "'";
        if (system(line.c_str()) != 0) {
            printf("could not remove %s\n", root.c_str());
        }
    }

    void save() { write("/proc/self/mountinfo", mounts); }

    void write(const std::string &path, const std::string &text)
    {
        std::string full = root + path;
        for (size_t at = full.find('/', root.size() + 1); at != std::string::npos; at = full.find('/', at + 1)) {
            mkdir(full.substr(0, at).c_str(), 0755);
        }
        FILE *file = fopen(full.c_str(), "we");
        if (file) {
            fwrite(text.data(), 1, text.size(), file);
            fclose(file);
        }
    }

    void device(const std::string &port, int number, const std::string &vendor, const std::string &product, const std::string &serial,
                const std::string &maker, const std::string &model, const std::string &removable, const std::vector<Interface> &interfaces,
                int deviceClass = 0)
    {
        std::string folder = "/sys/bus/usb/devices/" + port;
        std::string bytes;
        auto add = [&](std::initializer_list<int> all) {
            for (int one : all) {
                bytes += char(one);
            }
        };
        int total = 9 + 16 * int(interfaces.size());
        add({ 18, 1, 0, 2, deviceClass, 0, 0, 64, 0, 0, 0, 0, 0, 1, 1, 2, 3, 1 });
        add({ 9, 2, total & 255, total >> 8, int(interfaces.size()), 1, 0, 0x80, 50 });
        for (size_t i = 0; i < interfaces.size(); i++) {
            const Interface &one = interfaces[i];
            add({ 9, 4, int(i), 0, 1, one.type, one.subType, one.protocol, 0 });
            add({ 7, 5, 0x81 + int(i), one.endpointKind, 0, 2, 0 });
            std::string part = folder + '/' + port + ":1." + std::to_string(i);
            write(part + "/bInterfaceNumber", "00\n");
            if (!one.text.empty()) {
                write(part + "/interface", one.text + "\n");
            }
        }
        write(folder + "/descriptors", bytes);
        write(folder + "/bConfigurationValue", "1\n");
        write(folder + "/busnum", "1\n");
        write(folder + "/devnum", std::to_string(number) + "\n");
        write(folder + "/dev", "189:" + std::to_string(number - 1) + "\n");
        write(folder + "/idVendor", vendor + "\n");
        write(folder + "/idProduct", product + "\n");
        write(folder + "/removable", removable + "\n");
        if (!serial.empty()) {
            write(folder + "/serial", serial + "\n");
        }
        if (!maker.empty()) {
            write(folder + "/manufacturer", maker + "\n");
        }
        if (!model.empty()) {
            write(folder + "/product", model + "\n");
        }
        char node[32];
        snprintf(node, sizeof(node), "/dev/bus/usb/001/%03d", number);
        write(node, "");
    }

    void disk(const std::string &port, const std::string &name, int minor, uint64_t sectors, const std::string &label = std::string())
    {
        std::string folder = "/sys/bus/usb/devices/" + port + '/' + port + ":1.0/host4/target4:0:0/4:0:0:0/block/" + name;
        std::string part = name + '1';
        std::string partNumber = "8:" + std::to_string(minor + 1);
        write(folder + "/dev", "8:" + std::to_string(minor) + "\n");
        write(folder + '/' + part + "/partition", "1\n");
        write(folder + '/' + part + "/dev", partNumber + "\n");
        write("/sys/class/block/" + name + "/size", std::to_string(sectors) + "\n");
        write("/sys/class/block/" + part + "/partition", "1\n");
        write("/sys/class/block/" + part + "/size", std::to_string(sectors - 2048) + "\n");
        if (!label.empty()) {
            write("/run/udev/data/b" + partNumber, "S:disk/x\nE:ID_FS_LABEL_ENC=" + label + "\n");
        }
    }

    const UsbFound *find(const std::string &port)
    {
        found = UsbScout(root, needed).look();
        for (const UsbFound &one : found) {
            if (one.port == port) {
                return &one;
            }
        }
        return nullptr;
    }

    bool shows(const std::string &port) { return find(port) != nullptr; }

    bool showsWith(const std::string &port, const std::string &mount)
    {
        std::string before = mounts;
        mounts += mount + "\n";
        save();
        bool there = shows(port);
        mounts = before;
        save();
        return there;
    }

    std::string root;
    std::string mounts;
    std::vector<std::string> needed;
    std::vector<UsbFound> found;
};

static void scout()
{
    const std::vector<Tree::Interface> store { { 8, 6, 0x50 } };
    s_Part = "sticks";
    {
        Tree tree;
        tree.device("1-2", 5, "1111", "0001", "S1", "SanStick, Inc.", "Ultra", "removable", store);
        tree.disk("1-2", "sdb", 16, 62500000, "MY\\x20FILES");
        const UsbFound *one = tree.find("1-2");
        CHECK(one && one->kind == UsbFound::Storage && one->name == "SanStick Ultra" && one->label == "MY FILES");
        CHECK(one && one->bytes == 32000000000ull && one->allowed && one->serial == "S1");

        tree.mounts += "2 1 8:17 / /run/media/someone/MY\\040FILES rw - vfat /dev/sdb1 rw\n";
        tree.save();
        CHECK(tree.shows("1-2"));
        bool mounted = false;
        for (const UsbBlock &block : UsbScout(tree.root).blocks("1-2")) {
            mounted |= block.name == "sdb1" && block.mounts == std::vector<std::string> { "/run/media/someone/MY FILES" };
        }
        CHECK(mounted);

        tree.needed = { "/run/media/someone/MY FILES/rzgc.AppImage" };
        CHECK(!tree.shows("1-2"));
        tree.needed.clear();
        CHECK(tree.shows("1-2"));

        for (const char *point : { "/", "/boot", "/home", "/home/someone", "/usr", "/var/lib/x", "/run/archiso/bootmnt" }) {
            CHECK(!tree.showsWith("1-2", std::string("3 1 8:17 / ") + point + " rw - ext4 /dev/sdb1 rw"));
        }
        for (const char *point : { "/mnt/stick", "/media/someone/x", "/home/someone/stick" }) {
            CHECK(tree.showsWith("1-2", std::string("3 1 8:17 / ") + point + " rw - ext4 /dev/sdb1 rw"));
        }

        tree.write("/proc/swaps", "Filename Type Size Used Priority\n/dev/sdb1 partition 1 0 -2\n");
        CHECK(!tree.shows("1-2"));
        tree.write("/proc/swaps", "Filename\n");

        tree.write("/sys/bus/usb/devices/1-2/1-2:1.0/host4/target4:0:0/4:0:0:0/block/sdb/sdb1/holders/dm-0", "");
        tree.write("/sys/class/block/dm-0/dev", "254:0\n");
        tree.write("/sys/class/block/dm-0/dm/name", "luks-x\n");
        CHECK(tree.shows("1-2"));
        CHECK(!tree.showsWith("1-2", "4 1 0:30 / /home rw - btrfs /dev/mapper/luks-x rw"));
    }
    {
        Tree tree;
        tree.device("1-2", 5, "1111", "0001", "", "", "", "unknown", store);
        tree.disk("1-2", "sdb", 16, 62500000);
        tree.mounts += "2 1 0:30 / /home rw - btrfs /dev/sdc1 rw\n";
        tree.save();
        const UsbFound *one = tree.find("1-2");
        CHECK(one && one->name == "USB stick");
        tree.write("/sys/fs/btrfs/abc/devices/sdb1", "");
        tree.write("/sys/fs/btrfs/abc/devices/sdc1", "");
        CHECK(!tree.shows("1-2"));
        tree.device("1-3", 6, "1111", "0001", "", "", "", "fixed", store);
        CHECK(!tree.shows("1-3"));
        tree.device("1-4", 7, "1111", "0001", "", "Generic", "Mass Storage Device", "removable", { { 8, 6, 0x50 }, { 3, 1, 1, 3 } });
        CHECK(!tree.shows("1-4"));
    }

    s_Part = "size of one order";
    {
        Tree tree;
        uint32_t bytes = 7;
        auto reads = [&]() {
            bytes = 7;
            return UsbScout(tree.root).chunk("1-2", bytes);
        };
        auto set = [&](const std::string &disk, const std::string &text) {
            tree.write("/sys/bus/usb/devices/1-2/1-2:1.0/host4/target4:0:0/4:0:0:0/block/" + disk + "/queue/max_hw_sectors_kb", text);
        };
        tree.device("1-2", 5, "1111", "0001", "S1", "", "", "removable", store);
        CHECK(!reads() && bytes == 7);
        tree.disk("1-2", "sdb", 16, 62500000);
        CHECK(!reads() && bytes == 7);
        const std::vector<std::pair<std::string, uint32_t>> sizes {
            { "120\n", 122880 }, { "1024\n", 1048576 }, { "512\n", 524288 }, { "68\n", 69632 }, { "4194303\n", 1048576 },
            { "99999999999999999999999\n", 1048576 }, { "64\n", 0 }, { "32\n", 0 }, { "126\n", 0 }, { "0\n", 0 }, { "-1\n", 0 }, { "many\n", 0 },
        };
        for (const auto &one : sizes) {
            set("sdb", one.first);
            CHECK(reads() && bytes == one.second);
        }
        set("sdb", "1024\n");
        tree.disk("1-2", "sdc", 32, 62500000);
        CHECK(!reads() && bytes == 7);
        set("sdc", "120\n");
        CHECK(reads() && bytes == 122880);
        set("sdc", "64\n");
        CHECK(reads() && bytes == 0);
    }

    s_Part = "phones";
    {
        Tree tree;
        tree.device("1-1", 2, "18d1", "4ee1", "P1", "Google", "Pixel", "removable", { { 255, 255, 0, 2, "MTP" } });
        tree.device("1-2", 3, "18d1", "4ee7", "P2", "Google", "Pixel", "removable", { { 255, 0x42, 1 } });
        tree.device("1-3", 4, "04e8", "6860", "P3", "SAMSUNG", "SAMSUNG_Android", "unknown", { { 6, 1, 1 }, { 2, 2, 1 }, { 10, 0, 0 } });
        tree.device("1-4.1", 5, "05ac", "12a8", "P4", "Apple Inc.", "iPhone", "removable", { { 6, 1, 1 }, { 255, 254, 2 } });
        tree.device("1-5", 6, "9999", "1234", "P5", "Nobody", "Phone X", "removable", { { 6, 1, 1 } });
        tree.device("1-6", 7, "18d1", "4ee3", "P6", "Google", "Pixel", "removable", { { 0xe0, 1, 3 }, { 10, 0, 0 }, { 255, 255, 0, 2, "MTP" } });
        tree.write("/sys/bus/usb/devices/1-6/1-6:1.0/net/usb0/operstate", "up\n");
        const UsbFound *one = tree.find("1-1");
        CHECK(one && one->kind == UsbFound::Phone && !one->charging && one->name == "Google Pixel");
        one = tree.find("1-2");
        CHECK(one && one->kind == UsbFound::Phone && one->charging);
        one = tree.find("1-3");
        CHECK(one && one->kind == UsbFound::Phone && !one->charging && one->name == "SAMSUNG_Android");
        one = tree.find("1-4.1");
        CHECK(one && one->kind == UsbFound::Phone && one->name == "Apple iPhone");
        one = tree.find("1-5");
        CHECK(one && one->kind == UsbFound::Phone);
        one = tree.find("1-6");
        CHECK(one && one->tethering);
    }

    s_Part = "other devices";
    {
        Tree tree;
        tree.device("1-1", 2, "1111", "1", "", "Key", "Board", "removable", { { 3, 1, 1, 3 } });
        tree.device("1-2", 3, "1111", "2", "", "Mou", "Se", "removable", { { 3, 1, 2, 3 } });
        tree.device("1-3", 4, "1111", "3", "", "A", "Hub", "removable", { { 9, 0, 0, 3 } }, 9);
        tree.device("1-4", 5, "1111", "4", "", "Web", "Cam", "removable", { { 14, 1, 0, 1 } });
        tree.device("1-5", 6, "1111", "5", "", "Web", "Cam", "unknown", { { 14, 1, 0, 1 } });
        tree.device("1-6", 7, "1111", "6", "", "Blue", "Tooth", "unknown", { { 0xe0, 1, 1 } });
        tree.device("1-7", 8, "27c6", "7", "", "Finger", "Print", "unknown", { { 255, 0, 0 } });
        tree.device("1-8", 9, "1111", "8", "", "Game", "Pad", "removable", { { 3, 0, 0, 3 } });
        tree.write("/sys/bus/usb/devices/1-8/1-8:1.0/0003:1/input/input9/js0/dev", "");
        tree.write("/sys/bus/usb/devices/1-8/1-8:1.0/0003:1/input/input9/mouse1/dev", "");
        tree.device("1-9", 10, "1111", "9", "", "Plain", "Keys", "removable", { { 3, 0, 0, 3 } });
        tree.write("/sys/bus/usb/devices/1-9/1-9:1.0/0003:2/input/input10/capabilities/ev", "120013\n");
        tree.device("1-10", 11, "1111", "a", "", "Net", "Card", "removable", { { 255, 0, 0 } });
        tree.write("/sys/bus/usb/devices/1-10/1-10:1.0/net/eth5/operstate", "up\n");
        tree.device("1-11", 12, "1111", "b", "", "Label", "Printer", "removable", { { 7, 1, 2 } });
        tree.write("/sys/bus/usb/devices/usb1/descriptors", "x");
        for (const char *hidden : { "1-1", "1-2", "1-3", "1-5", "1-6", "1-7", "1-9", "1-10", "usb1" }) {
            CHECK(!tree.shows(hidden));
        }
        const UsbFound *one = tree.find("1-4");
        CHECK(one && one->kind == UsbFound::Other && one->live);
        one = tree.find("1-8");
        CHECK(one && one->kind == UsbFound::Other && !one->live && one->name == "Game Pad");
        CHECK(tree.shows("1-11"));
    }
}

int main(int count, char **words)
{
    setvbuf(stdout, nullptr, _IOLBF, 0);
    int seconds = count > 1 ? atoi(words[1]) : 20;
    uint32_t seed = count > 2 ? uint32_t(strtoul(words[2], nullptr, 10)) : uint32_t(time(nullptr));
    wire();
    greeting();
    bulk();
    orders();
    configurations();
    unlinks();
    limits();
    scout();
    hostile(seconds, seed);
    printf("%s  engine and device list: %d good, %d bad\n", s_Bad ? "FAIL" : "PASS", s_Good, s_Bad);
    return s_Bad ? 1 : 0;
}
