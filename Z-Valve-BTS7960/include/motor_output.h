#pragma once

#include "valve_control.h"

namespace motor {

constexpr uint32_t kPwmFrequencyHz = 20000;
constexpr uint32_t kPeriodNs = 1000000000UL / kPwmFrequencyHz;
constexpr uint32_t kReversalDelayMs = 100;
constexpr uint32_t kMaxTravelMs = 120000;
constexpr uint32_t kStatusIntervalMs = 60000;
constexpr unsigned kValveCount = 4;
constexpr uint32_t kMotorDuty = 255;
constexpr uint32_t kMotorPulseNs = kPeriodNs * kMotorDuty / 255;
constexpr const char *kControllerName = "BTS7960";

static_assert(kMotorDuty > 0 && kMotorDuty <= 255, "Invalid BTS7960 duty");

struct Output {
    uint32_t primaryNs;
    uint32_t secondaryNs;
    bool enabled;
};

inline Output outputFor(valve::Motion motion, bool openClockwise) {
    if (motion == valve::Motion::Stopped) return {0, 0, false};
    const bool clockwise = (motion == valve::Motion::Opening) == openClockwise;
    return {clockwise ? kMotorPulseNs : 0, clockwise ? 0 : kMotorPulseNs, true};
}

}
