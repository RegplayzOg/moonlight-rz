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

static UsbBell s_Stop;

static int list()
{
    static const char *const kinds[] = { "storage", "phone", "other" };
    for (const UsbFound &one : UsbScout().look()) {
        printf("%s %s %s %llu %s [%s]\n", one.port.c_str(), one.node.c_str(), kinds[one.kind],
               static_cast<unsigned long long>(one.bytes), one.allowed ? "allowed" : "locked", one.name.c_str());
    }
    return 0;
}

int main(int count, char **words)
{
    setvbuf(stdout, nullptr, _IOLBF, 0);
    if (count == 2 && strcmp(words[1], "list") == 0) {
        return list();
    }
    if (count != 5) {
        fprintf(stderr, "export list\nexport <node> <busid> <address> <port>\n");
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
