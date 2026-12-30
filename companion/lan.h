// Carries the packets of handheld/ over a network with UDP, where the 3DS has its own wireless. For Linux, Windows, Android and libnx
#pragma once
#ifdef _WIN32
#include "lan-windows.h"
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <random>
#include <time.h>

// A network carries 1500 bytes at once: 28 are for IP and UDP, and 8 for our head
#define SCREEN_PACKET 1464
#define TV_PACKET_SIZE 1460 // After TvPart
#include "../handheld/link.h"
#include "../handheld/music.h"
#include "../handheld/screen.h"
#include "../handheld/sound.h"
#include "../handheld/tv.h"

namespace lan {
static const uint16_t PORT = 45164;
static const uint32_t MAGIC = 0x46534152; // "FSAR"
static const uint8_t LAN_VERSION = 1; // Goes up when both apps have to be new
static const int MOST = 1536, PLACES = 4;
static const uint32_t GONE_AFTER = 3000000; // Microseconds without a word

struct Head { // All numbers are big-endian. The session is 0 until there is one
    uint32_t magic, session;
};
enum : uint8_t { TV_PART_OF = 0x20, TV_GOT_OF }; // Each with a packet of handheld/tv.h after it
struct TvPart { // The TV's picture is one of 320 by 240, or two by two of those (grid 2) that go out in step
    uint8_t type, stream, grid, unused;
};
enum : uint8_t { HELLO = 0x40, WELCOME, FULL, BYE };
struct Greeting { // The device is a number that it makes up once, so it gets its place back after a dropout
    uint8_t type, version, unused[2];
    uint32_t device, session;
};

inline uint32_t microseconds() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return uint32_t(uint64_t(t.tv_sec) * 1000000 + t.tv_nsec / 1000);
}
#ifdef _WIN32
inline int makeSocket() { return startWinsock() ? int(socket(AF_INET, SOCK_DGRAM, 0)) : -1; } // Its numbers always fit
inline void closeSocket(int fd) { closesocket(fd); }
inline void dontWait(int fd) { u_long yes = 1; ioctlsocket(fd, FIONBIO, &yes); }
inline bool nobodyThere() { return WSAGetLastError() == WSAECONNRESET; } // What an earlier packet of ours came upon
#else
inline int makeSocket() { return socket(AF_INET, SOCK_DGRAM, 0); }
inline void closeSocket(int fd) { close(fd); }
inline void dontWait(int fd) { fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK); }
inline bool nobodyThere() { return errno == ECONNREFUSED; }
#endif
inline bool same(const sockaddr_in &a, const sockaddr_in &b) { return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port; }

class Socket {
public:
    ~Socket() { shut(); }
    bool open(uint16_t port) { // 0: any
        shut();
        fd = makeSocket();
        if (fd < 0) return false;
        const int yes = 1;
        setsockopt(fd, SOL_SOCKET, SO_BROADCAST, (const char *)&yes, sizeof(yes));
        dontWait(fd);
        sockaddr_in at = {};
        at.sin_family = AF_INET;
        at.sin_port = htons(port);
        at.sin_addr.s_addr = htonl(INADDR_ANY);
        if (!bind(fd, (sockaddr *)&at, sizeof(at))) return true;
        shut();
        return false;
    }
    void shut() {
        if (fd >= 0) closeSocket(fd);
        fd = -1;
    }
    bool send(const sockaddr_in &to, uint32_t session, const void *data, int size) {
        uint8_t packet[MOST];
        if (size < 0 || size > MOST - int(sizeof(Head))) return false;
        const Head head = { big(MAGIC), big(session) };
        memcpy(packet, &head, sizeof(head));
        memcpy(packet + sizeof(head), data, size);
        // What there's no room for is left out, as everything goes out again
        return sendto(fd, (const char *)packet, size + sizeof(head), 0, (const sockaddr *)&to, sizeof(to)) >= 0;
    }
    int receive(sockaddr_in &from, uint32_t &session, uint8_t *data) { // Returns the size, 0 if it isn't ours, or -1 if there's none
        uint8_t packet[MOST];
        socklen_t length = sizeof(from);
        const int size = recvfrom(fd, (char *)packet, sizeof(packet), 0, (sockaddr *)&from, &length);
        if (size < 0) return nobodyThere() ? 0 : -1;
        Head head;
        if (size <= int(sizeof(head))) return 0;
        memcpy(&head, packet, sizeof(head));
        if (big(head.magic) != MAGIC) return 0;
        session = big(head.session);
        memcpy(data, packet + sizeof(head), size - sizeof(head));
        return size - sizeof(head);
    }
    void wait(int milliseconds) const {
        pollfd p = {};
        p.fd = fd, p.events = POLLIN;
        poll(&p, 1, milliseconds);
    }

private:
    int fd = -1;
};

// The console's end: up to four devices, each with a place of its own
class Host {
public:
    int loseEvery = 0; // For tests: every so many packets don't go out
    bool open(uint16_t port = PORT) { return socket.open(port); }
    bool there(int place) const { return peers[place].there; }
    uint32_t joined(int place) const { return peers[place].joins; } // Changes when it begins anew

    template <typename Read> void receive(Read read) { // Read(place, data, size)
        alignas(8) uint8_t data[MOST];
        sockaddr_in from = {};
        uint32_t session = 0;
        for (int i = 0, size; i < 64 && (size = socket.receive(from, session, data)) >= 0; i++) {
            if (!size) continue;
            if (!session) {
                if (data[0] == HELLO && size >= int(sizeof(Greeting))) greet(from, data);
                continue;
            }
            for (Peer &p : peers) {
                if (!p.there || p.session != session) continue;
                p.at = from; // Not always where it asked from: a computer can be on a network twice, with a cable and without
                p.heard = microseconds();
                if (data[0] == BYE) p.there = false;
                else read(int(&p - peers), data, size);
            }
        }
        for (Peer &p : peers)
            if (p.there && microseconds() - p.heard > GONE_AFTER) p.there = false;
    }
    void send(int place, const void *data, int size) {
        const Peer &p = peers[place];
        if (!p.there || (loseEvery && ++sent % loseEvery == 0)) return;
        socket.send(p.at, p.session, data, size);
    }

private:
    struct Peer {
        bool there = false;
        sockaddr_in at = {}, asked = {};
        uint32_t device = 0, session = 0, heard = 0, joins = 0;
    } peers[PLACES];
    Socket socket;
    uint32_t sent = 0;
    std::random_device random;

    Peer *placeFor(uint32_t device) {
        for (Peer &p : peers)
            if (p.device == device && p.joins) return &p;
        for (Peer &p : peers) // One that was never used first, so others can come back to theirs
            if (!p.joins) return &p;
        for (Peer &p : peers)
            if (!p.there) return &p;
        return nullptr;
    }
    void greet(const sockaddr_in &from, const uint8_t *data) {
        Greeting g;
        memcpy(&g, data, sizeof(g));
        Greeting answer = { WELCOME, LAN_VERSION, {}, g.device, 0 };
        if (g.version == LAN_VERSION) {
            Peer *const p = placeFor(big(g.device));
            if (!p) answer.type = FULL;
            else {
                if (!p->there || !same(p->asked, from)) { // Otherwise only our answer got lost
                    p->there = true, p->at = p->asked = from, p->device = big(g.device), p->joins++;
                    do p->session = random();
                    while (!p->session);
                }
                p->heard = microseconds();
                answer.session = big(p->session);
            }
        }
        socket.send(from, 0, &answer, sizeof(answer));
    }
};

// The device's end
class Client {
public:
    enum State { SEARCHING, JOINED, NO_PLACE, UNLIKE };
    int loseEvery = 0; // For tests
    uint32_t joins = 0;

    bool open(uint32_t device_, const char *address, uint16_t port = PORT) { // No address: it asks everyone
        device = device_;
        state = SEARCHING;
        target = {};
        target.sin_family = AF_INET;
        target.sin_port = htons(port);
        if (!address || !*address) target.sin_addr.s_addr = htonl(INADDR_BROADCAST);
        else if (inet_pton(AF_INET, address, &target.sin_addr) != 1) return false;
        asked = microseconds() - ASK_EVERY;
        return socket.open(0);
    }
    void shut() {
        const uint8_t bye[2] = { BYE, 0 };
        if (state == JOINED) send(bye, sizeof(bye));
        state = SEARCHING;
        socket.shut();
    }
    State now() const { return state; }
    void wait(int milliseconds) const { socket.wait(milliseconds); }

    template <typename Read> void receive(Read read) { // Read(data, size)
        alignas(8) uint8_t data[MOST];
        sockaddr_in from = {};
        uint32_t with = 0;
        for (int i = 0, size; i < 64 && (size = socket.receive(from, with, data)) >= 0; i++) {
            if (!size) continue;
            if (!with) {
                if (state != JOINED && size >= int(sizeof(Greeting))) answered(from, data);
            }
            else if (state == JOINED && with == session && same(from, host)) {
                heard = microseconds();
                if (!loseEvery || ++got % loseEvery) read(data, size);
            }
        }
        const uint32_t t = microseconds();
        if (state == JOINED && t - heard > GONE_AFTER) state = SEARCHING;
        if (state == JOINED || t - asked < ASK_EVERY) return;
        asked = t;
        const Greeting hello = { HELLO, LAN_VERSION, {}, big(device), 0 };
        socket.send(target, 0, &hello, sizeof(hello));
    }
    void send(const void *data, int size) {
        if (state == JOINED) socket.send(host, session, data, size);
    }

private:
    static const uint32_t ASK_EVERY = 250000;
    Socket socket;
    State state = SEARCHING;
    sockaddr_in target = {}, host = {};
    uint32_t device = 0, session = 0, heard = 0, asked = 0, got = 0;

    void answered(const sockaddr_in &from, const uint8_t *data) {
        Greeting g;
        memcpy(&g, data, sizeof(g));
        if (big(g.device) != device) return;
        if (g.type == FULL) state = NO_PLACE;
        else if (g.type != WELCOME) return;
        else if (g.version != LAN_VERSION || !g.session) state = UNLIKE;
        else state = JOINED, session = big(g.session), host = from, heard = microseconds(), joins++;
    }
};
}
