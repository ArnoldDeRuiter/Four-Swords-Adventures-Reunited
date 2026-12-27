// Writes how the game is doing to boot-watch.txt now and then, and whenever it seems stuck
#pragma once
void startReports(); // From the game's thread
void stopReports();
const char *waitingReports(int &size); // Those not written yet, for when the app crashes
void startProfile(); // Notes where the game spends its time for 12 seconds, in profile.txt
