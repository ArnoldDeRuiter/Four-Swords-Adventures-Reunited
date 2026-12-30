#include "choices.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

Choices choices;
static Choices kept; // As they are in the file
static const char *const path = "choices.txt";

static const struct {
    const char *name;
    int Choices::*value;
    const char *words[3];
} lines[] = {
    { "picture", &Choices::sharp, { "original", "sharp" } },
    { "detail", &Choices::fine, { "fast", "fine" } },
    { "player1", &Choices::playerOne, { "both", "controller", "phone" } },
    { "phonetv", &Choices::phoneTv, { "fast", "sharp" } },
    { "rumble", &Choices::rumble, { "player1", "everyone", "whenhit" } },
    { "fps", &Choices::showSpeed, { "off", "on" } },
#ifdef FOUR_SWORDS_FAST_CLOUDS
    { "clouds", &Choices::fastClouds, { "original", "fast" } },
#endif
};

void readChoices() {
    FILE *f = fopen(path, "r");
    if (!f) return;
    char name[20], word[20];
    while (fscanf(f, "%19s %19s", name, word) == 2) {
        if (!strcmp(name, "gbavolume")) choices.gbaVolume = std::clamp(atoi(word), 0, MOST_VOLUME);
        for (auto &l : lines)
            for (int i = 0; i < 3 && l.words[i]; i++)
                if (!strcmp(name, l.name) && !strcmp(word, l.words[i])) choices.*l.value = i;
    }
    fclose(f);
    kept = choices;
}

void saveChoices() {
    if (!memcmp(&kept, &choices, sizeof(kept))) return; // The SD card needn't be written for nothing
    FILE *f = fopen(path, "w");
    if (!f) return;
    for (auto &l : lines) fprintf(f, "%s %s\n", l.name, l.words[choices.*l.value]);
    fprintf(f, "gbavolume %d\n", choices.gbaVolume);
    if (!fclose(f)) kept = choices;
}
