#pragma once
#include <cstdint>
bool startSound(uint8_t *aram); // Once, before the game starts
void stopSound();
bool soundPartMixed(int &number); // Once for each of a frame's parts that's done
bool soundPartReady(); // There's one to tell the game about
bool soundMixing(); // The game waits for one
int playSound(const int16_t *samples, int count); // Pairs of right and left at 32 kHz; returns how much too many are waiting
struct SoundStats {
    uint32_t parts, voices, mixMicroseconds, gaps;
    uint32_t late, waited, repeated; // Parts that took so long that the game wanted to drop a note, blocks that came late, and ones played twice
};
extern SoundStats soundStats;
extern uint32_t recordFrom, recordSeconds; // For tests: keeps what's played from a frame on in sound.wav
void quietSound(bool on); // Lets what's mixed go unheard, for the menu
