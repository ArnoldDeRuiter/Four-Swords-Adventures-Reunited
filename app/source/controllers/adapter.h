// A USB adapter for GameCube controllers (Nintendo's, or another in its Wii U mode)
#pragma once
#include <cstdint>
void startAdapter();
void stopAdapter();
void updateAdapter(); // Once a frame: reads again after a problem
uint16_t gameCubeKeys(int port, bool &connected); // As GBA keys
void adapterTest(int port, const uint8_t *nine); // As if the adapter reported this for a port
void adapterRumble(uint32_t ports); // Which should, a bit each
extern volatile uint32_t adapterReports, adapterErrors; // For the log
extern volatile bool adapterThere;
