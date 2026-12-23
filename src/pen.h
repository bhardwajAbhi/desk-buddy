#ifndef PEN_H
#define PEN_H

#include <Arduino.h>
#include <TFT_eSPI.h>

#include "config.h"

// Shared drawing tools for Buddy and the moving clock faces. A picture is described by
// simple shapes and drawn in thin strips, so nothing flickers and very little memory is used.
namespace pen {

// Every picture is drawn from these 16 colours. That lets a strip of the screen fit in very
// little memory: four bits for each pixel.
enum Color : uint8_t {
    BLACK, WHITE, TEAL, YELLOW, PINK, ORANGE, RED, BLUE,
    PURPLE, GREEN, SKY, INK, GRAY, NAVY, ROSE, BROWN
};

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

extern const uint16_t kPalette[16];

constexpr int kBandHeight = 24;
constexpr int kBandCount = DISPLAY_HEIGHT / kBandHeight;
constexpr int kLeft = 70;    // eye centres
constexpr int kRight = 170;
constexpr int kEyeY = 88;
constexpr int kMouthY = 172;

enum Align : uint8_t { MIDDLE, LEFT, RIGHT };

// 0 small, 1 medium, 2 large, 3 extra large; the last two hold only digits and ":/".
enum FontId : uint8_t { SMALL, MEDIUM, LARGE, EXTRA, TIME, TIME_BIG, FONT_COUNT };
extern const GFXfont *const kFonts[FONT_COUNT];
extern const uint8_t kFontHalfHeight[FONT_COUNT];

// sin() and cos() in 1/256 steps, from whole degrees, without slow floating point.
int sin256(int degrees);
int cos256(int degrees);
// Swings between -amount and +amount once per period.
int swing(uint32_t t, uint32_t period, int amount);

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
    // x is the middle, the left end or the right end of the text; y is always its middle.
    void text(int x, int y, const char *value, uint8_t font, Color c, Align align = MIDDLE) {
        const int half = kFontHalfHeight[font];
        int sum = 0;
        for (const char *letter = value; *letter; ++letter) {
            sum = sum * 31 + *letter;
        }
        if (touch(8, y - half, y + half, x, y, sum, font * 4 + align, c)) {
            sprite.setFreeFont(kFonts[font]);
            sprite.setTextDatum(align == LEFT ? ML_DATUM : align == RIGHT ? MR_DATUM : MC_DATUM);
            sprite.setTextColor(c);
            sprite.drawString(value, x, y - top);
        }
    }

    // A one-colour picture kept in flash; x and y are its top left corner.
    void picture(int x, int y, const uint8_t *bits, int w, int h, Color c) {
        if (touch(9, y, y + h, x, y, static_cast<int>(reinterpret_cast<uintptr_t>(bits)), w, c)) {
            sprite.drawBitmap(x, y - top, bits, w, h, c);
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

// Clears the screen and gets ready to draw. Only one picture can be open at a time.
void openStrip(const uint16_t *palette = kPalette);
void closeStrip();

using DrawFunction = void (*)(Pen &p, uint32_t t);
// Runs the drawing for every strip and sends only those that have changed.
void drawStrips(DrawFunction draw, uint32_t t);

// Parts of a face.
bool blinking(uint32_t t);
int lookX(uint32_t t);
void eye(Pen &p, int x, int y, Color c, int w = 28, int h = 38, bool shine = true);
void eyes(Pen &p, uint32_t t, Color c, int w = 28, int h = 38, int dx = 0, int dy = 0, bool shine =
        true);
void ball(Pen &p, int x, int y, int dx, int dy, int r, Color white = WHITE, int w = 34, int h = 40);
void arches(Pen &p, Color c, int y = kEyeY, int r = 26, int w = 13, int gap = 50);
void shutEyes(Pen &p, Color c, int y = kEyeY, int r = 26, int w = 13, int gap = 50);
void lids(Pen &p, int innerY, int outerY);
void smile(Pen &p, Color c, int r = 24, int w = 9, int y = kMouthY, int x = 120);
void frown(Pen &p, Color c, int r = 22, int w = 9, int y = kMouthY, int x = 120);
void flat(Pen &p, Color c, int w = 22, int y = kMouthY, int x = 120);
void laugh(Pen &p, Color c, int r = 32, int y = kMouthY - 14, int x = 120);
void oh(Pen &p, Color c, int rx = 13, int ry = 17, int y = kMouthY, int x = 120);
void wavy(Pen &p, Color c, int shift = 0, int half = 38, int y = kMouthY);
void blush(Pen &p, int y = 142);
void heart(Pen &p, int x, int y, int r, Color c = RED);
void star(Pen &p, int x, int y, int r, Color c, int turn = 0);
void drop(Pen &p, int x, int y, int r, Color c = SKY);
void note(Pen &p, int x, int y, Color c);
void rays(Pen &p, int x, int y, int from, int to, int count, int first, int gap, Color c, int w =
        4);
void cloud(Pen &p, int x, int y, Color c = GRAY);
void flake(Pen &p, int x, int y);
void snore(Pen &p, uint32_t t);
void confetti(Pen &p, uint32_t t);

}  // namespace pen

#endif
