// Which release of the game this app is for. "make REGION=pal" defines GAME_PAL
#pragma once
#ifdef GAME_PAL
#define GAME_ID "G4SP01"
#define GAME_REGION "PAL"
void chooseSixtyHertz(); // Before the game starts
#else
#define GAME_ID "G4SE01"
#define GAME_REGION "US"
#endif
