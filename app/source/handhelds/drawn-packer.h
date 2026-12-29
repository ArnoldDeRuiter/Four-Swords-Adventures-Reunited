// For the 3DS systems that draw the TV's picture themselves: copies the game's drawing at the end of a picture, and makes a package of it on a thread of
// its own (drawn-maker.h)
#pragma once
#include <cstdint>
#include "../../../handheld/tv.h"
struct Gx;

// For the game's thread
void offerDrawing(const Gx &start, const uint8_t *commands, uint32_t size); // Each picture's. It's only copied if one is wanted
void textureChanged(const uint8_t *from, uint32_t size); // Or its colors, or it's new. When it's drawn, so that a 3DS gets it as it is then
void groundAt(const uint8_t *table, uint32_t size, bool moves); // The corners or colors of a map that's drawn. Moves: they aren't in their usual places
uint32_t oldestRead(); // The oldest picture that's still read on another thread, or this one: commands it uses mustn't go yet

// For the network's thread. All return at once
enum class Drawn3ds { NOTHING, CANT, WAITS, THINGS, READY, DRAWING }; // Not done yet; can't be drawn; all it still needs is on its way; only things for later; all of those are there, or few enough to go with a drawing; a drawing
void packDrawing(const TvSender::AllFates &fates, bool onlyThings, int every); // From the next picture on, or one of so many. Only the things: for one picture, and nothing while one is made
Drawn3ds packedDrawing(const Packed *&p); // Once for each, and nothing until the last one was sent or dropped. p, if there is one, stays until AT_ONCE others came after it
void drawingsHaveWaves(bool all); // Whether the app on all of them knows those
void drawingSent(uint32_t number); // What packedDrawing gave last goes out as this one
void dropDrawings(); // Neither that nor what's still made is sent, and no more is wanted
void forgetDrawings(); // One of the 3DS systems has nothing any more
void stopDrawnPacker();

struct DrawnStats { // So far
    uint32_t drawings, loads, bytes, microseconds, most, cant, copied; // Most: microseconds for one. Copied: microseconds of the game's thread
    uint32_t textures, meshes, squeezed, begun, ended; // Begun and ended: how often it changed to drawing and back
    uint32_t shimmers; // What was left out
    uint32_t overwrites; // Textures that the game had changed already when it was their picture's turn
    uint32_t missed, late; // Pictures that weren't taken as two were still under way, and how many took longer to make than a picture lasts
    const char *why; // Why it couldn't be drawn, the last time
};
extern DrawnStats drawnStats;
const char *drawnTroubles(); // How often there was each reason
