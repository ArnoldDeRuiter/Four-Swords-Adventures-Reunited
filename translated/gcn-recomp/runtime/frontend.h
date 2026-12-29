// What a game may do itself in the SDL frontend: its own controllers, more on the screen than the
// game's picture, and more sound. Set from a static initializer; null leaves it to the frontend.
#pragma once
#include <cstdint>
union SDL_Event;

struct Frontend {
    void (*start)() = nullptr;                               // the window and its GL are there
    void (*stop)() = nullptr;                                // before the process ends
    bool (*event)(const SDL_Event& e) = nullptr;             // true: the frontend ignores it
    void (*pads)() = nullptr;                                // instead of reading the first controller
    void (*place)(int w, int h, int rect[4]) = nullptr;      // where the picture goes: x, y from the top, width, height
    void (*overlay)(int w, int h) = nullptr;                 // drawn after it. Leaves the GL state as a blit would
    void (*presented)(unsigned texture, const float rect[4]) = nullptr; // the picture itself, before it is shown
    bool (*again)() = nullptr;                               // show the kept picture again, with no new one from the game
    void (*mix)(int16_t* out, int frames) = nullptr;         // adds to the sound, 48 kHz stereo, on the audio thread
};
extern Frontend g_frontend;

namespace gx {
void render_keep_picture(bool on);  // copy each presented picture, for render_show_again
bool render_show_again();           // false if there is none
void render_set_sharp(bool on);     // 16-colour art with crisp texels instead of bilinear ones
void render_set_internal_scale(int scale);  // at any time, on the thread that draws
}
// Holds the guest's clock from any thread; no time passes for the game.
void clock_hold(bool on);
