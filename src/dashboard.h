#ifndef DASHBOARD_H
#define DASHBOARD_H

#include <Arduino.h>

#include "watch.h"

#define DASHBOARD_MARKET_COUNT 3
#define DASHBOARD_WORLD_CLOCK_COUNT 2
#define DASHBOARD_CONFIG_PATH "/dashboard-config.json"
#define DASHBOARD_DATA_PATH "/dashboard-data.json"
#define DASHBOARD_CONFIG_VERSION 3

enum DashboardPageId : uint8_t {
    DASHBOARD_PAGE_CLOCK = 0,
    DASHBOARD_PAGE_PHOTOS,  // slideshow of the uploaded JPEGs in /image/
    DASHBOARD_PAGE_SPOTIFY, // now playing; available only while a track is on or recent
    // No weather page: every clock face already draws the weather, and we only fetch one
    // forecast day, so a separate page had nothing extra to show. Removed 2026-09-17.
    DASHBOARD_PAGE_MARKETS,
    DASHBOARD_PAGE_HOME,
    DASHBOARD_PAGE_FOCUS,
    DASHBOARD_PAGE_WORLD,
    DASHBOARD_PAGE_EVENT,
    DASHBOARD_PAGE_QUOTE,
    DASHBOARD_PAGE_STATUS,
    DASHBOARD_PAGE_FACE,    // Buddy, the animated face
    DASHBOARD_PAGE_COUNT
};

// Clock face layouts. Adding one means a new renderer + a new dynamic updater in display.cpp.
enum DashboardClockFaceId : uint8_t {
    DASHBOARD_CLOCK_FACE_CARDS = 0,  // rounded time card over a weather card
    DASHBOARD_CLOCK_FACE_BOLD,       // full-bleed, biggest glanceable type
    DASHBOARD_CLOCK_FACE_MATRIX,     // instrument panel: two zones of bordered tiles
    DASHBOARD_CLOCK_FACE_RADIAL,     // perimeter arc gauges around centred digits
    DASHBOARD_CLOCK_FACE_MOVING,     // the first of the WATCH_COUNT moving faces in watch.h
    DASHBOARD_CLOCK_FACE_COUNT = DASHBOARD_CLOCK_FACE_MOVING + WATCH_COUNT
};

// Which Spotify player layout to draw. Designs in design/spotify-face-*.html.
enum DashboardSpotifyFaceId : uint8_t {
    DASHBOARD_SPOTIFY_FACE_ART = 0,  // album art beside the track, telemetry strip below
    DASHBOARD_SPOTIFY_FACE_TEXT,     // no art, no JPEG decode: type and vector primitives
    DASHBOARD_SPOTIFY_FACE_RADIAL,   // 360 degree progress ring with a needle head
    DASHBOARD_SPOTIFY_FACE_TURNTABLE,// spinning record, circular art, tracking tonearm
    DASHBOARD_SPOTIFY_FACE_COUNT
};

enum DashboardThemeId : uint8_t {
    DASHBOARD_THEME_AURORA = 0,
    DASHBOARD_THEME_SUNSET,
    DASHBOARD_THEME_TERMINAL,
    DASHBOARD_THEME_COUNT
};

struct WeatherData {
    char location[24];
    char condition[24];
    int temperature;
    int high;
    int low;
    int rainChance;
    int weatherCode;      // WMO code from Open-Meteo; picks the weather icon. -1 = unknown.
    int sunriseMinutes;   // local minutes past midnight, -1 if unknown
    int sunsetMinutes;    // local minutes past midnight, -1 if unknown
    int humidity;         // relative humidity %, -1 if unknown
    int pressure;         // surface pressure hPa, -1 if unknown
};

struct MarketData {
    bool enabled;
    char symbol[12];
    char label[16];
    float price;
    float change;
    float changePercent;
};

struct FocusData {
    char label[24];
    bool running;
    bool breakMode;
    bool autoRestart;  // begin the next round by itself
    uint16_t durationMinutes;
    uint32_t remainingSeconds;
    uint32_t updatedAtEpoch;
};

struct WorldClockData {
    bool enabled;
    char label[16];
    long offsetSeconds;
};

struct EventData {
    char title[32];
    char subtitle[24];
    uint32_t remainingSeconds;
    uint32_t updatedAtEpoch;
};

struct QuoteData {
    char text[96];
    char author[24];
};

struct StatusData {
    char line1[32];
    char line2[32];
};

struct DashboardConfig {
    uint16_t version;
    uint8_t theme;
    bool customThemeEnabled;
    char customBackground[8];
    char customSurface[8];
    char customAccent[8];
    char customText[8];
    bool nightModeEnabled;
    uint16_t nightStartMinutes;
    uint16_t nightEndMinutes;
    uint8_t nightBrightness;
    bool nightThemeEnabled;
    uint8_t nightTheme;
    bool nightCustomThemeEnabled;
    char nightCustomBackground[8];
    char nightCustomSurface[8];
    char nightCustomAccent[8];
    char nightCustomText[8];
    bool rotationEnabled;
    uint16_t rotationIntervalSec;
    bool use24Hour;
    bool showSeconds;
    bool showIp;
    char clockHourColor[8];    // hex, e.g. "#8AB4F8" - hours on the clock face
    char clockMinuteColor[8];  // minutes
    char clockSecondColor[8];  // the small seconds
    uint8_t clockFace;         // DashboardClockFaceId - which clock layout to draw
    uint8_t spotifyFace;       // DashboardSpotifyFaceId - which player layout to draw
    uint16_t photoIntervalSec; // seconds each photo is held in the slideshow
    bool photoShuffle;         // pick the next photo at random instead of in order
    bool newFaceDaily;            // show a different clock face every day
    bool stayOnBuddy;             // keep the Buddy page up instead of rotating
    bool breakEnabled;            // repeating water and break reminder
    uint16_t breakEveryMinutes;   // time between two breaks
    uint16_t breakLengthMinutes;  // how long each break stays on screen
    uint16_t breakStartMinutes;   // working hours, local minutes past midnight
    uint16_t breakEndMinutes;
    bool breakWeekdaysOnly;
    bool breakWalk;               // every second break is for walking instead of water
    bool breakFlash;              // flash the screen when a break or a timer calls
    bool enabledPages[DASHBOARD_PAGE_COUNT];
};

struct DashboardData {
    WeatherData weather;
    MarketData markets[DASHBOARD_MARKET_COUNT];
    FocusData focus;
    WorldClockData worldClocks[DASHBOARD_WORLD_CLOCK_COUNT];
    EventData event;
    QuoteData quote;
    StatusData status;
};

extern DashboardConfig dashboardConfig;
extern DashboardData dashboardData;

void dashboardInit();
void dashboardResetToDefaults();
bool dashboardLoadConfig();
bool dashboardLoadData();
bool dashboardSaveConfig();
bool dashboardSaveData();
bool dashboardSaveAll();
bool dashboardApplyConfigJson(const String &json, String *error = nullptr);
bool dashboardApplyDataJson(const String &json, String *error = nullptr);
bool dashboardPreviewConfigJson(const String &json, String *error = nullptr);
bool dashboardPreviewDataJson(const String &json, String *error = nullptr);
void dashboardDiscardDraftChanges();
bool dashboardHasDraftChanges();
void dashboardBuildConfigJson(String &json);
void dashboardBuildDataJson(String &json);
void dashboardBuildFullJson(String &json);
bool dashboardSyncRuntimeState();
uint8_t dashboardFirstEnabledPage();
uint8_t dashboardNextEnabledPage(uint8_t currentPage);
bool dashboardPageEnabled(uint8_t pageId);
const char* dashboardPageName(uint8_t pageId);
uint32_t dashboardCurrentEpoch();
int32_t dashboardFocusRemainingSeconds();
int32_t dashboardEventRemainingSeconds();
// Seconds left in the break that is on now, 0 when there is none.
int32_t dashboardBreakSecondsLeft();
// Seconds until the next break today, -1 when there is none left.
int32_t dashboardNextBreakSeconds();
// Counts up with every break, so each one can show a different message.
uint32_t dashboardBreakNumber();
// True when the break on screen, or the next one, is for walking.
bool dashboardBreakIsWalk();
void dashboardStartBreak(uint32_t seconds, bool walk);
void dashboardStopBreak();
// The user's own reminder lines, one per row. They stay in flash and are read one at a
// time, so they cost no memory. An empty text brings the built-in lines back.
String dashboardBreakLines(bool walk);
bool dashboardSaveBreakLines(bool walk, const String &text);
String dashboardBreakLine(bool walk, uint32_t number);  // "" when there are none
// True for a short while after a focus timer has run out.
bool dashboardFocusDone();
uint8_t dashboardClockFace();  // the clock face to show today
bool dashboardNightModeActive();
int dashboardEffectiveBrightness(int dayBrightness);

#endif
