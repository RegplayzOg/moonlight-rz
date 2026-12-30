#include <enet/enet.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <arpa/inet.h>

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static void fill(ENetAddress* address, const char* ip, int port) {
    struct sockaddr_in in = {0};
    in.sin_family = AF_INET;
    inet_pton(AF_INET, ip, &in.sin_addr);
    enet_address_set_address(address, (struct sockaddr*)&in, sizeof(in));
    enet_address_set_port(address, port);
}

static int serve(const char* ip) {
    ENetAddress address = {0};
    fill(&address, ip, 47999);
    ENetHost* host = enet_host_create(AF_INET, &address, 4, 1, 0, 0);
    if (!host) return 1;
    for (;;) {
        ENetEvent event;
        if (enet_host_service(host, &event, 100) > 0 && event.type == ENET_EVENT_TYPE_RECEIVE) {
            enet_peer_send(event.peer, 0, enet_packet_create(event.packet->data, event.packet->dataLength, ENET_PACKET_FLAG_RELIABLE));
            enet_packet_destroy(event.packet);
        }
    }
}

static int stream(const char* ip, const char* local, double seconds) {
    ENetAddress remote = {0}, mine = {0};
    ENetEvent event;
    fill(&remote, ip, 47999);
    int bound = strcmp(local, "any") != 0;
    if (bound) fill(&mine, local, 0);
    ENetHost* host = enet_host_create(AF_INET, bound ? &mine : NULL, 1, 1, 0, 0);
    if (!host) return 1;
    ENetPeer* peer = enet_host_connect(host, &remote, 1, 0);
    if (enet_host_service(host, &event, 5000) <= 0 || event.type != ENET_EVENT_TYPE_CONNECT) return 1;
    enet_peer_timeout(peer, 2, 10000, 10000);

    double start = now(), last = start, sent = 0, longest = 0;
    int replies = 0;
    while (now() - start < seconds) {
        if (now() - sent > 0.02) {
            sent = now();
            enet_peer_send(peer, 0, enet_packet_create("x", 1, ENET_PACKET_FLAG_RELIABLE));
        }
        int result = enet_host_service(host, &event, 5);
        if (result < 0) {
            printf("LOST after %.2fs: %s\n", now() - start, strerror(errno));
            return 3;
        }
        if (result > 0) {
            if (event.type == ENET_EVENT_TYPE_DISCONNECT) {
                printf("LOST after %.2fs: timed out\n", now() - start);
                return 3;
            }
            if (event.type == ENET_EVENT_TYPE_RECEIVE) {
                enet_packet_destroy(event.packet);
                if (now() - last > longest) longest = now() - last;
                last = now();
                replies++;
            }
        }
    }
    printf("KEPT: %d replies, longest silence %.2fs, last reply %.2fs before the end\n", replies, longest, now() - last);
    return now() - last < 1 && longest > 0.5 ? 0 : 4;
}

int main(int argc, char** argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (enet_initialize() || argc < 3) return 1;
    return strcmp(argv[1], "serve") == 0 ? serve(argv[2]) : stream(argv[2], argv[3], atof(argv[4]));
}
