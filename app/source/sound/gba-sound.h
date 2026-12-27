// What the GBAs play, which in this game is a short tune when a player's own screen comes on. It comes out of their controller:
// the GamePad, a 3DS, or a Wii Remote unless the options say no. The others have no speaker, so there it's on the TV
#pragma once
#include <cstdint>
void startGbaSound(); // After startSound
void stopGbaSound(); // Before stopSound, and before the controllers are let go
void gbaPlays(int port, int sample); // From the GBA's own thread, 32768 times in a second of its time
void updateGbaSound(const int *controllers, bool quiet); // Once a frame. Controllers are numbered as in rumble.h
void tryRemoteSound(); // A short beep on the Wii Remotes, to hear how loud they are
struct GbaSoundStats {
    uint32_t tunes, packets, busy; // How often one began; what was sent to Wii Remotes, and how often one couldn't take it yet
    uint32_t speakers; // Wii Remotes whose speaker is on, a bit each
};
extern GbaSoundStats gbaSoundStats;
