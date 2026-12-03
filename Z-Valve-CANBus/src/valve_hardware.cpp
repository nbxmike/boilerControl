#include <zephyr/drivers/can.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include "valve_hardware.h"

LOG_MODULE_REGISTER(valve_hardware, LOG_LEVEL_INF);

namespace {

struct ValveIo {
    gpio_dt_spec openLimit;
    gpio_dt_spec closedLimit;
    uint8_t deviceId;
    bool openClockwise;
};
#define VALVE_IO(node) {GPIO_DT_SPEC_GET(node, open_limit_gpios), \
    GPIO_DT_SPEC_GET(node, closed_limit_gpios), DT_PROP(node, can_device_id), \
    !DT_PROP(node, open_counterclockwise)}
#define CHECK_IO(node) BUILD_ASSERT(DT_PROP(node, can_device_id) >= 0 && \
    DT_PROP(node, can_device_id) <= 62, "CAN motor device ID must be 0-62");
DT_FOREACH_CHILD(DT_PATH(valves), CHECK_IO)
constexpr ValveIo valves[] = {
    VALVE_IO(DT_NODELABEL(valve1)), VALVE_IO(DT_NODELABEL(valve2)),
    VALVE_IO(DT_NODELABEL(valve3)), VALVE_IO(DT_NODELABEL(valve4)),
};
static_assert(ARRAY_SIZE(valves) == motor::kValveCount, "Four valves required");
static_assert(valves[0].deviceId != valves[1].deviceId &&
    valves[0].deviceId != valves[2].deviceId && valves[0].deviceId != valves[3].deviceId &&
    valves[1].deviceId != valves[2].deviceId && valves[1].deviceId != valves[3].deviceId &&
    valves[2].deviceId != valves[3].deviceId, "CAN motor IDs must be unique");
const device *const bus = DEVICE_DT_GET(DT_CHOSEN(zephyr_canbus));
atomic_t commands[motor::kValveCount];
atomic_t statuses[motor::kValveCount];
atomic_t rxAt[motor::kValveCount];
atomic_t rxSeen[motor::kValveCount];
unsigned rxIndices[] = {0, 1, 2, 3};
atomic_t txResult;
constexpr atomic_val_t kTxPending = 1;

void receive(const device *, can_frame *frame, void *context) {
    if ((frame->flags & CAN_FRAME_RTR) != 0 || frame->dlc == 0) return;
    const unsigned index = *static_cast<unsigned *>(context);
    atomic_set(&rxAt[index], static_cast<atomic_val_t>(k_uptime_get_32()));
    atomic_set(&rxSeen[index], 1);
}

void transmitted(const device *, int result, void *) {
    atomic_set(&txResult, result);
}

int readLimits(unsigned index, valve::Limits &limits) {
    const int open = gpio_pin_get_dt(&valves[index].openLimit);
    const int closed = gpio_pin_get_dt(&valves[index].closedLimit);
    if (open < 0 || closed < 0) return open < 0 ? open : closed;
    limits = {open != 0, closed != 0};
    return 0;
}

bool fresh(unsigned index, uint32_t now) {
    return motor::fresh(atomic_get(&rxSeen[index]) != 0, now,
                       static_cast<uint32_t>(atomic_get(&rxAt[index])));
}

void faultBus(int error) {
    LOG_ERR("CAN supervision fault (%d); all valves latched off until reboot", error);
    // TWAI stop aborts the sole in-flight frame, so a stale drive cannot retry later.
    const int result = can_stop(bus);
    if (result < 0) LOG_ERR("CAN abort/stop failed: %d", result);
    LOG_ERR("CAN refresh stopped; controller watchdogs must remove motor drive");
    for (unsigned index = 0; index < motor::kValveCount; ++index) {
        atomic_set(&statuses[index], static_cast<atomic_val_t>(valve::Status::Error));
    }
}

}

namespace hardware {

int initialize() {
    if (!device_is_ready(bus)) return -ENODEV;
    for (unsigned index = 0; index < motor::kValveCount; ++index) {
        const ValveIo &io = valves[index];
        if (!gpio_is_ready_dt(&io.openLimit) || !gpio_is_ready_dt(&io.closedLimit)) {
            return -ENODEV;
        }
        int result = gpio_pin_configure_dt(&io.openLimit, GPIO_INPUT);
        if (result == 0) result = gpio_pin_configure_dt(&io.closedLimit, GPIO_INPUT);
        valve::Limits limits{};
        if (result == 0) result = readLimits(index, limits);
        if (result < 0) return result;
        atomic_set(&statuses[index], static_cast<atomic_val_t>(valve::Status::Error));
        const can_filter filter{
            .id = motor::kDeviceBase | io.deviceId,
            .mask = 0x1FFF003F,
            .flags = CAN_FILTER_IDE,
        };
        result = can_add_rx_filter(bus, receive, &rxIndices[index], &filter);
        if (result < 0) return result;
    }
    int result = can_set_mode(bus, CAN_MODE_MANUAL_RECOVERY);
    if (result == 0) result = can_set_bitrate(bus, 1000000);
    if (result == 0) result = can_start(bus);
    if (result < 0) return result;
    LOG_INF("Four CAN valves initialized: %s; 1 Mbit/s; waiting for IDs %u,%u,%u,%u",
        motor::kControllerName, valves[0].deviceId, valves[1].deviceId,
        valves[2].deviceId, valves[3].deviceId);
    return 0;
}

void submit(unsigned index, valve::Command command) {
    atomic_set(&commands[index], static_cast<atomic_val_t>(command));
}

valve::Status status(unsigned index) {
    return static_cast<valve::Status>(atomic_get(&statuses[index]));
}

void motorThread(void *, void *, void *) {
    valve::Control controls[motor::kValveCount];
    motor::Refresh refresh;
    motor::Request pending{};
    bool inFlight = false;
    bool ready = false;
    bool faulted = false;
    const uint32_t startedAt = k_uptime_get_32();
    uint32_t lastLoopAt = startedAt;
    uint32_t txAt = 0;
    for (;;) {
        const uint32_t now = k_uptime_get_32();
        int result = 0;
        if (!faulted) {
            if (now - lastLoopAt > motor::kSupervisorDeadlineMs) result = -ETIMEDOUT;
            can_state state;
            if (result == 0) result = can_get_state(bus, &state, nullptr);
            if (result == 0 && (state == CAN_STATE_BUS_OFF || state == CAN_STATE_ERROR_PASSIVE)) {
                LOG_ERR("CAN bus state %d", state);
                result = -ENETDOWN;
            }
            bool allPresent = true;
            for (unsigned index = 0; index < motor::kValveCount; ++index) {
                if (!fresh(index, now)) {
                    allPresent = false;
                    if (ready || now - startedAt >= motor::kDiscoveryMs) {
                        LOG_ERR("Valve %u CAN ID %u missing or stale", index + 1, valves[index].deviceId);
                        result = -ENOTCONN;
                    }
                }
            }
            if (!ready && allPresent && refresh.initialized()) {
                ready = true;
                LOG_INF("All configured CAN controllers present; motion commands enabled");
            }
        }
        for (unsigned index = 0; index < motor::kValveCount; ++index) {
            const auto command = static_cast<valve::Command>(
                atomic_set(&commands[index], static_cast<atomic_val_t>(valve::Command::Invalid)));
            if (faulted || result < 0) continue;
            valve::Limits limits{};
            result = readLimits(index, limits);
            if (result < 0) {
                LOG_ERR("Valve %u limit GPIO read failed: %d", index + 1, result);
                continue;
            }
            if (!ready && command != valve::Command::Invalid) {
                LOG_WRN("Valve %u command discarded: CAN discovery incomplete", index + 1);
            }
            controls[index].request(ready ? command : valve::Command::Invalid, limits, now);
            refresh.set(index, motor::outputFor(controls[index].motion(), valves[index].openClockwise));
            atomic_set(&statuses[index], static_cast<atomic_val_t>(
                ready ? controls[index].status(limits) : valve::Status::Error));
        }
        if (!faulted && result == 0 && inFlight) {
            const int completion = atomic_get(&txResult);
            if (completion == kTxPending) {
                if (refresh.obsolete(pending, now, ready)) {
                    LOG_ERR("Aborting obsolete in-flight drive/enable frame");
                    result = -ECANCELED;
                } else if (now - txAt >= motor::kTxDeadlineMs) {
                    LOG_ERR("CAN transmit completion exceeded %u ms", motor::kTxDeadlineMs);
                    result = -ETIMEDOUT;
                }
            } else {
                result = completion;
                if (result == 0) refresh.complete(pending, now);
                else LOG_ERR("CAN transmit completion failed: %d", result);
                inFlight = false;
            }
        }
        if (!faulted && result == 0 && !inFlight) {
            pending = refresh.next(now, ready);
            if (pending.kind != motor::RequestKind::None) {
                const motor::Frame encoded = pending.kind == motor::RequestKind::Enable
                    ? motor::enableFrame(pending.demand != 0)
                    : motor::controlFrame(valves[pending.index].deviceId, pending.demand);
                can_frame frame{};
                frame.id = encoded.id;
                frame.dlc = encoded.dlc;
                frame.flags = CAN_FRAME_IDE;
                memcpy(frame.data, encoded.data, encoded.dlc);
                atomic_set(&txResult, kTxPending);
                result = can_send(bus, &frame, K_NO_WAIT, transmitted, nullptr);
                if (result == 0) {
                    inFlight = true;
                    txAt = now;
                } else LOG_ERR("CAN transmit submission failed: %d", result);
            }
        }
        if (!faulted && result < 0) {
            faulted = true;
            faultBus(result);
        }
        lastLoopAt = now;
        k_sleep(K_MSEC(1));
    }
}

}
