#ifndef WATCH_H
#define WATCH_H

#include <Arduino.h>

// The moving clock faces. Each one is drawn from shapes with the same tools as Buddy.

enum WatchFace : uint8_t {
    WATCH_CLASSIC = 0,
    WATCH_BUDDY,
    WATCH_EYES,
    WATCH_FLIP,
    WATCH_WORDS,
    WATCH_GRID,
    WATCH_SKY,
    WATCH_GIANT,
    WATCH_RINGS,
    WATCH_PLANETS,
    WATCH_RETRO,
    WATCH_NEON,
    WATCH_HINDI,
    WATCH_SCOREBOARD,
    WATCH_DAY_BAR,
    WATCH_LIGHTHOUSE,
    WATCH_COUNT
};

// Everything a face may want to show.
struct WatchInfo {
    bool timeKnown;
    bool use24Hour;
    uint8_t hour;      // 0 to 23
    uint8_t minute;
    uint8_t second;
    uint8_t day;
    uint8_t month;     // 0 = January, like tm_mon
    uint8_t weekday;   // 0 = Sunday
    uint16_t yearDay;  // 0 = 1 January
    bool leapYear;
    bool hasWeather;
    int temperature;
    const char *condition;
    int sunrise;       // local minutes, -1 if unknown
    int sunset;
    int workStart;     // local minutes
    int workEnd;
    int32_t nextBreak; // seconds, -1 if none is left today
    bool nextBreakIsWalk;
};

void watchOpen(uint8_t face);
void watchClose();
bool watchIsOpen();
void watchTick(const WatchInfo &info);  // call often; draws only what has changed

#endif
