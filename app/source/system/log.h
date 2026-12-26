// What the app writes down while it runs: boot-log.txt has messages, start-steps.txt how far starting and closing got
#pragma once
#include <coreinit/thread.h>
void startLog(); // From the game's thread, before anything else here
void note(const char *format, ...); // Writes a line. Can be called from anywhere, also from the game's small stacks
void noteStep(const char *step); // For problems before the log can start, or after it's gone
// Waits until a thread has ended, but not for longer than this, as closing must never hang the console. If it takes longer, its
// name goes to start-steps.txt
void waitForEnd(OSThread *thread, const char *name, int seconds = 5);
