// Replaces the decoder of the game's movies by a faster one (movie.h), which runs on another core
#pragma once
#include <cstdint>
void startMovies(); // The thread that decodes
void stopMovies();
bool movieDecoded(); // Once for each picture that's done
void wakeMovie(); // Lets the game's movie player go on
extern uint32_t moviePictures, movieMicroseconds; // For the reports
