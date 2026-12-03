#include <assert.h>
#include <initializer_list>
#include <stdio.h>
#include "motor_can.h"

using motor::RequestKind;

void initialize(motor::Refresh &refresh, uint32_t now) {
    for (unsigned index = 0; index < 4; ++index) {
        const auto request = refresh.next(now, false);
        assert(request.kind == RequestKind::Control && request.index == index && request.demand == 0);
        refresh.complete(request, now);
    }
    if (motor::kNeedsEnable) {
        const auto request = refresh.next(now, false);
        assert(request.kind == RequestKind::Enable && request.demand == 0);
        refresh.complete(request, now);
    }
    assert(refresh.initialized());
    assert(refresh.next(now, false).kind == RequestKind::None);
}

int main() {
    const auto forward = motor::controlFrame(62, motor::kFullOutput);
    const auto reverse = motor::controlFrame(0, -motor::kFullOutput);
    const auto neutral = motor::controlFrame(1, 0);
    assert(forward.dlc == 8 && reverse.dlc == 8 && neutral.dlc == 8);
#if MOTOR_CONTROLLER == MOTOR_CONTROLLER_DMC60C
    assert(forward.id == 0x0206003E && reverse.id == 0x02060000);
    assert(forward.data[0] == 0 && neutral.data[0] == 15);
    assert(forward.data[3] == 0x00 && forward.data[4] == 0xFF && forward.data[5] == 0x7F);
    assert(reverse.data[3] == 0xFF && reverse.data[4] == 0x01 && reverse.data[5] == 0x80);
    for (unsigned index : {1U, 2U, 6U, 7U}) assert(forward.data[index] == 0 && reverse.data[index] == 0);
#else
#if MOTOR_CONTROLLER == MOTOR_CONTROLLER_VICTOR_SPX
    assert(forward.id == 0x010400BE && reverse.id == 0x01040080);
#else
    assert(forward.id == 0x020400BE && reverse.id == 0x02040080);
#endif
    assert(forward.data[0] == 0x00 && forward.data[1] == 0x03 && forward.data[2] == 0xFF);
    assert(reverse.data[0] == 0xFF && reverse.data[1] == 0xFC && reverse.data[2] == 0x01);
    for (unsigned index = 3; index < 8; ++index) assert(forward.data[index] == 0 && reverse.data[index] == 0);
#endif
    for (unsigned index = 1; index < 8; ++index) assert(neutral.data[index] == 0);
    assert(motor::enableFrame(true).id == 0x401BF && motor::enableFrame(true).data[0] == 1);
    const auto disabled = motor::enableFrame(false);
    assert(disabled.dlc == 8);
    for (uint8_t byte : disabled.data) assert(byte == 0);

#if MOTOR_SPEED_PERMILLE == 500
    assert(motor::outputFor(valve::Motion::Opening, true) == 511);
    assert(motor::outputFor(valve::Motion::Closing, true) == -511);
    const auto half = motor::controlFrame(1, motor::outputFor(valve::Motion::Opening, true));
    assert(half.data[0] == 0 && half.data[1] == 1 && half.data[2] == 0xFF);
#endif

    motor::Refresh refresh;
    initialize(refresh, 1000);
    refresh.set(2, 500);
    const auto drive = refresh.next(1001, true);
    assert(drive.kind == RequestKind::Control && drive.index == 2 && drive.demand == 500);
    assert(!refresh.obsolete(drive, 1001, true));
    assert(refresh.obsolete(drive, 1001, false));
    // A limit stop replaces, rather than queues behind, an unacknowledged demand.
    refresh.set(2, 0);
    assert(refresh.obsolete(drive, 1002, true));
    assert(refresh.next(1002, true).kind == RequestKind::None);
    refresh.complete(drive, 1002);
    const auto stop = refresh.next(1003, true);
    assert(stop.kind == RequestKind::Control && stop.index == 2 && stop.demand == 0);
    refresh.complete(stop, 1003);
    refresh.set(2, -500);
    assert(refresh.effective(2, 1102, true) == 0);
    assert(refresh.effective(2, 1103, true) == -500);
    const auto reversal = refresh.next(1103, true);
    assert(reversal.kind == RequestKind::Control && reversal.index == 2 && reversal.demand == -500);

    motor::Refresh periodic;
    initialize(periodic, UINT32_MAX - 5);
    assert(periodic.next(3, false).kind == RequestKind::None);
    assert(periodic.next(4, false).kind != RequestKind::None);
    assert(motor::fresh(true, 499, 0));
    assert(!motor::fresh(true, 500, 0));
    assert(!motor::fresh(false, 10, 10));
    assert(motor::fresh(true, 10, UINT32_MAX - 10));
    assert(!motor::fresh(true, 489, UINT32_MAX - 10));

    motor::Refresh enable;
    initialize(enable, 1000);
    enable.set(0, 500);
    enable.complete(enable.next(1001, true), 1001);
    if (motor::kNeedsEnable) {
        const auto request = enable.next(1002, true);
        assert(request.kind == RequestKind::Enable && request.demand == 1);
        enable.set(0, 0);
        assert(enable.obsolete(request, 1003, true));
        enable.complete(request, 1003);
        const auto neutralFirst = enable.next(1004, true);
        assert(neutralFirst.kind == RequestKind::Control && neutralFirst.demand == 0);
        enable.complete(neutralFirst, 1004);
        assert(enable.next(1005, true).kind == RequestKind::Enable);
        assert(enable.next(1005, true).demand == 0);
    }
    printf("CAN encoding and refresh tests passed (%s).\n", motor::kControllerName);
}
