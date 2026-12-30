// What Windows calls the parts of a network that lan.h uses
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define NOGDI
#include <winsock2.h>
#include <ws2tcpip.h>
#define poll WSAPoll
#undef near
#undef far
#undef NEAR
#undef FAR
#undef small

inline bool startWinsock() {
    static const bool started = [] {
        WSADATA data;
        return !WSAStartup(MAKEWORD(2, 2), &data);
    }();
    return started;
}
