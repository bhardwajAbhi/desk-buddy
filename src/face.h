#ifndef FACE_H
#define FACE_H

#include <stdint.h>

// The companion's eyes, as plain integer shape tests. Nothing here touches the screen, so
// the shapes can be changed without knowing how they are drawn. Coordinates are measured
// from the centre of one eye, with y pointing down.
namespace face {

enum Mood : uint8_t {
    MOOD_CALM = 0,
    MOOD_HAPPY,
    MOOD_THIRSTY,
    MOOD_SLEEPY,
    MOOD_RESTLESS
};

enum Part : uint8_t {
    PART_NONE = 0,
    PART_EYE,
    PART_SHINE,
    PART_SHOE
};

constexpr int kEyeHalfWidth = 27;
constexpr int kEyeHalfHeight = 36;
constexpr int kMaxShift = 7;   // furthest the eyes move sideways when looking around
constexpr int kMaxShiftY = 4;  // and up or down
constexpr int kBoxHalfWidth = kEyeHalfWidth + 9 + kMaxShift;
constexpr int kBoxHalfHeight = kEyeHalfHeight + kMaxShiftY;

inline bool insideCircle(int x, int y, int radius) {
    return x * x + y * y <= radius * radius;
}

inline bool insideRoundBox(int x, int y, int halfWidth, int halfHeight, int radius) {
    x = x < 0 ? -x : x;
    y = y < 0 ? -y : y;
    if (x > halfWidth || y > halfHeight) {
        return false;
    }
    if (radius > halfHeight) {
        radius = halfHeight;
    }
    int cornerX = x - (halfWidth - radius);
    int cornerY = y - (halfHeight - radius);
    return cornerX <= 0 || cornerY <= 0 || insideCircle(cornerX, cornerY, radius);
}

// side is -1 for the left eye and 1 for the right. open runs from 0 (shut) to 100.
inline Part eyePart(int x, int y, int side, Mood mood, int open) {
    if (mood == MOOD_HAPPY) {
        // Smiling eyes: a thick arch with round ends.
        if (y <= 8) {
            return insideCircle(x, y - 8, 34) && !insideCircle(x, y - 8, 20) ? PART_EYE : PART_NONE;
        }
        int endX = (x < 0 ? -x : x) - 27;
        return insideCircle(endX, y - 8, 7) ? PART_EYE : PART_NONE;
    }

    if (mood == MOOD_SLEEPY) {
        // Heavy lids: only the lower part of the eye is left.
        return y >= 6 && insideRoundBox(x, y, kEyeHalfWidth, 24, 18) ? PART_EYE : PART_NONE;
    }

    int halfHeight = kEyeHalfHeight * open / 100;
    if (halfHeight < 3) {
        halfHeight = 3;
    }
    if (!insideRoundBox(x, y, kEyeHalfWidth, halfHeight, 20)) {
        return PART_NONE;
    }
    // Worried: the upper lid slopes down towards the outside of the face.
    if (mood == MOOD_THIRSTY && 2 * (y + 34) < (x * side + kEyeHalfWidth)) {
        return PART_NONE;
    }
    const int shineY = mood == MOOD_THIRSTY ? 2 : -13;  // clear of the sloping lid
    if (open > 70 && insideCircle(x + 9, y - shineY, 8)) {
        return PART_SHINE;
    }
    return PART_EYE;
}

// The walking legs. y runs down from the hips and step counts through one stride.
constexpr int kLegsHalfWidth = 60;
constexpr int kLegsHeight = 28;
constexpr uint8_t kLegSteps = 4;

inline Part legPart(int x, int y, uint8_t step) {
    constexpr int8_t kSwing[kLegSteps] = {13, 0, -13, 0};
    constexpr int8_t kLift[kLegSteps] = {0, 0, 0, 7};
    for (int leg = 0; leg < 2; ++leg) {
        const uint8_t phase = (step + leg * 2) % kLegSteps;
        const int length = 21 - kLift[phase];
        const int fromLeg = x - (leg == 0 ? -30 : 30) - kSwing[phase] * y / length;
        if (y >= length && y < length + 6 && fromLeg >= -5 && fromLeg <= 13) {
            return PART_SHOE;
        }
        if (y >= 0 && y < length && fromLeg >= -4 && fromLeg <= 4) {
            return PART_EYE;
        }
    }
    return PART_NONE;
}

}  // namespace face

#endif
