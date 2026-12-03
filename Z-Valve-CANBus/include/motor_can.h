#pragma once

#include "valve_control.h"

#define MOTOR_CONTROLLER_VICTOR_SPX 1
#define MOTOR_CONTROLLER_TALON_SRX 2
#define MOTOR_CONTROLLER_DMC60C 3
#ifndef MOTOR_CONTROLLER
#define MOTOR_CONTROLLER MOTOR_CONTROLLER_VICTOR_SPX
#endif
#ifndef MOTOR_SPEED_PERMILLE
#define MOTOR_SPEED_PERMILLE 1000
#endif

namespace motor {

constexpr unsigned kValveCount = 4;
constexpr uint32_t kReversalDelayMs = 100;
constexpr uint32_t kMaxTravelMs = 120000;
constexpr uint32_t kStatusIntervalMs = 60000;
constexpr uint32_t kRefreshMs = 10;
constexpr uint32_t kTxDeadlineMs = 5;
constexpr uint32_t kSupervisorDeadlineMs = 40;
constexpr uint32_t kRxTimeoutMs = 500;
constexpr uint32_t kDiscoveryMs = 2000;
static_assert(MOTOR_SPEED_PERMILLE > 0 && MOTOR_SPEED_PERMILLE <= 1000,
              "CAN output magnitude must be 1-1000 permille");

#if MOTOR_CONTROLLER == MOTOR_CONTROLLER_VICTOR_SPX
constexpr const char *kControllerName = "Victor SPX (non-FRC CAN)";
constexpr uint32_t kDeviceBase = 0x01040000;
constexpr int32_t kFullOutput = 1023;
constexpr bool kNeedsEnable = true;
#elif MOTOR_CONTROLLER == MOTOR_CONTROLLER_TALON_SRX
constexpr const char *kControllerName = "Talon SRX (non-FRC CAN)";
constexpr uint32_t kDeviceBase = 0x02040000;
constexpr int32_t kFullOutput = 1023;
constexpr bool kNeedsEnable = true;
#elif MOTOR_CONTROLLER == MOTOR_CONTROLLER_DMC60C
constexpr const char *kControllerName = "Digilent DMC60C";
constexpr uint32_t kDeviceBase = 0x02060000;
constexpr int32_t kFullOutput = 32767;
constexpr bool kNeedsEnable = false;
#else
#error "Unsupported CAN motor controller"
#endif

struct Frame {
    uint32_t id = 0;
    uint8_t dlc = 8;
    uint8_t data[8]{};
};

inline int32_t outputFor(valve::Motion motion, bool openClockwise) {
    if (motion == valve::Motion::Stopped) return 0;
    const int32_t magnitude = kFullOutput * MOTOR_SPEED_PERMILLE / 1000;
    return ((motion == valve::Motion::Opening) == openClockwise) ? magnitude : -magnitude;
}

inline Frame controlFrame(uint8_t deviceId, int32_t demand) {
    Frame frame{};
    frame.id = kDeviceBase | deviceId;
    const uint32_t bits = static_cast<uint32_t>(demand);
#if MOTOR_CONTROLLER == MOTOR_CONTROLLER_DMC60C
    // DMC60C target order is H,L,M; no limit or brake overrides.
    frame.data[0] = demand == 0 ? 15 : 0;
    frame.data[3] = static_cast<uint8_t>(bits >> 16);
    frame.data[4] = static_cast<uint8_t>(bits);
    frame.data[5] = static_cast<uint8_t>(bits >> 8);
#else
    frame.id |= 0x00040080;
    frame.data[0] = static_cast<uint8_t>(bits >> 16);
    frame.data[1] = static_cast<uint8_t>(bits >> 8);
    frame.data[2] = static_cast<uint8_t>(bits);
#endif
    return frame;
}

inline Frame enableFrame(bool enabled) {
    Frame frame{};
    frame.id = 0x000401BF;
    frame.data[0] = enabled ? 1 : 0;
    return frame;
}

inline bool fresh(bool seen, uint32_t now, uint32_t lastRx) {
    return seen && now - lastRx < kRxTimeoutMs;
}

enum class RequestKind : uint8_t { None, Control, Enable };
struct Request {
    RequestKind kind = RequestKind::None;
    unsigned index = 0;
    int32_t demand = 0;
};

// Holds current demands, not a queue of already encoded drive frames.
class Refresh {
public:
    void set(unsigned index, int32_t demand) { desired_[index] = demand; }

    bool initialized() const {
        for (bool sent : sent_) {
            if (!sent) return false;
        }
        return !kNeedsEnable || enableSent_;
    }

    int32_t effective(unsigned index, uint32_t now, bool ready) const {
        if (!ready) return 0;
        const int32_t demand = desired_[index];
        const int sign = demand > 0 ? 1 : demand < 0 ? -1 : 0;
        if (sign != 0 && lastSign_[index] != 0 && sign != lastSign_[index] &&
            (applied_[index] != 0 || now - neutralAt_[index] < kReversalDelayMs)) {
            return 0;
        }
        return demand;
    }

    Request next(uint32_t now, bool ready) const {
        for (unsigned index = 0; index < kValveCount; ++index) {
            const int32_t demand = effective(index, now, ready);
            if (!sent_[index] || demand != applied_[index]) {
                return {RequestKind::Control, index, demand};
            }
        }
        if (kNeedsEnable) {
            const bool enable = enabled(now, ready);
            if (!enableSent_ || enable != lastEnabled_ || now - enableAt_ >= kRefreshMs) {
                return {RequestKind::Enable, 0, enable ? 1 : 0};
            }
        }
        for (unsigned index = 0; index < kValveCount; ++index) {
            if (now - sentAt_[index] >= kRefreshMs) {
                return {RequestKind::Control, index, effective(index, now, ready)};
            }
        }
        return {};
    }

    void complete(Request request, uint32_t now) {
        if (request.kind == RequestKind::Enable) {
            enableSent_ = true;
            lastEnabled_ = request.demand != 0;
            enableAt_ = now;
        } else if (request.kind == RequestKind::Control) {
            const unsigned index = request.index;
            if (request.demand == 0 && (!sent_[index] || applied_[index] != 0)) {
                neutralAt_[index] = now;
            }
            if (request.demand != 0) lastSign_[index] = request.demand > 0 ? 1 : -1;
            applied_[index] = request.demand;
            sent_[index] = true;
            sentAt_[index] = now;
        }
    }

    bool obsolete(Request request, uint32_t now, bool ready) const {
        if (request.kind == RequestKind::Enable) {
            return request.demand != 0 && !enabled(now, ready);
        }
        return request.kind == RequestKind::Control && request.demand != 0 &&
            request.demand != effective(request.index, now, ready);
    }

private:
    bool enabled(uint32_t now, bool ready) const {
        for (unsigned index = 0; index < kValveCount; ++index) {
            if (effective(index, now, ready) != 0) return true;
        }
        return false;
    }
    int32_t desired_[kValveCount]{};
    int32_t applied_[kValveCount]{};
    int lastSign_[kValveCount]{};
    bool sent_[kValveCount]{};
    uint32_t sentAt_[kValveCount]{};
    uint32_t neutralAt_[kValveCount]{};
    bool enableSent_ = false;
    bool lastEnabled_ = false;
    uint32_t enableAt_ = 0;
};

}
