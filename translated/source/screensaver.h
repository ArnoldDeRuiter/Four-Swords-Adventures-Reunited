// Keeps the TV's screen saver away while people play on phones or controllers. Only an LG TV needs it
#pragma once
#ifdef __WEBOS__
void startScreensaver();
void someonePlays(); // Whenever something is pressed that isn't the TV's own remote
#else
inline void startScreensaver() {}
inline void someonePlays() {}
#endif
