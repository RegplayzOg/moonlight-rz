#include "usbengine.h"
#include "usbport.h"
#include "usbscout.h"

#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

static constexpr int CARRY_LIMIT_MS = 3000;
static constexpr int STEP_MS = 20;

static UsbBell s_Stop;

static int list()
{
    static const char *const kinds[] = { "storage", "phone", "other" };
    UsbScout scout;
    for (const UsbFound &one : scout.look()) {
        uint32_t chunk = 0;
        scout.chunk(one.port, chunk);
        printf("%s %s %s %llu %u %s [%s]\n", one.port.c_str(), one.node.c_str(), kinds[one.kind],
               static_cast<unsigned long long>(one.bytes), chunk, one.allowed ? "allowed" : "locked", one.name.c_str());
    }
    return 0;
}

static bool arrives(UsbfsPort &port, UsbPiece &piece, int patience)
{
    for (int spent = 0;; spent += STEP_MS) {
        int fault = 0;
        if (port.reap(fault) == &piece) {
            return true;
        }
        if (fault != 0 || spent >= patience) {
            return false;
        }
        usleep(STEP_MS * 1000);
    }
}

static int carry(UsbfsPort &port, uint8_t endpoint, std::vector<uint8_t> &data)
{
    UsbPiece piece;
    piece.endpoint = endpoint;
    piece.kind = endpoint == 0 ? UsbEndpointShape::Control : UsbEndpointShape::Bulk;
    piece.data = data.data();
    piece.size = uint32_t(data.size());
    int result = port.send(piece);
    if (result != 0) {
        return result;
    }
    if (!arrives(port, piece, CARRY_LIMIT_MS)) {
        port.discard(piece);
        return arrives(port, piece, CARRY_LIMIT_MS) ? -ETIMEDOUT : -EIO;
    }
    return piece.status;
}

static std::vector<uint8_t> block(uint8_t tag, uint32_t length, std::vector<uint8_t> scsi)
{
    std::vector<uint8_t> all { 'U', 'S', 'B', 'C', tag, 0, 0, 0, uint8_t(length), uint8_t(length >> 8), 0, 0, 0x80, 0, 10 };
    all.insert(all.end(), scsi.begin(), scsi.end());
    all.resize(31);
    return all;
}

static bool step(const char *what, int result)
{
    printf("      %s: %s\n", what, result == 0 ? "good" : strerror(-result));
    return result == 0;
}

static std::unique_ptr<UsbfsPort> takeStick(const char *node, uint8_t &in, uint8_t &out)
{
    int fault = 0;
    std::unique_ptr<UsbfsPort> port = UsbfsPort::open(node, fault);
    const UsbConfigShape *config = port ? port->shape().config(port->configuration()) : nullptr;
    if (config) {
        for (const UsbEndpointShape &one : config->interfaces.front().endpoints) {
            (one.address & 0x80 ? in : out) = one.address;
        }
        fault = port->take();
    }
    return step("take", fault) ? std::move(port) : nullptr;
}

static int orders(const char *node)
{
    uint8_t in = 0;
    uint8_t out = 0;
    std::unique_ptr<UsbfsPort> port = takeStick(node, in, out);
    if (!port) {
        return 1;
    }
    bool good = step("reset", port->reset());
    good &= step("the same configuration", port->configure(port->configuration()));
    good &= step("clean start", port->renew());
    good &= step("the first setting", port->setSetting(0, 0));
    good &= step("unstall", port->unstall(in)) && step("unstall", port->unstall(out));
    std::vector<uint8_t> ready = block(1, 0, { 0 });
    std::vector<uint8_t> state(13);
    good &= step("ask", carry(*port, out, ready)) && step("answer", carry(*port, in, state)) && state[12] == 0;
    port->giveBack(true);
    return good ? 0 : 1;
}

static int cancel(const char *node, const char *silence)
{
    uint8_t in = 0;
    uint8_t out = 0;
    std::unique_ptr<UsbfsPort> port = takeStick(node, in, out);
    if (!port) {
        return 1;
    }
    FILE *file = fopen(silence, "we");
    bool good = file && fclose(file) == 0;
    std::vector<uint8_t> read = block(1, 4096, { 0x28, 0, 0, 0, 0, 0, 0, 0, 8, 0 });
    std::vector<uint8_t> data(4096);
    good &= step("ask a stick that is silent", carry(*port, out, read));
    int result = carry(*port, in, data);
    good &= step("the request is cancelled in time", result == -ETIMEDOUT ? 0 : result == 0 ? -EBADMSG : result);
    std::vector<uint8_t> again { 0x21, 0xff, 0, 0, 0, 0, 0, 0 };
    good &= step("storage reset", carry(*port, 0, again));
    good &= step("unstall", port->unstall(in)) && step("unstall", port->unstall(out));
    std::vector<uint8_t> ready = block(2, 0, { 0 });
    std::vector<uint8_t> state(13);
    good &= step("ask again", carry(*port, out, ready)) && step("answer", carry(*port, in, state)) && state[4] == 2 && state[12] == 0;
    port->giveBack(false);
    return good ? 0 : 1;
}

int main(int count, char **words)
{
    setvbuf(stdout, nullptr, _IOLBF, 0);
    if (count == 2 && strcmp(words[1], "list") == 0) {
        return list();
    }
    if (count == 3 && strcmp(words[1], "orders") == 0) {
        return orders(words[2]);
    }
    if (count == 4 && strcmp(words[1], "cancel") == 0) {
        return cancel(words[2], words[3]);
    }
    if (count != 5) {
        fprintf(stderr, "export list\nexport orders <node>\nexport cancel <node> <file>\nexport <node> <busid> <address> <port>\n");
        return 2;
    }

    struct sigaction action = {};
    action.sa_handler = [](int) { s_Stop.ring(); };
    sigaction(SIGTERM, &action, nullptr);
    sigaction(SIGINT, &action, nullptr);

    int door = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    int on = 1;
    setsockopt(door, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_port = htons(uint16_t(atoi(words[4])));
    if (inet_pton(AF_INET, words[3], &address.sin_addr) != 1 || bind(door, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0
            || listen(door, 1) != 0) {
        perror("export: port");
        return 2;
    }

    int fault = 0;
    std::unique_ptr<UsbfsPort> port = UsbfsPort::open(words[1], fault);
    if (port) {
        port->setBusid(words[2]);
        fault = port->take();
    }
    if (fault != 0) {
        printf("export: cannot take it: %s\n", strerror(-fault));
        return 1;
    }
    printf("export: taken, pieces of %u KB, %u KB at once\n", port->largest() / 1024, port->budget() / 1024);

    UsbEngine::End end = UsbEngine::Stopped;
    for (;;) {
        pollfd waits[2] = { { s_Stop.handle(), POLLIN, 0 }, { door, POLLIN, 0 } };
        if (poll(waits, 2, -1) < 0 && errno != EINTR) {
            break;
        }
        if (s_Stop.rung()) {
            break;
        }
        if (!waits[1].revents) {
            continue;
        }
        int fd = accept4(door, nullptr, nullptr, SOCK_CLOEXEC);
        if (fd < 0) {
            continue;
        }
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
        UsbFdPipe pipe(fd);
        UsbEngine engine(*port, pipe, s_Stop, words[2]);
        engine.onStarted([]() { printf("export: in use\n"); });
        end = engine.run();
        UsbEngine::Traffic traffic = engine.traffic();
        static const char *const ends[] = { "stopped", "peer left", "peer wrong", "peer silent", "device left", "broken" };
        printf("export: %s after %llu requests, %llu KB to the PC, %llu KB to the device, %zu KB held at most%s\n", ends[end],
               static_cast<unsigned long long>(traffic.requests), static_cast<unsigned long long>(traffic.toPeer / 1024),
               static_cast<unsigned long long>(traffic.toDevice / 1024), engine.mostHeld() / 1024, engine.settled() ? "" : ", NOT settled");
        if (!engine.settled() || end == UsbEngine::DeviceLeft) {
            break;
        }
    }
    port->giveBack(true);
    printf("export: given back\n");
    return end == UsbEngine::DeviceLeft ? 3 : 0;
}
