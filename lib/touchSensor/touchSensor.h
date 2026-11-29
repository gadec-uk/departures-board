/*
 * Departures Board / Matrix Departures Board / Departures Board +
 * (c) 2026 Gadec Software
 *
 * touchSensor Library - supports TTP223 and all simple momentary contact switches
 *
 * https://github.com/gadec-uk
 *
 * This work is licensed under Creative Commons Attribution-NonCommercial-ShareAlike 4.0 International.
 * To view a copy of this license, visit https://creativecommons.org/licenses/by-nc-sa/4.0/
 */

#pragma once
#include <Arduino.h>

class touchSensor {
  private:
    uint8_t _pin;
    bool lastState = LOW;
    bool currentState = LOW;
    unsigned long lastDebounceMs = 0;
    unsigned long debounceDelay = 40;
    unsigned long touchStartedMs = 0;
    bool shortTapDetected = false;
    bool longTapDetected = false;
    bool doubleTapDetected = false;
    bool waitingForDoubleTap = false;

    unsigned long longTapMs = 800;
    unsigned long doubleTapWindowMs = 400;
    unsigned long firstTapEndTimeMs = 0;
    unsigned long lastTapTime = 0;
    unsigned const long minimumTapMs = 160;
    unsigned const long maxTapMs = 2000;

  public:
    touchSensor(uint8_t pin);
    void reset();
    void updateTouchState();
    bool isTouched();
    bool wasShortTapped();
    bool wasLongTapped();
    bool wasDoubleTapped();
    int secsSinceLastTap();
    void setLongTapTime(unsigned long ms);
    void setDebounceTime(unsigned long ms);
    void setDoubleTapWindow(unsigned long ms);
};
