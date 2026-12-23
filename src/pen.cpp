#include "pen.h"

#include "display.h"
#include "time_font.h"

namespace pen {

const uint16_t kPalette[16] = {
    rgb(0, 0, 0),       rgb(255, 255, 255), rgb(64, 232, 214), rgb(255, 205, 60),
    rgb(255, 90, 170),  rgb(255, 140, 50),  rgb(255, 70, 60),  rgb(70, 140, 255),
    rgb(170, 110, 255), rgb(130, 235, 80),  rgb(150, 215, 255), rgb(16, 20, 40),
    rgb(120, 130, 150), rgb(16, 48, 112),   rgb(255, 110, 130), rgb(170, 100, 50),
};

const GFXfont *const kFonts[FONT_COUNT] = {&FreeSansBold9pt7b,  &FreeSansBold12pt7b, &FreeSansBold18pt7b,
                                           &FreeSansBold24pt7b, &kTimeDigits,        &kTimeDigitsBig};
const uint8_t kFontHalfHeight[FONT_COUNT] = {13, 19, 25, 32, 30, 40};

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

int swing(uint32_t t, uint32_t period, int amount) {
    return sin256(static_cast<int>((t % period) * 360UL / period)) * amount / 256;
}

namespace {

TFT_eSprite *strip = nullptr;
uint32_t bandHash[kBandCount];
uint16_t stripPalette[16];

}  // namespace

void openStrip(const uint16_t *palette) {
    tft.fillScreen(TFT_BLACK);
    memset(bandHash, 0, sizeof(bandHash));
    memcpy(stripPalette, palette, sizeof(stripPalette));
    if (strip == nullptr) {
        strip = new TFT_eSprite(&tft);
        strip->setColorDepth(4);
    }
}

void closeStrip() {
    delete strip;
    strip = nullptr;
}

void drawStrips(DrawFunction draw, uint32_t t) {
    // The strip exists only while a frame is drawn. In between, the web page and the weather
    // can use its memory. Without enough memory this frame is skipped and the next one tries.
    if (strip == nullptr || strip->createSprite(DISPLAY_WIDTH, kBandHeight) == nullptr) {
        return;
    }
    strip->createPalette(stripPalette, 16);
    for (int band = 0; band < kBandCount; ++band) {
        Pen pen(*strip, band * kBandHeight);
        pen.begin(false);
        draw(pen, t);
        if (pen.signature() == bandHash[band]) {
            continue;
        }
        bandHash[band] = pen.signature();
        strip->fillSprite(BLACK);
        pen.begin(true);
        draw(pen, t);
        strip->pushSprite(0, band * kBandHeight);
        yield();
    }
    strip->deleteSprite();
}

// --- parts of a face ---------------------------------------------------------------

bool blinking(uint32_t t) {
    return (t + 1500) % 3400 < 170;
}

// Slow, slightly irregular looking around.
int lookX(uint32_t t) {
    static const int8_t kSteps[] = {0, 0, 7, 7, 0, -7, -7, 0, 4, -4};
    return kSteps[(t / 900) % sizeof(kSteps)];
}

void eye(Pen &p, int x, int y, Color c, int w, int h, bool shine) {
    p.round(x - w, y - h, w * 2, h * 2, 20, c);
    if (shine && h > 14) {
        p.dot(x - 9, y - h * 36 / 100, 8, WHITE);
    }
}

void eyes(Pen &p, uint32_t t, Color c, int w, int h, int dx, int dy, bool shine) {
    const int open = blinking(t) ? 4 : h;
    eye(p, kLeft + dx, kEyeY + dy, c, w, open, shine);
    eye(p, kRight + dx, kEyeY + dy, c, w, open, shine);
}

void ball(Pen &p, int x, int y, int dx, int dy, int r, Color white, int w, int h) {
    p.round(x - w, y - h, w * 2, h * 2, 26, white);
    p.oval(x + dx, y + dy, r, r * 5 / 4, INK);
    p.dot(x + dx - r / 3, y + dy - r / 2, max(2, r / 3), WHITE);
}

void arches(Pen &p, Color c, int y, int r, int w, int gap) {
    p.arc(120 - gap, y + 8, r, 180, 360, w, c);
    p.arc(120 + gap, y + 8, r, 180, 360, w, c);
}

void shutEyes(Pen &p, Color c, int y, int r, int w, int gap) {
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

void smile(Pen &p, Color c, int r, int w, int y, int x) {
    p.arc(x, y - r / 2, r, 25, 155, w, c);
}
void frown(Pen &p, Color c, int r, int w, int y, int x) {
    p.arc(x, y + r / 2, r, 205, 335, w, c);
}
void flat(Pen &p, Color c, int w, int y, int x) {
    p.round(x - w, y - 4, w * 2, 8, 4, c);
}
void laugh(Pen &p, Color c, int r, int y, int x) {
    p.dot(x, y, r, c);
    p.oval(x, y + r * 6 / 10, r / 2, r / 4, ROSE);
    p.box(x - r - 1, y - r - 1, r * 2 + 3, r + 1, BLACK);
}
void oh(Pen &p, Color c, int rx, int ry, int y, int x) {
    p.oval(x, y, rx, ry, c);
    if (rx > 10) {
        p.oval(x, y, rx - 6, ry - 6, BLACK);
    }
}
void wavy(Pen &p, Color c, int shift, int half, int y) {
    const int parts = half / 6;
    for (int i = 0; i < parts; ++i) {
        const int a = ((i + shift) % 2) ? -5 : 5;
        p.line(120 - half + i * 12, y + a, 120 - half + (i + 1) * 12, y - a, 7, c);
    }
}
void blush(Pen &p, int y) {
    p.oval(26, y, 16, 8, ROSE);
    p.oval(214, y, 16, 8, ROSE);
}

void heart(Pen &p, int x, int y, int r, Color c) {
    const int half = r * 54 / 100;
    p.dot(x - r / 2, y - r * 3 / 10, half, c);
    p.dot(x + r / 2, y - r * 3 / 10, half, c);
    p.triangle(x - r * 95 / 100, y - r / 12, x + r * 95 / 100, y - r / 12, x, y + r, c);
}
void star(Pen &p, int x, int y, int r, Color c, int turn) {
    for (int i = 0; i < 5; ++i) {
        const int a = turn - 90 + i * 72;
        p.triangle(x + r * cos256(a) / 256, y + r * sin256(a) / 256,
                   x + r * 45 / 100 * cos256(a + 90) / 256, y + r * 45 / 100 * sin256(a + 90) / 256,
                   x + r * 45 / 100 * cos256(a - 90) / 256, y + r * 45 / 100 * sin256(a - 90) / 256, c);
    }
    p.dot(x, y, r * 42 / 100, c);
}
void drop(Pen &p, int x, int y, int r, Color c) {
    p.triangle(x, y - r * 2, x - r + 1, y - r / 3, x + r - 1, y - r / 3, c);
    p.dot(x, y, r, c);
}
void note(Pen &p, int x, int y, Color c) {
    p.dot(x - 2, y, 6, c);
    p.box(x + 2, y - 24, 4, 24, c);
    p.line(x + 4, y - 23, x + 13, y - 17, 4, c);
}
void rays(Pen &p, int x, int y, int from, int to, int count, int first, int gap, Color c, int w) {
    for (int i = 0; i < count; ++i) {
        const int a = first + i * gap;
        p.line(x + from * cos256(a) / 256, y + from * sin256(a) / 256,
               x + to * cos256(a) / 256, y + to * sin256(a) / 256, w, c);
    }
}
void cloud(Pen &p, int x, int y, Color c) {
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

}  // namespace pen
