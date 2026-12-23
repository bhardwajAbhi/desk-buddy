#ifndef BUDDY_H
#define BUDDY_H

#include <Arduino.h>

// Buddy: the clock is the body and the screen is its face. It shows one small animated
// scene after another, chosen at random from those that suit the moment.

struct BuddyContext {
    bool timeKnown;
    int minutes;       // local minutes past midnight
    int weekday;       // 0 = Sunday
    int day;
    int month;         // 1 to 12
    bool night;
    bool raining;
    bool hot;
    bool cold;
    bool focusing;     // a focus timer is running
    int eventDays;     // whole days until the event, -1 without one
    const char *eventTitle;
};

void buddyOpen(const BuddyContext &context);   // clears the screen and starts a scene
void buddyClose();                             // gives the memory back
bool buddyIsOpen();
void buddyTick(const BuddyContext &context);   // call often; draws only what has changed
void buddyShowNext();                          // steps through every scene in order

#ifdef BUDDY_TEST
int buddySceneCount();
const char* buddySceneName(int index);
void buddyForce(int index);
#endif

#endif
