#include "buddy.h"

#include <TFT_eSPI.h>

#include "config.h"
#include "display.h"

namespace {

// Everything is drawn from these 16 colours. That lets a strip of the screen fit in very
// little memory: four bits for each pixel.
enum Color : uint8_t {
    BLACK, WHITE, TEAL, YELLOW, PINK, ORANGE, RED, BLUE,
    PURPLE, GREEN, SKY, INK, GRAY, NAVY, ROSE, BROWN
};

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

const uint16_t kPalette[16] = {
    rgb(0, 0, 0),       rgb(255, 255, 255), rgb(64, 232, 214), rgb(255, 205, 60),
    rgb(255, 90, 170),  rgb(255, 140, 50),  rgb(255, 70, 60),  rgb(70, 140, 255),
    rgb(170, 110, 255), rgb(130, 235, 80),  rgb(150, 215, 255), rgb(16, 20, 40),
    rgb(120, 130, 150), rgb(16, 48, 112),   rgb(255, 110, 130), rgb(170, 100, 50),
};

constexpr int kBandHeight = 24;
constexpr int kBandCount = DISPLAY_HEIGHT / kBandHeight;
constexpr int kLeft = 70;    // eye centres
constexpr int kRight = 170;
constexpr int kEyeY = 88;
constexpr int kMouthY = 172;

// sin() in 1/256 steps, from whole degrees, without slow floating point.
int sin256(int degrees) {
    static const uint16_t kQuarter[19] = {0, 22, 44, 66, 88, 108, 128, 147, 165, 181,
                                          196, 210, 222, 232, 241, 247, 252, 255, 256};
    degrees %= 360;
    if (degrees < 0) {
        degrees += 360;
    }
    const bool negative = degrees >= 180;
    int angle = degrees % 180;
    if (angle > 90) {
        angle = 180 - angle;
    }
    const int step = angle / 5;
    const int rest = angle % 5;
    int value = kQuarter[step];
    if (rest > 0) {
        value += (kQuarter[step + 1] - value) * rest / 5;
    }
    return negative ? -value : value;
}

int cos256(int degrees) {
    return sin256(degrees + 90);
}

// Swings between -amount and +amount once per period.
int swing(uint32_t t, uint32_t period, int amount) {
    return sin256(static_cast<int>((t % period) * 360UL / period)) * amount / 256;
}

// Draws one horizontal strip of a scene. The same scene code runs for every strip and only
// the shapes that touch the strip count. It first runs without drawing, just to see whether
// anything in the strip has changed; unchanged strips are not sent to the screen again.
class Pen {
public:
    Pen(TFT_eSprite &target, int bandTop) : sprite(target), top(bandTop) {}

    void begin(bool drawNow) {
        drawing = drawNow;
        hash = 2166136261UL;
    }
    uint32_t signature() const { return hash; }

    void box(int x, int y, int w, int h, Color c) {
        if (touch(1, y, y + h, x, y, w, h, c)) {
            sprite.fillRect(x, y - top, w, h, c);
        }
    }
    void round(int x, int y, int w, int h, int r, Color c) {
        if (w <= 0 || h <= 0) {
            return;
        }
        r = min(r, min(w, h) / 2);
        if (touch(2, y, y + h, x, y, w, h * 64 + r, c)) {
            sprite.fillRoundRect(x, y - top, w, h, r, c);
        }
    }
    void dot(int x, int y, int r, Color c) {
        if (touch(3, y - r, y + r + 1, x, y, r, 0, c)) {
            sprite.fillCircle(x, y - top, r, c);
        }
    }
    void oval(int x, int y, int rx, int ry, Color c) {
        if (touch(4, y - ry, y + ry + 1, x, y, rx, ry, c)) {
            sprite.fillEllipse(x, y - top, rx, ry, c);
        }
    }
    void triangle(int x0, int y0, int x1, int y1, int x2, int y2, Color c) {
        if (touch(5, min(y0, min(y1, y2)), max(y0, max(y1, y2)) + 1,
                  x0 * 512 + y0, x1 * 512 + y1, x2, y2, c)) {
            sprite.fillTriangle(x0, y0 - top, x1, y1 - top, x2, y2 - top, c);
        }
    }
    // A thick line with round ends.
    void line(int x0, int y0, int x1, int y1, int w, Color c) {
        const int r = max(1, w / 2);
        if (!touch(6, min(y0, y1) - r, max(y0, y1) + r + 1, x0 * 512 + y0, x1 * 512 + y1, w, 0, c)) {
            return;
        }
        const int length = max(abs(x1 - x0), abs(y1 - y0));
        const int steps = max(1, length / max(1, r / 2));
        for (int i = 0; i <= steps; ++i) {
            stamp(x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps, r, c);
        }
    }
    // Part of a circle, angles in degrees clockwise from the right.
    void arc(int x, int y, int radius, int from, int to, int w, Color c) {
        const int r = max(1, w / 2);
        if (!touch(7, y - radius - r, y + radius + r + 1, x * 512 + y, radius, from * 512 + to, w, c)) {
            return;
        }
        const int step = max(3, 28 * r / max(1, radius));
        for (int angle = from;; angle += step) {
            angle = min(angle, to);
            stamp(x + radius * cos256(angle) / 256, y + radius * sin256(angle) / 256, r, c);
            if (angle >= to) {
                break;
            }
        }
    }
    // font: 0 small, 1 medium, 2 large
    void text(int x, int y, const char *value, uint8_t font, Color c) {
        static const GFXfont *const kFonts[] = {&FreeSansBold9pt7b, &FreeSansBold12pt7b, &FreeSansBold18pt7b};
        const int half = 13 + font * 6;
        int sum = 0;
        for (const char *letter = value; *letter; ++letter) {
            sum = sum * 31 + *letter;
        }
        if (touch(8, y - half, y + half, x, y, sum, font, c)) {
            sprite.setFreeFont(kFonts[font]);
            sprite.setTextDatum(MC_DATUM);
            sprite.setTextColor(c);
            sprite.drawString(value, x, y - top);
        }
    }

private:
    void stamp(int x, int y, int r, Color c) {
        if (y + r >= top && y - r < top + kBandHeight) {
            sprite.fillCircle(x, y - top, r, c);
        }
    }
    void mix(int value) {
        hash = (hash ^ static_cast<uint32_t>(value)) * 16777619UL;
    }
    // True when the shape is in this strip and has to be drawn now.
    bool touch(int kind, int y0, int y1, int a, int b, int c, int d, int color) {
        if (y1 <= top || y0 >= top + kBandHeight) {
            return false;
        }
        if (drawing) {
            return true;
        }
        mix(kind); mix(a); mix(b); mix(c); mix(d); mix(color);
        return false;
    }

    TFT_eSprite &sprite;
    int top;
    bool drawing = false;
    uint32_t hash = 0;
};

// --- parts of a face ---------------------------------------------------------------

bool blinking(uint32_t t) {
    return (t + 1500) % 3400 < 170;
}

// Slow, slightly irregular looking around.
int lookX(uint32_t t) {
    static const int8_t kSteps[] = {0, 0, 7, 7, 0, -7, -7, 0, 4, -4};
    return kSteps[(t / 900) % sizeof(kSteps)];
}

void eye(Pen &p, int x, int y, Color c, int w = 28, int h = 38, bool shine = true) {
    p.round(x - w, y - h, w * 2, h * 2, 20, c);
    if (shine && h > 14) {
        p.dot(x - 9, y - h * 36 / 100, 8, WHITE);
    }
}

void eyes(Pen &p, uint32_t t, Color c, int w = 28, int h = 38, int dx = 0, int dy = 0, bool shine = true) {
    const int open = blinking(t) ? 4 : h;
    eye(p, kLeft + dx, kEyeY + dy, c, w, open, shine);
    eye(p, kRight + dx, kEyeY + dy, c, w, open, shine);
}

void ball(Pen &p, int x, int y, int dx, int dy, int r, Color white = WHITE, int w = 34, int h = 40) {
    p.round(x - w, y - h, w * 2, h * 2, 26, white);
    p.oval(x + dx, y + dy, r, r * 5 / 4, INK);
    p.dot(x + dx - r / 3, y + dy - r / 2, max(2, r / 3), WHITE);
}

void arches(Pen &p, Color c, int y = kEyeY, int r = 26, int w = 13, int gap = 50) {
    p.arc(120 - gap, y + 8, r, 180, 360, w, c);
    p.arc(120 + gap, y + 8, r, 180, 360, w, c);
}

void shutEyes(Pen &p, Color c, int y = kEyeY, int r = 26, int w = 13, int gap = 50) {
    p.arc(120 - gap, y - 14, r, 20, 160, w, c);
    p.arc(120 + gap, y - 14, r, 20, 160, w, c);
}

// Black cuts across the tops of both eyes: this is what makes a face sad or angry.
void lids(Pen &p, int innerY, int outerY) {
    for (int side = -1; side <= 1; side += 2) {
        const int x = 120 + side * 50;
        const int in = x - side * 36;
        const int out = x + side * 36;
        const int top = min(innerY, outerY) - 70;
        p.triangle(in, top, out, top, in, innerY, BLACK);
        p.triangle(out, top, out, outerY, in, innerY, BLACK);
    }
}

void smile(Pen &p, Color c, int r = 24, int w = 9, int y = kMouthY, int x = 120) {
    p.arc(x, y - r / 2, r, 25, 155, w, c);
}
void frown(Pen &p, Color c, int r = 22, int w = 9, int y = kMouthY, int x = 120) {
    p.arc(x, y + r / 2, r, 205, 335, w, c);
}
void flat(Pen &p, Color c, int w = 22, int y = kMouthY, int x = 120) {
    p.round(x - w, y - 4, w * 2, 8, 4, c);
}
void laugh(Pen &p, Color c, int r = 32, int y = kMouthY - 14, int x = 120) {
    p.dot(x, y, r, c);
    p.oval(x, y + r * 6 / 10, r / 2, r / 4, ROSE);
    p.box(x - r - 1, y - r - 1, r * 2 + 3, r + 1, BLACK);
}
void oh(Pen &p, Color c, int rx = 13, int ry = 17, int y = kMouthY, int x = 120) {
    p.oval(x, y, rx, ry, c);
    if (rx > 10) {
        p.oval(x, y, rx - 6, ry - 6, BLACK);
    }
}
void wavy(Pen &p, Color c, int shift = 0, int half = 38, int y = kMouthY) {
    const int parts = half / 6;
    for (int i = 0; i < parts; ++i) {
        const int a = ((i + shift) % 2) ? -5 : 5;
        p.line(120 - half + i * 12, y + a, 120 - half + (i + 1) * 12, y - a, 7, c);
    }
}
void blush(Pen &p, int y = 142) {
    p.oval(26, y, 16, 8, ROSE);
    p.oval(214, y, 16, 8, ROSE);
}

void heart(Pen &p, int x, int y, int r, Color c = RED) {
    const int half = r * 54 / 100;
    p.dot(x - r / 2, y - r * 3 / 10, half, c);
    p.dot(x + r / 2, y - r * 3 / 10, half, c);
    p.triangle(x - r * 95 / 100, y - r / 12, x + r * 95 / 100, y - r / 12, x, y + r, c);
}
void star(Pen &p, int x, int y, int r, Color c, int turn = 0) {
    for (int i = 0; i < 5; ++i) {
        const int a = turn - 90 + i * 72;
        p.triangle(x + r * cos256(a) / 256, y + r * sin256(a) / 256,
                   x + r * 45 / 100 * cos256(a + 90) / 256, y + r * 45 / 100 * sin256(a + 90) / 256,
                   x + r * 45 / 100 * cos256(a - 90) / 256, y + r * 45 / 100 * sin256(a - 90) / 256, c);
    }
    p.dot(x, y, r * 42 / 100, c);
}
void drop(Pen &p, int x, int y, int r, Color c = SKY) {
    p.triangle(x, y - r * 2, x - r + 1, y - r / 3, x + r - 1, y - r / 3, c);
    p.dot(x, y, r, c);
}
void note(Pen &p, int x, int y, Color c) {
    p.dot(x - 2, y, 6, c);
    p.box(x + 2, y - 24, 4, 24, c);
    p.line(x + 4, y - 23, x + 13, y - 17, 4, c);
}
void rays(Pen &p, int x, int y, int from, int to, int count, int first, int gap, Color c, int w = 4) {
    for (int i = 0; i < count; ++i) {
        const int a = first + i * gap;
        p.line(x + from * cos256(a) / 256, y + from * sin256(a) / 256,
               x + to * cos256(a) / 256, y + to * sin256(a) / 256, w, c);
    }
}
void cloud(Pen &p, int x, int y, Color c = GRAY) {
    p.dot(x, y, 13, c);
    p.dot(x + 17, y - 7, 17, c);
    p.dot(x + 37, y, 13, c);
    p.box(x, y, 38, 14, c);
}
void flake(Pen &p, int x, int y) {
    for (int a = 0; a < 180; a += 60) {
        const int dx = 10 * cos256(a) / 256;
        const int dy = 10 * sin256(a) / 256;
        p.line(x - dx, y - dy, x + dx, y + dy, 3, WHITE);
    }
}
void snore(Pen &p, uint32_t t) {
    const int step = t / 500 % 4;
    if (step > 0) p.text(184, 58, "z", 0, WHITE);
    if (step > 1) p.text(200, 42, "z", 1, WHITE);
    if (step > 2) p.text(220, 20, "Z", 2, WHITE);
}
void confetti(Pen &p, uint32_t t) {
    static const Color kColors[] = {PINK, YELLOW, TEAL, PURPLE, ORANGE, GREEN};
    for (int i = 0; i < 18; ++i) {
        const int x = i % 2 ? 4 + (i * 13) % 30 : 206 + (i * 11) % 30;
        const int y = (i * 53 + t / 66 * (2 + i % 3)) % 250 - 8;
        p.box(x, y, 6, 6, kColors[i % 6]);
    }
}

// --- words --------------------------------------------------------------------------

constexpr int kLineCount = 3;
constexpr int kLineLength = 30;
char bubbleLines[kLineCount][kLineLength + 1];
char punchLines[kLineCount][kLineLength + 1];
uint8_t bubbleRows = 0;
uint8_t punchRows = 0;
char titleLine[kLineLength + 1];
int eventDaysLeft = -1;
int talkMood = 0;

// Breaks a sentence into rows that fit the speech bubble.
uint8_t wrapInto(char rows[][kLineLength + 1], const String &text) {
    tft.setFreeFont(&FreeSansBold9pt7b);
    uint8_t count = 0;
    String row;
    int start = 0;
    while (start < static_cast<int>(text.length()) && count < kLineCount) {
        int end = text.indexOf(' ', start);
        if (end < 0) {
            end = text.length();
        }
        String word = text.substring(start, end);
        String longer = row.length() > 0 ? row + " " + word : word;
        if (row.length() > 0 && (tft.textWidth(longer) > 206 || longer.length() > kLineLength)) {
            strlcpy(rows[count++], row.c_str(), kLineLength + 1);
            row = word;
        } else {
            row = longer;
        }
        start = end + 1;
    }
    if (row.length() > 0 && count < kLineCount) {
        strlcpy(rows[count++], row.c_str(), kLineLength + 1);
    }
    tft.setTextFont(1);
    return count;
}

void bubble(Pen &p, char rows[][kLineLength + 1], int count, bool thought) {
    const int height = 22 + count * 20;
    p.round(6, 4, 228, height, 16, WHITE);
    if (thought) {
        p.dot(150, height + 11, 6, WHITE);
        p.dot(141, height + 22, 4, WHITE);
    } else {
        p.triangle(108, height + 2, 132, height + 2, 120, height + 17, WHITE);
    }
    for (int i = 0; i < count; ++i) {
        p.text(120, 4 + height / 2 - (count - 1) * 10 + i * 20, rows[i], 0, INK);
    }
}

// The smaller face under a speech bubble.
void talkingFace(Pen &p, uint32_t t, int mood) {
    switch (mood) {
        case 0: arches(p, YELLOW, 122, 22, 11, 44); if (t / 300 % 2) { laugh(p, YELLOW, 26, 170); } else { smile(p, YELLOW, 24, 9, 184); } break;
        case 1: ball(p, 76, 128, 4, -12, 12, WHITE, 26, 30); ball(p, 164, 128, 4, -12, 12, WHITE, 26, 30); flat(p, PURPLE, 14, 186); break;
        case 2: eye(p, 76, 128, TEAL, 23, blinking(t) ? 4 : 30); eye(p, 164, 128, TEAL, 23, blinking(t) ? 4 : 30); smile(p, TEAL, 20, 8, 184); break;
        case 3: shutEyes(p, GREEN, 130, 22, 11, 44); smile(p, GREEN, 20, 8, 184); break;
        default: eye(p, 76, 128, PINK, 23, blinking(t) ? 4 : 30); eye(p, 164, 128, PINK, 23, blinking(t) ? 4 : 30); p.oval(120, 184, 8, 5 + (t / 200 % 2) * 5, PINK); break;
    }
}

// --- the scenes ----------------------------------------------------------------------

enum SceneId : uint8_t {
    SCENE_HELLO, SCENE_JOY, SCENE_LAUGHING, SCENE_IN_LOVE, SCENE_KISS, SCENE_WINK, SCENE_SHY,
    SCENE_PROUD, SCENE_STARS, SCENE_COOL, SCENE_CALM, SCENE_CURIOUS, SCENE_THINKING, SCENE_IDEA,
    SCENE_SHOCKED, SCENE_SCARED, SCENE_SAD, SCENE_CRYING, SCENE_TEAR, SCENE_ANGRY,
    SCENE_FURIOUS, SCENE_ANNOYED, SCENE_SUSPICIOUS, SCENE_BORED, SCENE_SLEEPY, SCENE_ASLEEP,
    SCENE_WOKE_UP, SCENE_THIRSTY, SCENE_DRINKING, SCENE_EATING, SCENE_YUMMY, SCENE_CHAI,
    SCENE_HOT, SCENE_COLD, SCENE_RAINY, SCENE_DANCING, SCENE_SINGING, SCENE_HEADPHONES,
    SCENE_FOCUSED, SCENE_CODING, SCENE_BUG, SCENE_DIZZY, SCENE_LOADING, SCENE_RICH,
    SCENE_NAUGHTY, SCENE_TONGUE, SCENE_CAT, SCENE_PARTY, SCENE_JOKE, SCENE_FACT, SCENE_QUESTION,
    SCENE_THOUGHT, SCENE_DREAMING, SCENE_MEETING, SCENE_PRETEND, SCENE_IT_WORKS, SCENE_FRIDAY,
    SCENE_MONDAY, SCENE_MORNING, SCENE_LUNCH, SCENE_FESTIVAL, SCENE_EVENT, SCENE_WEEKEND,
    SCENE_GOODBYE, SCENE_COUNT
};

// t is the time in milliseconds since the scene began.
void drawScene(Pen &p, uint8_t scene, uint32_t t) {
    switch (scene) {
        case SCENE_HELLO: {
            eyes(p, t, TEAL, 28, 38, lookX(t));
            smile(p, TEAL);
            blush(p);
            break;
        }
        case SCENE_JOY: {
            const int hop = abs(swing(t, 900, 5));
            arches(p, YELLOW, kEyeY - hop);
            laugh(p, YELLOW, 32, 158 - hop);
            blush(p, 142 - hop);
            break;
        }
        case SCENE_LAUGHING: {
            const int shake = (t / 66) % 2 ? 3 : 0;
            p.line(46, 64 + shake, 90, 86 + shake, 12, YELLOW);
            p.line(90, 86 + shake, 46, 108 + shake, 12, YELLOW);
            p.line(194, 64 + shake, 150, 86 + shake, 12, YELLOW);
            p.line(150, 86 + shake, 194, 108 + shake, 12, YELLOW);
            laugh(p, YELLOW, 38, 150 + shake);
            drop(p, 20, 138 + (t / 40) % 34, 9);
            drop(p, 220, 138 + (t / 40 + 17) % 34, 9);
            break;
        }
        case SCENE_IN_LOVE: {
            const int beat = (t % 900 < 160 || (t % 900 > 260 && t % 900 < 400)) ? 46 : 40;
            heart(p, kLeft, 86, beat);
            heart(p, kRight, 86, beat);
            smile(p, PINK);
            blush(p);
            const int rise = t / 66 * 3;
            heart(p, 40 + swing(t, 1400, 6), 236 - rise % 90, 9, ROSE);
            heart(p, 200 + swing(t, 1700, 6), 236 - (rise + 45) % 90, 9, ROSE);
            break;
        }
        case SCENE_KISS: {
            p.arc(kLeft, 96, 26, 180, 360, 13, PINK);
            eye(p, kRight, kEyeY, PINK);
            p.arc(112, 164, 8, 270, 450, 7, PINK);
            p.arc(112, 180, 8, 270, 450, 7, PINK);
            for (int i = 0; i < 3; ++i) {
                const int go = (t / 22 + i * 45) % 135;
                heart(p, 134 + go * 7 / 10, 172 - go / 2, 7 + go / 14);
            }
            break;
        }
        case SCENE_WINK: {
            eye(p, kLeft, kEyeY, TEAL);
            if (t % 2600 < 1700) {
                p.arc(kRight, 96, 26, 180, 360, 13, TEAL);
                star(p, 216, 44, 14, YELLOW, t / 12 % 360);
            } else {
                eye(p, kRight, kEyeY, TEAL);
            }
            smile(p, TEAL);
            break;
        }
        case SCENE_SHY: {
            eyes(p, t, PINK, 24, 30, -8 + swing(t, 2600, 4), 10);
            p.oval(40, 148, 26, 12, RED);
            p.oval(200, 148, 26, 12, RED);
            wavy(p, PINK, 0, 24, 176);
            break;
        }
        case SCENE_PROUD: {
            shutEyes(p, YELLOW);
            smile(p, YELLOW, 28);
            p.triangle(84, 44, 84, 10, 108, 44, YELLOW);
            p.triangle(120, 6, 98, 44, 142, 44, YELLOW);
            p.triangle(156, 10, 156, 44, 132, 44, YELLOW);
            p.box(84, 36, 73, 10, YELLOW);
            p.dot(120, 34, 5, RED);
            if (t % 1500 < 400) {
                star(p, 160, 14, 9, WHITE);
            }
            break;
        }
        case SCENE_STARS: {
            const int turn = swing(t, 1800, 16);
            star(p, kLeft, 88, 44, YELLOW, turn);
            star(p, kRight, 88, 44, YELLOW, -turn);
            laugh(p, YELLOW, 30);
            break;
        }
        case SCENE_COOL: {
            const int y = 60 + max(0, 30 - static_cast<int>(t / 25)) * -2;
            if (t < 700) {
                eyes(p, t, BLUE);
            }
            p.round(18, y, 94, 56, 16, BLUE);
            p.round(128, y, 94, 56, 16, BLUE);
            p.box(108, y + 6, 24, 10, BLUE);
            const int glint = (t / 12) % 260;
            if (glint < 60) {
                p.line(44 + glint, y + 8, 32 + glint, y + 48, 8, SKY);
                p.line(154 + glint, y + 8, 142 + glint, y + 48, 8, SKY);
            }
            p.arc(132, 158, 28, 20, 105, 9, BLUE);
            break;
        }
        case SCENE_CALM: {
            const int breath = swing(t, 4200, 4);
            shutEyes(p, GREEN, kEyeY + breath);
            smile(p, GREEN, 20, 8, kMouthY + breath);
            break;
        }
        case SCENE_CURIOUS: {
            const bool swap = (t / 1800) % 2;
            const int l = blinking(t) ? 4 : (swap ? 44 : 28);
            const int r = blinking(t) ? 4 : (swap ? 28 : 44);
            eye(p, kLeft, kEyeY, PURPLE, swap ? 34 : 22, l);
            eye(p, kRight, kEyeY, PURPLE, swap ? 22 : 34, r);
            p.oval(120, kMouthY, 10, 11, PURPLE);
            p.text(120, 26 + swing(t, 1200, 4), "?", 2, YELLOW);
            break;
        }
        case SCENE_THINKING: {
            const int dx = swing(t, 3600, 14);
            for (int side = -1; side <= 1; side += 2) {
                ball(p, 120 + side * 50, kEyeY, dx, -18, 14, TEAL);
            }
            flat(p, TEAL, 16, kMouthY, 134);
            for (int i = 0; i < static_cast<int>(t / 400 % 4); ++i) {
                p.dot(150 + i * 24, 22, 5 + i * 2, GRAY);
            }
            break;
        }
        case SCENE_IDEA: {
            if (t < 1400) {
                eyes(p, t, YELLOW, 28, 38, 0, -6);
                flat(p, YELLOW, 14);
                break;
            }
            eyes(p, t, YELLOW, 28, 38, 0, 6);
            laugh(p, YELLOW, 24, 164);
            p.dot(120, 28, 17, YELLOW);
            p.box(113, 43, 14, 10, GRAY);
            if (t / 300 % 2) {
                rays(p, 120, 28, 23, 33, 4, -160, 47, YELLOW);
            }
            break;
        }
        case SCENE_SHOCKED: {
            const int s = t < 1200 ? (t / 66) % 2 * 3 : 0;
            ball(p, kLeft + s, kEyeY, 0, 0, 8, WHITE, 36, 44);
            ball(p, kRight + s, kEyeY, 0, 0, 8, WHITE, 36, 44);
            oh(p, ORANGE, 20, 28, 180);
            if (t / 250 % 2) {
                rays(p, 120, 90, 60, 78, 3, -125, 35, ORANGE, 6);
            }
            break;
        }
        case SCENE_SCARED: {
            const int s = (t / 66) % 2 * 2;
            ball(p, kLeft + s, kEyeY, 0, 0, 7, SKY, 30, 40);
            ball(p, kRight + s, kEyeY, 0, 0, 7, SKY, 30, 40);
            wavy(p, SKY, t / 130, 48);
            drop(p, 216, 40 + (t / 30) % 60, 8, BLUE);
            drop(p, 22, 50 + (t / 30 + 30) % 60, 7, BLUE);
            break;
        }
        case SCENE_SAD: {
            eyes(p, 0, BLUE, 28, 38, 0, swing(t, 3000, 2));
            lids(p, 48, 80);
            frown(p, BLUE);
            break;
        }
        case SCENE_CRYING: {
            eyes(p, 0, BLUE, 28, 38, 0, 0, false);
            lids(p, 46, 86);
            for (int side = -1; side <= 1; side += 2) {
                const int x = 120 + side * 50;
                p.box(x - 13, 122, 26, 118, SKY);
                for (int i = 0; i < 3; ++i) {
                    p.box(x - 6 + i * 5, 122 + (t / 10 + i * 40) % 110, 3, 14, WHITE);
                }
            }
            oh(p, BLUE, 16, 11 + abs(swing(t, 700, 4)), 176);
            break;
        }
        case SCENE_TEAR: {
            ball(p, kLeft, kEyeY, 0, 10, 18, SKY);
            ball(p, kRight, kEyeY, 0, 10, 18, SKY);
            frown(p, BLUE, 13, 7, 168);
            const int fall = (t / 18) % 150;
            if (fall < 110) {
                drop(p, 200, 130 + fall, 9);
            }
            break;
        }
        case SCENE_ANGRY: {
            const int s = (t / 100) % 2 * 2;
            eyes(p, 0, RED, 28, 38, s, 0, false);
            lids(p, 96, 58);
            frown(p, RED, 26, 10);
            break;
        }
        case SCENE_FURIOUS: {
            const int s = (t / 66) % 2 * 3;
            eyes(p, 0, ORANGE, 30, 28, s, 10, false);
            lids(p, 102, 66);
            p.round(74, 150, 92, 40, 8, WHITE);
            for (int x = 92; x < 160; x += 18) {
                p.box(x, 150, 4, 40, BLACK);
            }
            p.box(74, 168, 92, 4, BLACK);
            for (int i = 0; i < 5; ++i) {
                const int x = 26 + i * 47;
                const int h = 4 + abs(swing(t + i * 170, 500, 16));
                p.triangle(x - 22, 44, x + 22, 44, x + 3, h, RED);
                p.triangle(x - 11, 44, x + 11, 44, x, h + 20, YELLOW);
            }
            break;
        }
        case SCENE_ANNOYED: {
            for (int side = -1; side <= 1; side += 2) {
                const int x = 120 + side * 50;
                p.round(x - 30, 56, 60, 70, 20, ORANGE);
                p.box(x - 32, 50, 64, 32, BLACK);
                p.round(x - 34, 76, 68, 10, 4, ORANGE);
            }
            flat(p, ORANGE, 26, kMouthY, 120 + (t % 3000 < 500 ? 8 : 0));
            break;
        }
        case SCENE_SUSPICIOUS: {
            const int dx = swing(t, 2600, 18);
            for (int side = -1; side <= 1; side += 2) {
                const int x = 120 + side * 50;
                p.round(x - 34, 76, 68, 26, 12, GREEN);
                p.dot(x + dx, 89, 9, INK);
            }
            p.line(100, 176, 142, 166, 8, GREEN);
            break;
        }
        case SCENE_BORED: {
            const int dx = swing(t, 5200, 14);
            for (int side = -1; side <= 1; side += 2) {
                const int x = 120 + side * 50;
                ball(p, x, kEyeY, dx, 14, 14, GRAY);
                p.box(x - 35, 46, 70, 38, BLACK);
                p.box(x - 34, 82, 68, 6, NAVY);
            }
            flat(p, GRAY, 18);
            for (int i = 0; i < static_cast<int>(t / 600 % 4); ++i) {
                p.dot(96 + i * 24, 34, 4, GRAY);
            }
            break;
        }
        case SCENE_SLEEPY: {
            const int open = 16 + swing(t, 3200, 12);
            for (int side = -1; side <= 1; side += 2) {
                const int x = 120 + side * 50;
                p.dot(x, 88, 30, TEAL);
                p.box(x - 32, 56, 64, 48 - open, BLACK);
            }
            if (t % 5000 > 3000) {
                oh(p, TEAL, 20, 24, 178);
            } else {
                flat(p, TEAL, 14, 176);
            }
            break;
        }
        case SCENE_ASLEEP: {
            const int breath = swing(t, 3600, 3);
            shutEyes(p, BLUE, kEyeY + breath);
            p.dot(120, kMouthY, 8, BLUE);
            const int b = 5 + (t % 3600) / 240;
            p.dot(124 + b, 168 - b / 2, b, SKY);
            p.dot(124 + b - b / 3, 168 - b, 2, WHITE);
            snore(p, t);
            break;
        }
        case SCENE_WOKE_UP: {
            eye(p, kLeft, kEyeY, PURPLE, 28, t % 2400 < 1500 ? 28 : 6);
            p.round(kRight - 30, 84, 60, 12, 6, PURPLE);
            wavy(p, PURPLE, 0, 24, 176);
            p.line(100, 40, 82 + swing(t, 1500, 4), 12, 7, PURPLE);
            p.line(120, 38, 124, 10, 7, PURPLE);
            p.line(142, 40, 166 + swing(t, 1300, 4), 14, 7, PURPLE);
            break;
        }
        case SCENE_THIRSTY: {
            eyes(p, 0, ORANGE, 28, 38, 0, 0, false);
            lids(p, 48, 84);
            p.dot(kLeft - 9, 92, 7, WHITE);
            p.dot(kRight - 9, 92, 7, WHITE);
            p.round(90, 160, 60, 12, 6, ORANGE);
            p.round(116, 166, 30, 30 + abs(swing(t, 700, 6)), 14, ROSE);
            drop(p, 222, 44 + (t / 30) % 80, 9, BLUE);
            break;
        }
        case SCENE_DRINKING: {
            arches(p, BLUE, 62);
            const int left = max(8, 68 - static_cast<int>(t % 9000) / 130);
            p.triangle(68, 134, 172, 134, 82, 234, SKY);
            p.triangle(172, 134, 82, 234, 158, 234, SKY);
            p.box(76, 138, 88, 92 - left, INK);
            p.box(84, 230 - left, 72, left, BLUE);
            p.line(120, 224, 120, 126, 8, RED);
            p.line(120, 126, 150, 110, 8, RED);
            break;
        }
        case SCENE_EATING: {
            const bool bite = t / 260 % 2;
            arches(p, YELLOW, 74);
            p.oval(54, 166, bite ? 30 : 24, 22, YELLOW);
            p.oval(186, 166, bite ? 24 : 30, 22, YELLOW);
            p.round(80, 152, 80, bite ? 26 : 32, 12, ORANGE);
            p.line(92, 166, 148, 166, 5, BLACK);
            p.text(120, 220, "Om nom nom", 0, WHITE);
            break;
        }
        case SCENE_YUMMY: {
            arches(p, ORANGE);
            smile(p, ORANGE, 32);
            const int x = 120 + swing(t, 1800, 22);
            p.round(x - 13, 176, 26, 26, 12, ROSE);
            blush(p);
            break;
        }
        case SCENE_CHAI: {
            shutEyes(p, ORANGE, 74);
            smile(p, ORANGE, 15, 7, 136);
            p.arc(154, 196, 15, 270, 450, 7, WHITE);
            p.round(84, 170, 70, 56, 10, WHITE);
            p.box(84, 178, 70, 7, BROWN);
            for (int i = 0; i < 3; ++i) {
                const int up = (t / 40 + i * 9) % 26;
                p.dot(102 + i * 18 + swing(t + i * 300, 900, 3), 164 - up, 3, GRAY);
            }
            break;
        }
        case SCENE_HOT: {
            eyes(p, 0, ORANGE, 28, 38, 0, 0, false);
            p.box(20, 40, 200, 36, BLACK);
            p.round(86, 152, 68, 16, 8, ORANGE);
            p.round(104, 160, 36, 40 + swing(t, 500, 6), 16, ROSE);
            for (int i = 0; i < 3; ++i) {
                drop(p, i == 1 ? 218 : 22 + i * 6, 60 + i * 24 + (t / 30 + i * 20) % 50, 8);
            }
            p.dot(120, 24, 13, YELLOW);
            rays(p, 120, 24, 18, 25, 8, t / 40 % 45, 45, YELLOW);
            break;
        }
        case SCENE_COLD: {
            const int s = (t / 66) % 2 * 2;
            eyes(p, t, SKY, 24, 32, s);
            p.round(78 + s, 156, 84, 28, 6, WHITE);
            for (int x = 92; x < 160; x += 14) {
                p.box(x + s, 156, 3, 28, BLUE);
            }
            p.box(78 + s, 169, 84, 3, BLUE);
            for (int i = 0; i < 5; ++i) {
                static const uint8_t kX[] = {22, 218, 120, 30, 210};
                flake(p, kX[i] + swing(t + i * 400, 2600, 5), (i * 50 + t / 45) % 260 - 10);
            }
            break;
        }
        case SCENE_RAINY: {
            for (int i = 0; i < 22; ++i) {
                const int x = (i * 47) % 236 + 2;
                const int y = 44 + (i * 71 + t / 5) % 196;
                p.line(x, y, x - 3, y + 9, 2, NAVY);
            }
            cloud(p, 14, 26);
            cloud(p, 92, 22);
            cloud(p, 172, 26);
            eyes(p, t, BLUE, 28, 34, 0, 14);
            smile(p, BLUE, 18, 8);
            break;
        }
        case SCENE_DANCING: {
            static const Color kBars[] = {PINK, YELLOW, TEAL, PURPLE, ORANGE, BLUE};
            for (int i = 0; i < 6; ++i) {
                const int h = 2 + abs(swing(t + i * 230, 700 + i * 90, 5));
                for (int j = 0; j < h; ++j) {
                    p.box(4 + i * 40, 230 - j * 9, 32, 6, kBars[i]);
                }
            }
            const int tilt = swing(t, 800, 7);
            p.arc(kLeft, 78 + tilt, 26, 180, 360, 13, PINK);
            p.arc(kRight, 78 - tilt, 26, 180, 360, 13, PINK);
            laugh(p, PINK, 28, 128);
            note(p, 22, 52 + tilt, YELLOW);
            note(p, 214, 60 - tilt, TEAL);
            note(p, 120, 42 + tilt, PURPLE);
            break;
        }
        case SCENE_SINGING: {
            shutEyes(p, PURPLE);
            oh(p, PURPLE, 18, 14 + abs(swing(t, 900, 12)), 176);
            static const Color kNotes[] = {YELLOW, PINK, TEAL};
            for (int i = 0; i < 3; ++i) {
                const int go = (t / 30 + i * 30) % 90;
                note(p, 146 + go, 184 - go * 2 / 3 + swing(t + i * 200, 800, 5), kNotes[i]);
            }
            break;
        }
        case SCENE_HEADPHONES: {
            const int nod = abs(swing(t, 1000, 6));
            p.arc(120, 114 + nod, 104, 195, 345, 10, WHITE);
            p.round(0, 88 + nod, 26, 60, 9, RED);
            p.round(214, 88 + nod, 26, 60, 9, RED);
            arches(p, TEAL, 92 + nod, 22);
            smile(p, TEAL, 22, 9, kMouthY + nod);
            break;
        }
        case SCENE_FOCUSED: {
            const int dx = swing(t, 2400, 10);
            for (int side = -1; side <= 1; side += 2) {
                const int x = 120 + side * 50;
                p.dot(x, kEyeY, 44, WHITE);
                p.dot(x, kEyeY, 38, BLACK);
                if (blinking(t)) {
                    p.round(x - 20, kEyeY, 40, 6, 3, TEAL);
                } else {
                    p.oval(x + dx, kEyeY + 4, 19, 23, TEAL);
                    p.dot(x + dx - 7, kEyeY - 6, 6, WHITE);
                }
            }
            p.box(113, 85, 14, 6, WHITE);
            flat(p, TEAL, 14);
            break;
        }
        case SCENE_CODING: {
            for (int side = -1; side <= 1; side += 2) {
                const int x = 120 + side * 50;
                p.round(x - 44, 50, 88, 76, 12, GREEN);
                p.round(x - 39, 55, 78, 66, 9, INK);
                static const Color kCode[] = {GREEN, TEAL, YELLOW, WHITE, PINK};
                const int row = t / 350;
                for (int i = 0; i < 4; ++i) {
                    const int n = row + i;
                    int w = 22 + (n * 17) % 34;
                    if (i == 3) {
                        w = w * static_cast<int>(t % 350) / 350;
                    }
                    p.box(x - 31 + (n % 3) * 6, 62 + i * 14, max(2, w), 6, kCode[n % 5]);
                }
            }
            p.box(112, 85, 16, 6, GREEN);
            flat(p, GREEN, 16);
            p.text(120, 220, "Do not disturb", 0, GREEN);
            break;
        }
        case SCENE_BUG: {
            const int s = t % 1500 < 200 ? 4 : 0;
            for (int side = -1; side <= 1; side += 2) {
                const int x = 120 + side * 50 + s;
                p.line(x - 22, 66, x + 22, 110, 12, RED);
                p.line(x - 22, 110, x + 22, 66, 12, RED);
            }
            wavy(p, RED, t / 300, 42);
            p.text(120, 218, "It worked yesterday!", 0, WHITE);
            break;
        }
        case SCENE_DIZZY: {
            for (int side = -1; side <= 1; side += 2) {
                const int x = 120 + side * 50;
                int ox = x, oy = kEyeY;
                for (int i = 1; i <= 30; ++i) {
                    const int a = i * 36 + t / 3 % 360;
                    const int r = 2 + i * 12 / 10;
                    const int nx = x + r * cos256(a) / 256;
                    const int ny = kEyeY + r * sin256(a) / 256;
                    p.line(ox, oy, nx, ny, 5, PURPLE);
                    ox = nx;
                    oy = ny;
                }
            }
            wavy(p, PURPLE, 0, 30);
            for (int i = 0; i < 3; ++i) {
                const int a = t / 5 + i * 120;
                star(p, 120 + 88 * cos256(a) / 256, 26 + 12 * sin256(a) / 256, 10, YELLOW);
            }
            break;
        }
        case SCENE_LOADING: {
            static const Color kTrail[] = {TEAL, TEAL, SKY, GRAY, GRAY, NAVY, NAVY, INK};
            const int turn = t / 110;
            for (int side = -1; side <= 1; side += 2) {
                for (int i = 0; i < 8; ++i) {
                    const int a = (turn - i) * 45;
                    p.dot(120 + side * 50 + 30 * cos256(a) / 256, kEyeY + 30 * sin256(a) / 256, 7,
                        kTrail[i]);
                }
            }
            flat(p, TEAL, 16);
            p.text(120, 218, "Brain loading...", 0, WHITE);
            break;
        }
        case SCENE_RICH: {
            const int hop = abs(swing(t, 1100, 5));
            for (int side = -1; side <= 1; side += 2) {
                const int x = 120 + side * 50;
                const int y = 88 - hop;
                p.box(x - 26, y - 34, 52, 8, GREEN);
                p.box(x - 26, y - 15, 52, 8, GREEN);
                p.arc(x - 4, y - 14, 17, 270, 450, 9, GREEN);
                p.box(x - 26, y - 1, 24, 8, GREEN);
                p.line(x - 18, y + 4, x + 16, y + 38, 9, GREEN);
            }
            laugh(p, GREEN, 28, 162);
            for (int i = 0; i < 4; ++i) {
                static const uint8_t kX[] = {16, 224, 34, 206};
                const int y = (t / 14 + i * 62) % 250;
                p.dot(kX[i], y, 8, YELLOW);
                p.dot(kX[i], y, 4, ORANGE);
            }
            break;
        }
        case SCENE_NAUGHTY: {
            eyes(p, 0, PURPLE, 28, 38, swing(t, 2200, 6));
            lids(p, 78, 52);
            p.arc(126, 160, 38, 12, 150, 10, PURPLE);
            p.triangle(140, 190, 154, 184, 150, 204, WHITE);
            p.triangle(24, 42, 52, 34, 28, 6, RED);
            p.triangle(216, 42, 188, 34, 212, 6, RED);
            break;
        }
        case SCENE_TONGUE: {
            eye(p, kLeft, kEyeY, YELLOW);
            p.line(192, 66, 150, 88, 12, YELLOW);
            p.line(150, 88, 192, 110, 12, YELLOW);
            p.round(88, 158, 64, 10, 5, YELLOW);
            const int s = swing(t, 500, 5);
            p.round(112 + s, 162, 40, 46, 18, ROSE);
            p.box(131 + s, 170, 3, 24, RED);
            break;
        }
        case SCENE_CAT: {
            for (int side = -1; side <= 1; side += 2) {
                const int e = (t % 3000 < 250 && side > 0) ? 10 : 0;
                p.triangle(120 + side * 104, 8 + e, 120 + side * 108, 58, 120 + side * 56, 34,
                    ORANGE);
                p.triangle(120 + side * 98, 20 + e, 120 + side * 100, 46, 120 + side * 72, 34,
                    ROSE);
                p.line(120 + side * 64, 158, 120 + side * 112, 152, 4, WHITE);
                p.line(120 + side * 64, 172, 120 + side * 112, 176, 4, WHITE);
                const int x = 120 + side * 50;
                if (blinking(t)) {
                    p.round(x - 28, 94, 56, 6, 3, GREEN);
                } else {
                    p.oval(x, 96, 30, 34, GREEN);
                    p.oval(x + lookX(t), 96, 5 + abs(swing(t, 4000, 10)), 27, INK);
                    p.dot(x - 9, 82, 5, WHITE);
                }
                p.arc(120 + side * 12, 158, 12, 10, 170, 6, ORANGE);
            }
            p.triangle(108, 146, 132, 146, 120, 158, ROSE);
            break;
        }
        case SCENE_PARTY: {
            confetti(p, t);
            p.triangle(120, 2, 92, 48, 148, 48, PINK);
            p.line(108, 26, 134, 34, 4, YELLOW);
            p.line(102, 38, 140, 46, 4, YELLOW);
            arches(p, YELLOW, 94 - abs(swing(t, 700, 6)));
            laugh(p, YELLOW, 32);
            blush(p);
            break;
        }
        case SCENE_JOKE: {
            if (t < 5200) {
                bubble(p, bubbleLines, bubbleRows, false);
                talkingFace(p, t, 4);
            } else {
                bubble(p, punchLines, punchRows, false);
                talkingFace(p, t, 0);
            }
            break;
        }
        case SCENE_FACT: {
            bubble(p, bubbleLines, bubbleRows, false);
            talkingFace(p, t, 2);
            p.dot(218, 120, 11, YELLOW);
            p.box(213, 130, 10, 7, GRAY);
            if (t / 400 % 2) {
                rays(p, 218, 120, 15, 20, 4, -160, 47, YELLOW, 3);
            }
            break;
        }
        case SCENE_QUESTION: {
            bubble(p, bubbleLines, bubbleRows, false);
            talkingFace(p, t, 1);
            p.text(222, 116 + swing(t, 1300, 4), "?", 2, YELLOW);
            break;
        }
        case SCENE_THOUGHT: {
            bubble(p, bubbleLines, bubbleRows, true);
            talkingFace(p, t, talkMood);
            break;
        }
        case SCENE_DREAMING: {
            p.round(8, 6, 224, 100, 30, NAVY);
            p.dot(150, 114, 7, NAVY);
            p.dot(140, 128, 4, NAVY);
            p.triangle(60, 92, 140, 92, 100, 34, GREEN);
            p.triangle(110, 92, 190, 92, 150, 48, TEAL);
            p.dot(196, 34, 13, YELLOW);
            const int x = 40 + (t / 50) % 170;
            p.dot(x, 76, 6, WHITE);
            p.dot(x + 8, 76, 6, WHITE);
            shutEyes(p, BLUE, 176, 18, 9, 32);
            smile(p, BLUE, 13, 6, 214);
            if (t / 700 % 2) {
                p.text(216, 150, "z", 1, WHITE);
            }
            break;
        }
        case SCENE_MEETING: {
            static const Color kC[] = {TEAL, YELLOW, PINK, GREEN};
            const int talker = t / 2200 % 4;
            for (int i = 0; i < 4; ++i) {
                const int x = 6 + i % 2 * 117;
                const int y = 6 + i / 2 * 98;
                p.round(x, y, 111, 92, 8, i == talker ? GREEN : NAVY);
                p.round(x + 3, y + 3, 105, 86, 6, INK);
                const Color c = kC[i];
                if (i == talker) {
                    p.round(x + 24, y + 22, 24, 30, 9, c);
                    p.round(x + 64, y + 22, 24, 30, 9, c);
                    p.oval(x + 56, y + 68, 7, 3 + t / 160 % 3 * 3, c);
                } else {
                    p.dot(x + 36, y + 36, 12, c);
                    p.dot(x + 76, y + 36, 12, c);
                    p.box(x + 23, y + 23, 66, 13, INK);
                    p.round(x + 47, y + 66, 18, 5, 2, c);
                }
            }
            p.text(120, 220, "Could be an email", 0, WHITE);
            break;
        }
        case SCENE_PRETEND: {
            const int dx = swing(t, 2800, 18);
            ball(p, 78, 66, dx, 0, 12, WHITE, 26, 30);
            ball(p, 162, 66, dx, 0, 12, WHITE, 26, 30);
            smile(p, TEAL, 18, 7, 126);
            p.round(60, 150, 120, 64, 6, GRAY);
            p.box(66, 156, 108, 52, INK);
            p.text(120, 182, t / 2500 % 2 ? "Typing..." : "Very busy", 0, GREEN);
            p.box(20, 214, 200, 7, BROWN);
            break;
        }
        case SCENE_IT_WORKS: {
            p.dot(120, 38, 30, GREEN);
            p.line(106, 39, 116, 50, 8, WHITE);
            p.line(116, 50, 136, 28, 8, WHITE);
            arches(p, GREEN, 118 - abs(swing(t, 900, 5)), 22, 12, 44);
            laugh(p, GREEN, 26, 170);
            p.text(120, 222, "Do not touch it!", 0, WHITE);
            break;
        }
        case SCENE_FRIDAY: {
            static const Color kC[] = {PINK, YELLOW, TEAL, PURPLE, ORANGE, GREEN, PINK};
            for (int i = 0; i < 7; ++i) {
                p.box(20 + i * 33, 0, 2, 18, GRAY);
                p.dot(21 + i * 33, 22, 7, (t / 400 + i) % 3 ? kC[i] : GRAY);
            }
            arches(p, PINK, 96 - abs(swing(t, 800, 7)));
            laugh(p, PINK, 30, 152);
            p.text(120, 218, "Laptop closed!", 1, YELLOW);
            break;
        }
        case SCENE_MONDAY: {
            for (int side = -1; side <= 1; side += 2) {
                const int x = 120 + side * 50;
                p.dot(x, 84, 28, GRAY);
                p.box(x - 30, 54, 60, t % 4000 < 300 ? 44 : 30, BLACK);
            }
            flat(p, GRAY, 18, 150);
            p.arc(214, 176, 11, 270, 450, 6, WHITE);
            p.round(172, 154, 44, 42, 8, WHITE);
            p.dot(188 + swing(t, 1500, 3), 142 - t / 60 % 14, 3, GRAY);
            p.text(96, 222, "Is it Friday yet?", 0, WHITE);
            break;
        }
        case SCENE_MORNING: {
            const int rise = max(0, 60 - static_cast<int>(t / 40));
            rays(p, 120, 192 + rise, 82, 104, 6, -165 + swing(t, 3000, 6), 30, ORANGE, 8);
            p.dot(120, 192 + rise, 70, YELLOW);
            p.arc(94, 166 + rise, 14, 180, 360, 7, INK);
            p.arc(146, 166 + rise, 14, 180, 360, 7, INK);
            p.arc(120, 172 + rise, 12, 25, 155, 6, INK);
            p.box(0, 192, 240, 48, BLACK);
            p.box(10, 190, 220, 4, ORANGE);
            p.text(120, 32, "Good morning!", 1, WHITE);
            break;
        }
        case SCENE_LUNCH: {
            eyes(p, t, ORANGE, 22, 28, 0, -24);
            laugh(p, ORANGE, 24, 116);
            p.oval(120, 194, 80, 32, WHITE);
            p.oval(120, 192, 66, 23, SKY);
            p.oval(120, 186, 30, 13, WHITE);
            p.oval(84, 194, 15, 10, YELLOW);
            p.oval(156, 194, 15, 10, GREEN);
            p.oval(120, 206, 16, 7, RED);
            for (int i = 0; i < 3; ++i) {
                p.dot(96 + i * 24, 158 - (t / 45 + i * 7) % 18, 3, GRAY);
            }
            p.text(120, 14, "Lunch time!", 0, WHITE);
            break;
        }
        case SCENE_FESTIVAL: {
            for (int i = 0; i < 3; ++i) {
                static const uint8_t kX[] = {42, 196, 118};
                static const Color kC[] = {PINK, YELLOW, TEAL};
                const int age = (t / 20 + i * 27) % 80;
                if (age < 50) {
                    rays(p, kX[i], 36 + i % 2 * 8, age / 3 + 3, age / 2 + 5, 8, i * 15, 45, kC[i],
                        3);
                }
            }
            arches(p, ORANGE, 110, 22, 12, 44);
            smile(p, ORANGE, 22, 8, 160);
            confetti(p, t);
            p.text(120, 202, titleLine, 0, WHITE);
            break;
        }
        case SCENE_EVENT: {
            char count[20];
            if (eventDaysLeft <= 0) {
                strlcpy(count, "It is today!", sizeof(count));
            } else {
                snprintf(count, sizeof(count), eventDaysLeft == 1 ? "%d day left!" : "%d days left!", eventDaysLeft);
            }
            p.text(120, 32, count, 1, YELLOW);
            eyes(p, t, TEAL, 26, 34, 0, 14);
            oh(p, TEAL, 12, 14, 162);
            p.text(120, 200, titleLine, 0, WHITE);
            p.text(120, 224, "I will keep asking", 0, GRAY);
            break;
        }
        case SCENE_WEEKEND: {
            p.round(26, 40, 86, 54, 16, PURPLE);
            p.round(128, 40, 86, 54, 16, PURPLE);
            p.box(108, 46, 24, 10, PURPLE);
            p.line(50, 48, 40, 86, 8, WHITE);
            p.line(152, 48, 142, 86, 8, WHITE);
            smile(p, PURPLE, 26, 9, 132);
            p.box(0, 176, 240, 22, BLUE);
            for (int i = 0; i < 5; ++i) {
                p.box((i * 56 + t / 60) % 260 - 20, 182 + i % 2 * 7, 20, 3, SKY);
            }
            p.box(0, 198, 240, 42, YELLOW);
            p.line(206, 200, 198, 148, 7, BROWN);
            const int s = swing(t, 2600, 3);
            p.oval(182 + s, 142, 18, 6, GREEN);
            p.oval(214 + s, 142, 18, 6, GREEN);
            p.oval(198 + s, 134, 18, 6, GREEN);
            p.text(100, 220, "Do nothing, fast", 0, INK);
            break;
        }
        case SCENE_GOODBYE: {
            p.dot(206, 30, 20, YELLOW);
            p.dot(215, 23, 18, BLACK);
            for (int side = -1; side <= 1; side += 2) {
                const int x = 110 + side * 50;
                p.dot(x, 92, 28, BLUE);
                p.box(x - 30, 62, 60, 30, BLACK);
            }
            smile(p, BLUE, 22, 9, 158, 110);
            p.text(120, 198, "Go home, human.", 0, WHITE);
            p.text(120, 222, "I will guard the desk", 0, GRAY);
            break;
        }
        default:
            break;
    }
}

// --- what it says ----------------------------------------------------------------------
// Kept in flash and copied out one at a time.

const char kJokes[][72] PROGMEM = {
    "Why do I like dark mode?|Light attracts bugs!",
    "Why was the computer cold?|It left its Windows open!",
    "What does a hungry clock do?|It goes back four seconds!",
    "Why did the phone wear glasses?|It lost its contacts!",
    "What is a computer's favorite snack?|Microchips!",
    "Why was the math book sad?|It had too many problems!",
    "How do trees go online?|They log in!",
    "What do you call a sleeping bull?|A bulldozer!",
    "Why did the scarecrow get a prize?|Outstanding in his field!",
    "Why can't a bicycle stand alone?|It is two tired!",
    "What did zero say to eight?|Nice belt!",
    "Why do cows wear bells?|Their horns do not work!",
    "Which tea is hard to swallow?|Reality!",
    "Want to hear a UDP joke?|You may not get it.",
    "Why was six afraid of seven?|Because seven ate nine!",
    "Why did the clock get detention?|It tocked too much!",
};
const char kFacts[][64] PROGMEM = {
    "An octopus has three hearts!",
    "Bananas are berries. Strawberries are not!",
    "Honey almost never goes bad.",
    "Wombat poop is shaped like cubes!",
    "On Venus, a day is longer than a year.",
    "Otters sometimes hold hands while they sleep.",
    "Cows have best friends.",
    "Butterflies taste with their feet!",
    "Sharks are older than trees.",
    "Chess was born in India.",
    "The dot on an i is called a tittle.",
    "Sunlight takes about 8 minutes to reach us.",
    "An ostrich's eye is bigger than its brain!",
    "Koalas have fingerprints, like you.",
    "Polar bears have black skin.",
    "Flamingos are pink because of their food.",
    "In 1947, a real moth was found inside a computer.",
    "Bees can learn to recognize faces.",
};
const char kQuestions[][64] PROGMEM = {
    "Do fish get thirsty?",
    "If I sleep, who tells the time?",
    "Is a hot dog a sandwich?",
    "Is cereal a soup?",
    "If tomatoes are fruit, is ketchup jam?",
    "Why is it called a building if it is already built?",
    "Do you also run on electricity?",
    "Can I have a chair too?",
    "What does the wall think about all day?",
    "Who told the first joke?",
    "Do penguins have knees?",
    "Are we friends or coworkers?",
};
const char kThoughts[][64] PROGMEM = {
    "I am right all day long!",
    "Small steps are still steps!",
    "One thing at a time.",
    "I watched the wall all night. It did not move.",
    "Someone is thinking too loudly.",
    "I would help, but I have no hands.",
    "Your chair says hello.",
    "I counted to 86400 yesterday.",
    "Sit straight, please!",
    "Coffee is not a meal.",
    "You are doing better than you think.",
    "Being a clock is a full-time job.",
    "I have seen your browser tabs. Too many.",
    "Maybe it needs a restart. Or a nap.",
    "Look out of the window for a minute.",
    "I never take a day off. Respect me.",
};
template <size_t Count, size_t Length>
String pickLine(const char (&lines)[Count][Length], uint8_t &last) {
    uint8_t next = random(Count - 1);
    if (next >= last) {
        ++next;  // never the same line twice in a row
    }
    last = next % Count;
    return String(FPSTR(lines[last]));
}

// How often a scene comes up on an ordinary moment. 0 = only when chooseWeight() says so.
const uint8_t kWeights[SCENE_COUNT] = {
    2, 2, 1, 2, 1, 1, 1, 1, 1, 1, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 0, 0, 0, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 5, 4, 4, 4, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0
};

struct Holiday {
    uint8_t day;
    uint8_t month;
    const char *greeting;
};
const Holiday kHolidays[] = {
    {1, 1, "Happy New Year!"},
    {26, 1, "Happy Republic Day!"},
    {15, 8, "Happy Independence Day!"},
    {25, 12, "Merry Christmas!"},
};

const char* holidayGreeting(const BuddyContext &now) {
    for (const Holiday &holiday : kHolidays) {
        if (now.timeKnown && now.day == holiday.day && now.month == holiday.month) {
            return holiday.greeting;
        }
    }
    return nullptr;
}

// The heart of its common sense: how well does this scene suit the moment?
int chooseWeight(uint8_t scene, const BuddyContext &now) {
    const int hour = now.timeKnown ? now.minutes / 60 : 12;
    const bool weekend = now.timeKnown && (now.weekday == 0 || now.weekday == 6);
    const bool office = now.timeKnown && !weekend && hour >= 9 && hour < 17;

    if (now.focusing) {
        // Quiet company only while someone concentrates.
        return scene == SCENE_FOCUSED || scene == SCENE_CODING ? 6
               : scene == SCENE_CALM || scene == SCENE_HEADPHONES || scene == SCENE_THINKING ? 2 : 0;
    }
    if (now.timeKnown && (now.night || hour < 6 || hour >= 22)) {
        switch (scene) {
            case SCENE_ASLEEP: return 8;
            case SCENE_DREAMING: return 5;
            case SCENE_SLEEPY: return 4;
            case SCENE_THOUGHT:
            case SCENE_QUESTION: return 1;
            case SCENE_GOODBYE: return hour >= 17 && hour < 20 ? 6 : 0;
            case SCENE_MORNING: return hour >= 6 && hour < 10 ? 4 : 0;
            case SCENE_WOKE_UP: return hour >= 6 && hour < 10 ? 4 : 0;
            case SCENE_FESTIVAL: return holidayGreeting(now) ? 4 : 0;
            default: return 0;
        }
    }

    switch (scene) {
        case SCENE_RAINY: return now.raining ? 10 : 0;
        case SCENE_HOT: return now.hot ? 8 : 0;
        case SCENE_COLD: return now.cold ? 8 : 0;
        case SCENE_MORNING: return now.timeKnown && hour < 10 ? 10 : 0;
        case SCENE_WOKE_UP: return now.timeKnown && hour < 10 ? 5 : 0;
        case SCENE_LUNCH: return now.timeKnown && now.minutes >= 12 * 60 + 30 && hour < 14 ? 12 : 0;
        case SCENE_EATING: return hour == 13 ? 5 : 1;
        case SCENE_CHAI: return hour == 11 || hour == 16 ? 6 : 1;
        case SCENE_SLEEPY: return hour == 14 || hour == 15 ? 4 : 1;
        case SCENE_ASLEEP: return 0;
        case SCENE_MEETING:
        case SCENE_PRETEND:
        case SCENE_IT_WORKS: return office ? 2 : 0;
        case SCENE_CODING:
        case SCENE_BUG: return office ? 2 : 0;
        case SCENE_MONDAY: return office && now.weekday == 1 && hour < 13 ? 8 : 0;
        case SCENE_FRIDAY: return now.timeKnown && now.weekday == 5 && hour >= 15 ? 10 : 0;
        case SCENE_WEEKEND: return weekend ? 12 : 0;
        case SCENE_GOODBYE: return now.timeKnown && !weekend && now.minutes >= 16 * 60 + 45 && hour < 20 ? 10 : 0;
        case SCENE_FESTIVAL: return holidayGreeting(now) ? 16 : 0;
        case SCENE_EVENT: return now.eventDays >= 0 && now.eventDays <= 3 ? 8 : 0;
        default: return kWeights[scene];
    }
}

// --- running it --------------------------------------------------------------------------

constexpr uint32_t kFrameMs = 66;
constexpr uint8_t kRecentCount = 10;

TFT_eSprite *strip = nullptr;
uint32_t bandHash[kBandCount];
uint8_t recent[kRecentCount];
uint8_t recentIndex = 0;
uint8_t currentScene = SCENE_HELLO;
uint8_t tourScene = 0;
unsigned long sceneStartMs = 0;
unsigned long sceneLengthMs = 0;
unsigned long lastFrameMs = 0;
int forcedScene = -1;

bool shownRecently(uint8_t scene) {
    for (uint8_t seen : recent) {
        if (seen == scene) {
            return true;
        }
    }
    return false;
}

uint8_t chooseScene(const BuddyContext &now) {
    // Leave out what was shown lately. If that leaves nothing, only avoid a repeat.
    for (int attempt = 0; attempt < 2; ++attempt) {
        int total = 0;
        for (uint8_t scene = 0; scene < SCENE_COUNT; ++scene) {
            if (attempt == 0 ? !shownRecently(scene) : scene != currentScene) {
                total += chooseWeight(scene, now);
            }
        }
        if (total == 0) {
            continue;
        }
        int pick = random(total);
        for (uint8_t scene = 0; scene < SCENE_COUNT; ++scene) {
            if (attempt == 0 ? !shownRecently(scene) : scene != currentScene) {
                pick -= chooseWeight(scene, now);
                if (pick < 0) {
                    return scene;
                }
            }
        }
    }
    return SCENE_HELLO;
}

void startScene(uint8_t scene, const BuddyContext &now) {
    static uint8_t lastJoke = 0, lastFact = 0, lastQuestion = 0, lastThought = 0;
    currentScene = scene;
    recent[recentIndex] = scene;
    recentIndex = (recentIndex + 1) % kRecentCount;
    sceneStartMs = millis();
    sceneLengthMs = 9000 + random(6000);

    switch (scene) {
        case SCENE_JOKE: {
            String joke = pickLine(kJokes, lastJoke);
            const int split = joke.indexOf('|');
            bubbleRows = wrapInto(bubbleLines, joke.substring(0, split));
            punchRows = wrapInto(punchLines, joke.substring(split + 1));
            sceneLengthMs = 12000;
            break;
        }
        case SCENE_FACT:
            bubbleRows = wrapInto(bubbleLines, pickLine(kFacts, lastFact));
            break;
        case SCENE_QUESTION:
            bubbleRows = wrapInto(bubbleLines, pickLine(kQuestions, lastQuestion));
            break;
        case SCENE_THOUGHT:
            bubbleRows = wrapInto(bubbleLines, pickLine(kThoughts, lastThought));
            talkMood = 1 + random(3);
            break;
        case SCENE_FESTIVAL: {
            const char *greeting = holidayGreeting(now);
            strlcpy(titleLine, greeting ? greeting : "Celebrate!", sizeof(titleLine));
            break;
        }
        case SCENE_EVENT: {
            eventDaysLeft = max(0, now.eventDays);
            char rows[kLineCount][kLineLength + 1];
            wrapInto(rows, now.eventTitle != nullptr && now.eventTitle[0] ? now.eventTitle : "Something nice");
            strlcpy(titleLine, rows[0], sizeof(titleLine));
            break;
        }
        default:
            break;
    }
}

void drawFrame() {
    const uint32_t t = (millis() - sceneStartMs) / kFrameMs * kFrameMs;
    for (int band = 0; band < kBandCount; ++band) {
        Pen pen(*strip, band * kBandHeight);
        pen.begin(false);
        drawScene(pen, currentScene, t);
        if (pen.signature() == bandHash[band]) {
            continue;
        }
        bandHash[band] = pen.signature();
        strip->fillSprite(BLACK);
        pen.begin(true);
        drawScene(pen, currentScene, t);
        strip->pushSprite(0, band * kBandHeight);
        yield();
    }
}

}  // namespace

bool buddyIsOpen() {
    return strip != nullptr;
}

void buddyOpen(const BuddyContext &context) {
    tft.fillScreen(TFT_BLACK);
    memset(bandHash, 0, sizeof(bandHash));
    if (strip == nullptr) {
        strip = new TFT_eSprite(&tft);
        strip->setColorDepth(4);
        if (strip->createSprite(DISPLAY_WIDTH, kBandHeight) == nullptr) {
            buddyClose();
            return;  // too little memory right now; the page is redrawn next time round
        }
        strip->createPalette(kPalette, 16);
    }
    startScene(chooseScene(context), context);
    lastFrameMs = 0;
}

void buddyClose() {
    if (strip != nullptr) {
        strip->deleteSprite();
        delete strip;
        strip = nullptr;
    }
}

void buddyTick(const BuddyContext &context) {
    const unsigned long now = millis();
    if (strip == nullptr || now - lastFrameMs < kFrameMs) {
        return;
    }
    lastFrameMs = now;
    if (forcedScene >= 0) {
        startScene(forcedScene, context);
        forcedScene = -1;
    } else if (now - sceneStartMs >= sceneLengthMs) {
        startScene(chooseScene(context), context);
    }
    drawFrame();
}

void buddyShowNext() {
    forcedScene = tourScene;
    tourScene = (tourScene + 1) % SCENE_COUNT;
}

#ifdef BUDDY_TEST
const char *const kSceneNames[SCENE_COUNT] = {
    "hello", "joy", "laughing", "in_love", "kiss", "wink", "shy", "proud", "stars",
    "cool", "calm", "curious", "thinking", "idea", "shocked", "scared", "sad", "crying",
    "tear", "angry", "furious", "annoyed", "suspicious", "bored", "sleepy", "asleep",
    "woke_up", "thirsty", "drinking", "eating", "yummy", "chai", "hot", "cold", "rainy",
    "dancing", "singing", "headphones", "focused", "coding", "bug", "dizzy", "loading",
    "rich", "naughty", "tongue", "cat", "party", "joke", "fact", "question", "thought",
    "dreaming", "meeting", "pretend", "it_works", "friday", "monday", "morning", "lunch",
    "festival", "event", "weekend", "goodbye"
};
int buddySceneCount() { return SCENE_COUNT; }
const char* buddySceneName(int index) { return kSceneNames[index]; }
void buddyForce(int index) { forcedScene = index; }
#endif
