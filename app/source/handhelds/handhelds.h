// Nintendo 3DS systems as controllers that also show their player's GBA. They join by local wireless, without a router, with the
// app in handheld/
#pragma once
#include <cstdint>
static const int HANDHELDS = 4;

void startHandhelds();
void stopHandhelds();
uint32_t handheldsLeave(void *); // Closes the network before the HOME menu, and opens it again after
uint32_t handheldsReturn(void *);
uint32_t handheldKeys(int number, bool &connected); // As GBA keys
void seatHandheld(int number, int player); // Whose GBA it shows from now on, or -1
void showToHandhelds(int port, const uint32_t *picture); // Each new picture of a GBA, as the emulator made it
bool handheldHears(int number); // It has the sound of its player's GBA
void soundToHandheld(int number, int sample);
void musicToHandhelds(const int16_t *rightAndLeft, int count); // What the TV plays, 32000 pairs a second. Nothing is done with it if none wants it

struct HandheldNotes { // Of one 3DS, for the report
    uint32_t shown, about, took, longest, silence; // Pictures shown, what link.h says, microseconds until a picture is drawn, the most of those, and the longest it wasn't heard
    uint32_t again, begun, holes, errors; // Of the picture's packets, and the TV's sound
    bool there, watches, fast, music, tells; // Tells: the 3DS app is new enough for begun, holes and errors
    uint32_t loss, mended, mends; // Of 1000 packets, lately; parts it made itself, and packets for that
    uint32_t drawing; // What a 3DS that draws itself needs for a picture, as link.h has it
};
bool handheldNotes(int number, HandheldNotes &); // Sets the longest ones back. False if it was never there
const char *sharingNotes(); // How it goes with one picture for all of them

struct HandheldStats {
    uint32_t music; // Packets of the TV's sound
    uint32_t sounds; // Packets of sound, each sent three times
    uint32_t joined, heard, packets, bytes, again, refused, microseconds; // So far. Again: tiles that got lost
    uint32_t longestSend, sendingSince; // In microseconds. Since when one is on its way, or 0: it shows if one never comes back
    uint32_t tvPackets, tvBytes, tvAgain, tvNeedless, tvUnfinished; // Of the TV's picture. Unfinished: the next one came before it had arrived
    uint32_t gbaPictures, gbaLeftOut, gbaPackets, gbaTwice, gbaBytes, gbaLoose; // Pictures of the GBAs, those left out as the last wasn't out yet, and as in screen.h
    uint32_t notDrawn; // Microseconds of finished pictures, though the 3DS would draw
    uint32_t tvBest; // Pictures at the best quality
    uint32_t tvShown, tvTook, tvQuality; // What the last 3DS that shows it said, as in link.h
};
extern HandheldStats handheldStats;
