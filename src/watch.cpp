#include "watch.h"

#include "display.h"
#include "hindi_digits.h"
#include "pen.h"

namespace {

using namespace pen;

bool isOpen = false;
uint8_t currentFace = WATCH_CLASSIC;
WatchInfo now;
unsigned long secondStartMs = 0;  // when the current second began, for smooth hands
unsigned long minuteStartMs = 0;
unsigned long lastFrameMs = 0;

const char *const kDays[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
const char kMonths[] PROGMEM = "JanFebMarAprMayJunJulAugSepOctNovDec";

// Texts are prepared once for each frame, not once for each strip.
char hourText[4];
char minuteText[4];
char timeText[8];
char dateText[16];   // Wed 23 Dec
char shortDate[8];   // 23 Dec
char weatherText[28];
char breakText[8];
int shownHour = 0;   // the hour as it is written, 1 to 12 or 0 to 23

int minutesNow() {
    return now.hour * 60 + now.minute;
}

bool isDay() {
    const int rise = now.sunrise >= 0 ? now.sunrise : 6 * 60;
    const int set = now.sunset >= 0 ? now.sunset : 18 * 60;
    return minutesNow() >= rise && minutesNow() < set;
}

void prepareTexts() {
    shownHour = now.use24Hour ? now.hour : (now.hour % 12 == 0 ? 12 : now.hour % 12);
    snprintf(hourText, sizeof(hourText), now.use24Hour ? "%02d" : "%d", shownHour);
    snprintf(minuteText, sizeof(minuteText), "%02d", now.minute);
    snprintf(timeText, sizeof(timeText), "%s:%s", hourText, minuteText);
    char month[4] = "";
    memcpy_P(month, kMonths + now.month % 12 * 3, 3);
    month[3] = '\0';
    snprintf(shortDate, sizeof(shortDate), "%d %s", now.day, month);
    snprintf(dateText, sizeof(dateText), "%.3s %s", kDays[now.weekday % 7], shortDate);
    if (now.hasWeather) {
        snprintf(weatherText, sizeof(weatherText), "%d  %.20s", now.temperature, now.condition);
    } else {
        weatherText[0] = '\0';
    }
    if (now.nextBreak >= 0) {
        int at = (minutesNow() * 60 + now.second + now.nextBreak + 30) / 60;
        int hour = at / 60 % 24;
        if (!now.use24Hour) {
            hour = hour % 12 == 0 ? 12 : hour % 12;
        }
        snprintf(breakText, sizeof(breakText), "%d:%02d", hour, at % 60);
    } else {
        strlcpy(breakText, "Done", sizeof(breakText));
    }
}

// --- shapes that several faces share ---------------------------------------------------

void hand(Pen &p, int cx, int cy, int degrees, int length, int back, int w, Color c) {
    const int a = degrees - 90;
    p.line(cx - back * cos256(a) / 256, cy - back * sin256(a) / 256,
           cx + length * cos256(a) / 256, cy + length * sin256(a) / 256, w, c);
}

void degreeRing(Pen &p, int x, int y, int r, Color c, Color inside) {
    p.dot(x, y, r, c);
    p.dot(x, y, r - 2, inside);
}

// One digit built from seven strokes, like an old calculator. `off` shows the unlit ones.
void segments(Pen &p, int x, int y, int w, int h, char digit, int stroke, Color on, int off = -1,
              bool joined = false) {
    static const uint8_t kLit[] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
    const uint8_t lit = digit >= '0' && digit <= '9' ? kLit[digit - '0'] : 0;
    const int g = joined ? 0 : stroke * 3 / 4;
    const int middle = y + h / 2;
    const int16_t strokes[7][4] = {
        {static_cast<int16_t>(x + g), static_cast<int16_t>(y), static_cast<int16_t>(x + w - g), static_cast<int16_t>(y)},
        {static_cast<int16_t>(x + w), static_cast<int16_t>(y + g), static_cast<int16_t>(x + w), static_cast<int16_t>(middle - g)},
        {static_cast<int16_t>(x + w), static_cast<int16_t>(middle + g), static_cast<int16_t>(x + w), static_cast<int16_t>(y + h - g)},
        {static_cast<int16_t>(x + g), static_cast<int16_t>(y + h), static_cast<int16_t>(x + w - g), static_cast<int16_t>(y + h)},
        {static_cast<int16_t>(x), static_cast<int16_t>(middle + g), static_cast<int16_t>(x), static_cast<int16_t>(y + h - g)},
        {static_cast<int16_t>(x), static_cast<int16_t>(y + g), static_cast<int16_t>(x), static_cast<int16_t>(middle - g)},
        {static_cast<int16_t>(x + g), static_cast<int16_t>(middle), static_cast<int16_t>(x + w - g), static_cast<int16_t>(middle)},
    };
    for (int pass = 0; pass < 2; ++pass) {  // unlit strokes first, so lit ones lie on top
        for (int i = 0; i < 7; ++i) {
            const bool isLit = lit & (1 << i);
            if (pass == 0 ? (!isLit && off >= 0) : isLit) {
                p.line(strokes[i][0], strokes[i][1], strokes[i][2], strokes[i][3], stroke,
                       isLit ? on : static_cast<Color>(off));
            }
        }
    }
}

char hourTens() { return shownHour >= 10 || now.use24Hour ? '0' + shownHour / 10 : ' '; }
char hourOnes() { return '0' + shownHour % 10; }

void stars(Pen &p, uint32_t t, int count, int height) {
    for (int i = 0; i < count; ++i) {
        const bool twinkle = (t / 700 + i) % 9 == 0;
        const int size = twinkle ? 1 : 2;
        p.box((i * i * 37 + i * 83 + 17) % 238, (i * i * 13 + i * 59 + 7) % height, size, size, WHITE);
    }
}

// The largest of the four letter fonts in which the word fits.
uint8_t fittingFont(const char *text, int width) {
    for (int font = EXTRA; font > SMALL; --font) {
        tft.setFreeFont(kFonts[font]);
        if (tft.textWidth(text) <= width) {
            return font;
        }
    }
    return SMALL;
}

// --- the faces ----------------------------------------------------------------------------

void drawClassic(Pen &p, uint32_t t) {
    for (int i = 0; i < 60; ++i) {
        const bool major = i % 5 == 0;
        const int inner = major ? 100 : 110;
        const int a = i * 6;
        p.line(120 + inner * cos256(a) / 256, 120 + inner * sin256(a) / 256,
               120 + 115 * cos256(a) / 256, 120 + 115 * sin256(a) / 256, major ? 5 : 2, major ? WHITE : GRAY);
    }
    p.text(120, 34, "12", LARGE, WHITE);
    p.text(206, 120, "3", LARGE, WHITE);
    p.text(120, 206, "6", LARGE, WHITE);
    p.text(34, 120, "9", LARGE, WHITE);
    char day[4];
    snprintf(day, sizeof(day), "%d", now.day);
    p.round(146, 107, 42, 26, 5, NAVY);
    p.text(167, 120, day, SMALL, WHITE);
    hand(p, 120, 120, (now.hour % 12) * 30 + now.minute / 2, 58, 0, 12, WHITE);
    hand(p, 120, 120, now.minute * 6 + now.second / 10, 88, 0, 8, WHITE);
    const int glide = min(5, static_cast<int>((millis() - secondStartMs) / 167));
    hand(p, 120, 120, now.second * 6 + glide, 94, 22, 3, RED);
    p.dot(120, 120, 8, RED);
}

void drawBuddy(Pen &p, uint32_t t) {
    const int open = blinking(t) ? 4 : 30;
    eye(p, kLeft + lookX(t), 66, TEAL, 24, open);
    eye(p, kRight + lookX(t), 66, TEAL, 24, open);
    blush(p, 114);
    p.text(120, 160, timeText, TIME, WHITE);
    p.text(120, 214, dateText, SMALL, TEAL);
}

void drawEyes(Pen &p, uint32_t t) {
    const bool shut = t % 9000 > 8780;
    const int look = lookX(t) / 2;
    for (int side = -1; side <= 1; side += 2) {
        const int x = 120 + side * 53;
        if (shut) {
            p.round(x - 47, 86, 94, 8, 4, TEAL);
        } else {
            p.round(x - 47, 40, 94, 98, 24, TEAL);
            p.text(x + look, 90, side < 0 ? hourText : minuteText, TIME, INK);
            p.dot(x - 30, 57, 6, WHITE);
        }
    }
    blush(p, 164);
    smile(p, TEAL, 24, 9, 178);
    p.text(120, 220, kDays[now.weekday % 7], SMALL, GRAY);
}

void drawFlip(Pen &p, uint32_t t) {
    const int flip = static_cast<int>((millis() - minuteStartMs) / 12);  // 0 to 59 while a card falls
    for (int side = -1; side <= 1; side += 2) {
        const int x = 120 + side * 59;
        p.round(x - 55, 46, 110, 122, 12, INK);
        p.text(x, 107, side < 0 ? hourText : minuteText, TIME_BIG, WHITE);
        if (flip < 59 && now.second < 3 && (side > 0 || now.minute == 0)) {
            p.round(x - 55, 46 + flip, 110, 61 - flip, 6, GRAY);
        }
        p.box(x - 55, 105, 110, 4, BLACK);
        p.box(x - 55, 98, 5, 18, GRAY);
        p.box(x + 50, 98, 5, 18, GRAY);
    }
    if (!now.use24Hour) {
        p.text(12, 26, now.hour < 12 ? "AM" : "PM", SMALL, ORANGE, LEFT);
    }
    p.text(now.hasWeather ? 14 : 62, 202, dateText, MEDIUM, ORANGE, LEFT);
    if (now.hasWeather) {
        char value[8];
        snprintf(value, sizeof(value), "%d", now.temperature);
        p.text(216, 202, value, MEDIUM, ORANGE, RIGHT);
        degreeRing(p, 224, 194, 4, ORANGE, BLACK);
    }
}

const char kNumberWords[][13] PROGMEM = {
    "twelve", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten",
    "eleven", "twelve", "thirteen", "fourteen", "quarter", "sixteen", "seventeen", "eighteen",
    "nineteen", "twenty", "twenty-one", "twenty-two", "twenty-three", "twenty-four", "twenty-five",
    "twenty-six", "twenty-seven", "twenty-eight", "twenty-nine", "half",
};

void drawWords(Pen &p, uint32_t t) {
    const bool past = now.minute <= 30;
    const int count = past ? now.minute : 60 - now.minute;
    char number[13];
    char hour[13];
    strncpy_P(number, kNumberWords[count], sizeof(number));
    strncpy_P(hour, kNumberWords[(now.hour + (past ? 0 : 1)) % 12], sizeof(hour));

    p.text(16, 32, "It is", MEDIUM, GRAY, LEFT);
    if (count == 0) {
        p.text(16, 88, hour, fittingFont(hour, 212), TEAL, LEFT);
        p.text(16, 136, "o'clock", EXTRA, WHITE, LEFT);
    } else {
        p.text(16, 78, number, fittingFont(number, 212), TEAL, LEFT);
        p.text(16, 124, past ? "past" : "to", EXTRA, WHITE, LEFT);
        p.text(16, 170, hour, fittingFont(hour, 212), ORANGE, LEFT);
    }
    const char *part = now.hour < 5 ? "at night" : now.hour < 12 ? "in the morning"
                     : now.hour < 17 ? "in the afternoon" : now.hour < 21 ? "in the evening" : "at night";
    p.text(16, 216, part, SMALL, GRAY, LEFT);
}

// Our own letter grid. Every word that telling the time needs is hidden in it.
const char kGrid[10][12] PROGMEM = {
    "ITXISXHALFB", "QUARTERTENS", "TWENTYFIVEK", "BUDDYPASTTO", "TWELVEXFIVE",
    "ELEVENTHREE", "SEVENXEIGHT", "NINEXTWOSIX", "FOURTENXONE", "OCLOCKXAMPM",
};
struct GridWord {
    uint8_t row, column, length;
};
const GridWord kGridHours[12] = {{4, 0, 6}, {8, 8, 3}, {7, 5, 3}, {5, 6, 5}, {8, 0, 4}, {4, 7, 4},
                                 {7, 8, 3}, {6, 0, 5}, {6, 6, 5}, {7, 0, 4}, {8, 4, 3}, {5, 0, 6}};

void lightWord(uint16_t *lit, uint8_t row, uint8_t column, uint8_t length) {
    lit[row] |= ((1 << length) - 1) << column;
}

void drawGrid(Pen &p, uint32_t t) {
    uint16_t lit[10] = {0};
    const int step = now.minute / 5;  // five-minute steps
    const bool past = step <= 6;
    lightWord(lit, 0, 0, 2);
    lightWord(lit, 0, 3, 2);
    switch (past ? step : 12 - step) {
        case 1: lightWord(lit, 2, 6, 4); break;
        case 2: lightWord(lit, 1, 7, 3); break;
        case 3: lightWord(lit, 1, 0, 7); break;
        case 4: lightWord(lit, 2, 0, 6); break;
        case 5: lightWord(lit, 2, 0, 10); break;
        case 6: lightWord(lit, 0, 6, 4); break;
        default: lightWord(lit, 9, 0, 6); break;
    }
    if (step > 0) {
        past ? lightWord(lit, 3, 5, 4) : lightWord(lit, 3, 9, 2);
    }
    const GridWord &hour = kGridHours[(now.hour + (past ? 0 : 1)) % 12];
    lightWord(lit, hour.row, hour.column, hour.length);
    lightWord(lit, 9, now.hour < 12 ? 7 : 9, 2);

    for (int row = 0; row < 10; ++row) {
        for (int column = 0; column < 11; ++column) {
            const char letter[2] = {static_cast<char>(pgm_read_byte(&kGrid[row][column])), '\0'};
            const bool on = lit[row] & (1 << column);
            const bool wink = row == 3 && column < 5 && now.second % 20 == 0;  // BUDDY says hello
            p.text(15 + column * 21, 14 + row * 23 + 2, letter, SMALL, on ? YELLOW : wink ? TEAL : NAVY);
        }
    }
}

void drawSky(Pen &p, uint32_t t) {
    const int rise = now.sunrise >= 0 ? now.sunrise : 6 * 60;
    const int set = now.sunset >= 0 ? now.sunset : 18 * 60;
    const bool day = isDay();
    // The sun crosses by day and the moon by night, both from left to right.
    int passed = day ? minutesNow() - rise : (minutesNow() - set + 1440) % 1440;
    int length = day ? set - rise : 1440 - (set - rise);
    const int angle = 180 + passed * 180 / max(1, length);
    const int x = 120 + 96 * cos256(angle) / 256;
    const int y = 122 + 92 * sin256(angle) / 256;
    p.box(0, 0, 240, 240, NAVY);
    p.box(0, 44, 240, 196, BLUE);
    p.box(0, 92, 240, 148, SKY);
    if (day) {
        rays(p, x, y, 20, 28, 8, t / 200 % 45, 45, YELLOW);
        p.dot(x, y, 16, YELLOW);
        const int drift = t / 160 % 300;
        cloud(p, drift - 50, 52, WHITE);
        cloud(p, (drift + 170) % 300 - 50, 88, WHITE);
    } else {
        stars(p, t, 30, 130);
        p.dot(x, y, 16, YELLOW);
        p.dot(x + 7, y - 5, 14, y < 44 ? NAVY : y < 92 ? BLUE : SKY);
    }
    p.oval(50, 214, 110, 82, GREEN);
    p.oval(205, 222, 118, 80, TEAL);
    p.box(0, 214, 240, 26, TEAL);
    p.text(120, 172, timeText, TIME, WHITE);
    p.text(120, 222, weatherText[0] ? weatherText : dateText, SMALL, WHITE);
}

void drawGiant(Pen &p, uint32_t t) {
    segments(p, 34, 20, 58, 82, hourTens(), 22, TEAL, -1, true);
    segments(p, 146, 20, 58, 82, hourOnes(), 22, TEAL, -1, true);
    segments(p, 34, 138, 58, 82, minuteText[0], 22, ORANGE, -1, true);
    segments(p, 146, 138, 58, 82, minuteText[1], 22, ORANGE, -1, true);
}

void drawRings(Pen &p, uint32_t t) {
    static const Color kTrack[] = {ROSE, BROWN, NAVY};
    static const Color kFill[] = {RED, GREEN, BLUE};
    const int turn[] = {now.second * 6, now.minute * 6 + now.second / 10,
                        (now.hour % 12) * 30 + now.minute / 2};
    for (int i = 0; i < 3; ++i) {
        const int outer = 117 - i * 22;
        p.dot(120, 120, outer, kTrack[i]);
        p.dot(120, 120, outer - 17, BLACK);
        p.arc(120, 120, outer - 8, -90, -90 + turn[i], 16, kFill[i]);
    }
    p.text(120, 112, timeText, LARGE, WHITE);
    p.text(120, 140, shortDate, SMALL, GRAY);
}

void drawPlanets(Pen &p, uint32_t t) {
    stars(p, t, 40, 238);
    for (int r = 48; r <= 108; r += 30) {
        p.arc(120, 120, r, 0, 357, 2, NAVY);
    }
    rays(p, 120, 120, 26, 31, 12, t / 120 % 30, 30, ORANGE, 3);
    p.dot(120, 120, 21, YELLOW);
    const int hourAngle = (now.hour % 12) * 30 + now.minute / 2 - 90;
    const int minuteAngle = now.minute * 6 + now.second / 10 - 90;
    const int secondAngle = now.second * 6 - 90;
    p.dot(120 + 48 * cos256(hourAngle) / 256, 120 + 48 * sin256(hourAngle) / 256, 11, ORANGE);
    const int ex = 120 + 78 * cos256(minuteAngle) / 256;
    const int ey = 120 + 78 * sin256(minuteAngle) / 256;
    p.dot(ex, ey, 14, BLUE);
    p.oval(ex - 4, ey - 3, 6, 4, GREEN);
    p.oval(ex + 5, ey + 5, 4, 5, GREEN);
    p.dot(120 + 108 * cos256(secondAngle) / 256, 120 + 108 * sin256(secondAngle) / 256, 6, WHITE);
    p.text(8, 226, timeText, SMALL, WHITE, LEFT);
}

void drawRetro(Pen &p, uint32_t t) {
    // SKY, NAVY and INK are tinted for this face: display, unlit strokes and lit strokes.
    p.box(0, 0, 240, 240, GRAY);
    p.round(8, 28, 224, 184, 14, INK);
    p.round(12, 32, 216, 176, 11, SKY);
    p.text(120, 14, "BUDDY  QUARTZ", SMALL, WHITE);
    p.text(120, 227, "WATER REMINDER", SMALL, WHITE);
    char day[4];
    snprintf(day, sizeof(day), "%c%c", kDays[now.weekday % 7][0], toupper(kDays[now.weekday % 7][1]));
    p.text(26, 52, day, MEDIUM, INK, LEFT);
    p.text(214, 52, shortDate, MEDIUM, INK, RIGHT);
    segments(p, 28, 84, 28, 74, hourTens(), 9, INK, NAVY);
    segments(p, 74, 84, 28, 74, hourOnes(), 9, INK, NAVY);
    segments(p, 136, 84, 28, 74, minuteText[0], 9, INK, NAVY);
    segments(p, 182, 84, 28, 74, minuteText[1], 9, INK, NAVY);
    const Color colon = now.second % 2 ? NAVY : INK;
    p.dot(119, 106, 5, colon);
    p.dot(119, 138, 5, colon);
    if (!now.use24Hour) {
        p.text(26, 188, now.hour < 12 ? "AM" : "PM", SMALL, INK, LEFT);
    }
    segments(p, 168, 174, 13, 26, '0' + now.second / 10, 5, INK, NAVY);
    segments(p, 193, 174, 13, 26, '0' + now.second % 10, 5, INK, NAVY);
}

void drawNeon(Pen &p, uint32_t t) {
    // ROSE and NAVY are tinted as the dim glow behind pink and teal.
    const bool flicker = t % 7000 > 6700 && t / 66 % 2;  // like a real tube
    static const uint8_t kX[] = {24, 76, 134, 186};
    const char digits[] = {hourTens(), hourOnes(), minuteText[0], minuteText[1]};
    p.round(6, 28, 228, 174, 18, PURPLE);
    p.round(9, 31, 222, 168, 15, BLACK);
    for (int i = 0; i < 4; ++i) {
        const bool pink = i < 2;
        segments(p, kX[i], 70, 30, 90, digits[i], 15, pink ? ROSE : NAVY);
        if (!(flicker && i == 1)) {
            segments(p, kX[i], 70, 30, 90, digits[i], 6, pink ? PINK : TEAL);
        }
    }
    if (now.second % 2 == 0) {
        p.dot(120, 97, 5, WHITE);
        p.dot(120, 135, 5, WHITE);
    }
    p.text(120, 222, dateText, SMALL, PURPLE);
}

void drawHindi(Pen &p, uint32_t t) {
    const int digits[] = {hourTens() == ' ' ? -1 : hourTens() - '0', hourOnes() - '0',
                          minuteText[0] - '0', minuteText[1] - '0'};
    constexpr int kColon = 24;
    int width = kColon;
    for (int digit : digits) {
        width += digit >= 0 ? kHindiDigits[digit].width + 8 : 0;
    }
    int x = 120 - width / 2 + 4;
    const int y = 60;
    for (int i = 0; i < 4; ++i) {
        if (i == 2) {
            if (now.second % 2 == 0) {
                p.dot(x + 8, y + 18, 5, WHITE);
                p.dot(x + 8, y + 42, 5, WHITE);
            }
            x += kColon;
        }
        if (digits[i] >= 0) {
            const HindiPicture &picture = kHindiDigits[digits[i]];
            p.picture(x, y, picture.bits, picture.width, kHindiDigitHeight, ORANGE);
            x += picture.width + 8;
        }
    }
    const HindiPicture &day = kHindiDays[now.weekday % 7];
    p.picture(120 - day.width / 2, 138, day.bits, day.width, kHindiDayHeight, WHITE);
    p.box(42, 202, 52, 6, ORANGE);
    p.box(94, 202, 52, 6, WHITE);
    p.box(146, 202, 52, 6, GREEN);
}

void drawScoreboard(Pen &p, uint32_t t) {
    // NAVY is tinted as the green of the board.
    p.round(4, 12, 232, 216, 10, WHITE);
    p.round(7, 15, 226, 210, 8, NAVY);
    p.text(120, 34, "HUMAN  vs  WORK", SMALL, YELLOW);
    const char digits[] = {hourTens(), hourOnes(), minuteText[0], minuteText[1]};
    static const uint8_t kX[] = {20, 68, 126, 174};
    for (int i = 0; i < 4; ++i) {
        const char one[2] = {digits[i], '\0'};
        p.box(kX[i], 54, 46, 78, BLACK);
        if (digits[i] != ' ') {
            p.text(kX[i] + 23, 93, one, TIME, YELLOW);
        }
    }
    if (now.second % 2 == 0) {
        p.dot(120, 80, 3, WHITE);
        p.dot(120, 106, 3, WHITE);
    }
    p.text(20, 154, "Today", SMALL, WHITE, LEFT);
    p.text(220, 154, shortDate, SMALL, WHITE, RIGHT);
    p.text(20, 180, "Weather", SMALL, WHITE, LEFT);
    char value[8] = "--";
    if (now.hasWeather) {
        snprintf(value, sizeof(value), "%d", now.temperature);
        degreeRing(p, 217, 174, 3, WHITE, NAVY);
    }
    p.text(211, 180, value, SMALL, WHITE, RIGHT);
    p.text(20, 206, now.nextBreak < 0 ? "Breaks" : now.nextBreakIsWalk ? "Next walk" : "Next water", SMALL, WHITE, LEFT);
    p.text(220, 206, breakText, SMALL, YELLOW, RIGHT);
}

void progressRow(Pen &p, int y, const char *name, int percent, Color c) {
    percent = constrain(percent, 0, 100);
    char value[6];
    snprintf(value, sizeof(value), "%d%%", percent);
    p.text(14, y, name, SMALL, WHITE, LEFT);
    p.text(226, y, value, SMALL, c, RIGHT);
    p.round(14, y + 12, 212, 10, 5, NAVY);
    if (percent >= 5) {
        p.round(14, y + 12, 212 * percent / 100, 10, 5, c);
    }
}

void drawDayBar(Pen &p, uint32_t t) {
    p.text(120, 50, timeText, TIME, WHITE);
    p.text(120, 100, dateText, SMALL, GRAY);
    const int work = now.workEnd > now.workStart
                         ? (minutesNow() - now.workStart) * 100 / (now.workEnd - now.workStart) : 0;
    const int week = (((now.weekday + 6) % 7) * 1440 + minutesNow()) * 10 / 1008;  // from Monday
    progressRow(p, 134, "Work day", work, TEAL);
    progressRow(p, 170, "Week", week, YELLOW);
    progressRow(p, 206, "Year", now.yearDay * 100 / (now.leapYear ? 366 : 365), PINK);
}

void drawLighthouse(Pen &p, uint32_t t) {
    // NAVY is the night sky, BROWN the light beam and BLUE the sea in this face.
    p.box(0, 0, 240, 240, NAVY);
    stars(p, t, 34, 150);
    p.dot(204, 34, 16, YELLOW);
    p.dot(211, 28, 14, NAVY);
    // The lamp turns: the beam swings across, narrows and passes behind.
    const int turn = t / 40 % 360;
    const int reach = 210 * cos256(turn) / 256;
    const int lift = 20 + 34 * sin256(turn) / 256;
    const int spread = 14 + abs(reach) / 6;
    if (abs(reach) > 24) {
        p.triangle(52, 118, 52 + reach, 118 - lift - spread, 52 + reach, 118 - lift + spread, BROWN);
    }
    p.triangle(38, 206, 44, 126, 60, 126, WHITE);
    p.triangle(38, 206, 66, 206, 60, 126, WHITE);
    p.box(41, 176, 23, 12, RED);
    p.box(43, 146, 19, 12, RED);
    p.box(42, 110, 21, 17, YELLOW);
    p.triangle(38, 110, 66, 110, 52, 96, RED);
    p.box(0, 204, 240, 36, BLUE);
    for (int i = 0; i < 6; ++i) {
        p.box((i * 47 + t / 90) % 270 - 24, 229 + i % 2 * 5, 22, 2, SKY);
    }
    p.text(154, 168, timeText, TIME, WHITE);
    p.text(154, 215, dateText, SMALL, WHITE);
}

using FaceFunction = void (*)(Pen &p, uint32_t t);
struct Face {
    FaceFunction draw;
    uint8_t frameMs;  // how long a frame lasts; calm faces need fewer
};
const Face kFaces[WATCH_COUNT] = {
    {drawClassic, 84},    {drawBuddy, 66},    {drawEyes, 66},    {drawFlip, 50},
    {drawWords, 250},     {drawGrid, 250},    {drawSky, 160},    {drawGiant, 250},
    {drawRings, 250},     {drawPlanets, 120}, {drawRetro, 125},  {drawNeon, 66},
    {drawHindi, 125},     {drawScoreboard, 125}, {drawDayBar, 250}, {drawLighthouse, 80},
};

// Some faces swap a few of the sixteen colours for their own.
void tintPalette(uint16_t *palette, uint8_t face) {
    switch (face) {
        case WATCH_FLIP:
            palette[INK] = rgb(44, 48, 60);
            break;
        case WATCH_GRID:
            palette[NAVY] = rgb(50, 56, 76);
            break;
        case WATCH_SKY:
            if (isDay()) {
                palette[NAVY] = rgb(24, 84, 190);
                palette[BLUE] = rgb(48, 124, 224);
                palette[SKY] = rgb(96, 170, 244);
                palette[GREEN] = rgb(48, 150, 70);
                palette[TEAL] = rgb(66, 176, 84);
            } else {
                palette[NAVY] = rgb(6, 10, 40);
                palette[BLUE] = rgb(14, 22, 66);
                palette[SKY] = rgb(28, 38, 96);
                palette[GREEN] = rgb(14, 56, 40);
                palette[TEAL] = rgb(20, 76, 52);
            }
            break;
        case WATCH_RINGS:
            palette[ROSE] = rgb(64, 14, 18);
            palette[BROWN] = rgb(20, 56, 18);
            palette[NAVY] = rgb(14, 34, 84);
            break;
        case WATCH_PLANETS:
            palette[NAVY] = rgb(70, 80, 120);
            break;
        case WATCH_RETRO:
            palette[SKY] = rgb(168, 184, 140);
            palette[NAVY] = rgb(150, 166, 124);
            palette[INK] = rgb(26, 34, 24);
            palette[GRAY] = rgb(56, 60, 70);
            break;
        case WATCH_NEON:
            palette[ROSE] = rgb(92, 26, 58);
            palette[NAVY] = rgb(20, 80, 74);
            break;
        case WATCH_SCOREBOARD:
            palette[NAVY] = rgb(12, 60, 34);
            break;
        case WATCH_LIGHTHOUSE:
            palette[NAVY] = rgb(6, 12, 44);
            palette[BROWN] = rgb(120, 110, 48);
            palette[BLUE] = rgb(18, 58, 124);
            break;
        default:
            break;
    }
}

}  // namespace

void watchOpen(uint8_t face) {
    currentFace = face < WATCH_COUNT ? face : 0;
    uint16_t palette[16];
    memcpy(palette, kPalette, sizeof(palette));
    tintPalette(palette, currentFace);
    openStrip(palette);
    isOpen = true;
    lastFrameMs = 0;
}

void watchClose() {
    if (isOpen) {
        closeStrip();
        isOpen = false;
    }
}

bool watchIsOpen() {
    return isOpen;
}

void watchTick(const WatchInfo &info) {
    const unsigned long ms = millis();
    const Face &face = kFaces[currentFace];
    if (!isOpen || ms - lastFrameMs < face.frameMs) {
        return;
    }
    lastFrameMs = ms;

    if (info.second != now.second) {
        secondStartMs = ms;
    }
    if (info.minute != now.minute) {
        minuteStartMs = ms;
    }
    const bool wasDay = isDay();
    now = info;
    if (currentFace == WATCH_SKY && isDay() != wasDay) {
        watchOpen(currentFace);  // sunrise or sunset: change the colours
    }
    if (!now.timeKnown) {
        drawStrips([](Pen &p, uint32_t t) {
            eyes(p, t, TEAL);
            p.text(120, 172, "Finding the time...", SMALL, WHITE);
        }, ms);
        return;
    }
    prepareTexts();
    drawStrips(face.draw, ms / face.frameMs * face.frameMs);
}
