// Packs the TV's picture for the 3DS systems, on two of the processor's cores in the time that the GBAs leave
#pragma once
#include <cstdint>
struct Packed;
void stopTvPacker();
// For the network's thread. Both return at once
void packPicture(uint32_t missing, int quality); // Begins on the newest picture, if there is one and nothing is being packed.
                                                 // It gets what's different from the last one, and these pieces
const Packed *packedPicture(); // Once for each: when it's done. It stays until packPicture is called after the next one is out
void forgetPicture(); // The next one is packed whole

struct TvPackerStats {
    uint32_t pictures, pieces, microseconds, most; // From the beginning to the end of each
};
extern TvPackerStats tvPackerStats;
