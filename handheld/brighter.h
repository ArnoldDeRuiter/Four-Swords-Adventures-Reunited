// Makes the TV's and the GBA's pictures a little brighter, each where its colors are made. Not with the screens' own tables: on a real 3DS
// their first places got the last ones' colors, so black was white, and an emulator doesn't have them at all
#pragma once
#include <algorithm>

struct Brighter {
    static const int GAIN = 276; // Of 256. Black stays black
    static int of(int color, int most) { return std::min((color * GAIN + 128) >> 8, most); }
};
