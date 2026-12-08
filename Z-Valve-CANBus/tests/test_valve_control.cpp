#include <assert.h>
#include <initializer_list>
#include <stdio.h>

#include "command_topic.h"
#include "status_display.h"
#include "motor_can.h"

using valve::Command;
using valve::Control;
using valve::Limits;
using valve::Motion;
using valve::Status;

int main() {
    const Limits between{false, false};
    const Limits opened{true, false};
    const Limits closed{false, true};
    const Limits conflict{true, true};

    for (const Command command : {Command::Open, Command::Close}) {
        for (const Limits limits : {between, opened, closed, conflict}) {
            Control control;
            control.request(command, limits, 1000);
            const bool blocked = command == Command::Open ? limits.open : limits.closed;
            assert(control.motion() == (blocked ? Motion::Stopped :
                command == Command::Open ? Motion::Opening : Motion::Closing));
            if (!blocked) {
                const Limits destination = command == Command::Open ? opened : closed;
                control.update(destination, 1001);
                assert(control.motion() == Motion::Stopped);
                control.update(between, 2000);
                assert(control.motion() == Motion::Stopped);
            }
        }
    }

    Control reversing;
    reversing.request(Command::Open, between, 1000);
    reversing.request(Command::Close, between, 1010);
    assert(reversing.motion() == Motion::Stopped);
    assert(reversing.status(between) == Status::Unknown);
    reversing.request(Command::Close, between, 1109);
    assert(reversing.motion() == Motion::Stopped);
    reversing.update(between, 1110);
    assert(reversing.motion() == Motion::Closing);
    reversing.request(Command::Close, between, 1200);
    reversing.update(between, 121109);
    assert(reversing.motion() == Motion::Closing);
    reversing.update(between, 121110);
    assert(reversing.motion() == Motion::Stopped);
    reversing.update(between, 200000);
    assert(reversing.motion() == Motion::Stopped);

    Control conflictDuringReversal;
    conflictDuringReversal.request(Command::Open, between, 1000);
    conflictDuringReversal.request(Command::Close, between, 1010);
    conflictDuringReversal.update(conflict, 1050);
    assert(conflictDuringReversal.status(conflict) == Status::Error);
    conflictDuringReversal.update(between, 1200);
    assert(conflictDuringReversal.motion() == Motion::Stopped);

    Control rollover;
    rollover.request(Command::Open, between, UINT32_MAX - 50);
    rollover.request(Command::Close, between, UINT32_MAX - 10);
    rollover.update(between, 88);
    assert(rollover.motion() == Motion::Stopped);
    rollover.update(between, 89);
    assert(rollover.motion() == Motion::Closing);
    rollover.update(between, 120089);
    assert(rollover.motion() == Motion::Stopped);

    Control independent[4];
    independent[0].request(Command::Open, between, 1000);
    independent[1].request(Command::Close, between, 1000);
    independent[0].update(opened, 1010);
    assert(independent[0].motion() == Motion::Stopped);
    assert(independent[1].motion() == Motion::Closing);
    assert(independent[2].motion() == Motion::Stopped);
    assert(independent[3].motion() == Motion::Stopped);
    assert(independent[1].status(opened) == Status::Open);
    assert(independent[1].status(closed) == Status::Closed);
    assert(independent[1].status(between) == Status::Closing);
    assert(strcmp(valve::statusName(Status::Error), "error") == 0);
    assert(strcmp(valve::statusName(Status::Unknown), "unknown") == 0);

    const uint8_t displayIp[] = {192, 168, 10, 255};
    const valve::Status displayMotors[] = {
        Status::Open, Status::Closed, Status::Error, Status::Closing};
    char displayLines[status_display::kLineCount][status_display::kLineBufferSize]{};
    status_display::formatLines(true, true, displayIp, displayMotors, displayLines);
    assert(strcmp(displayLines[0], "192.168.10.255") == 0);
    assert(strcmp(displayLines[1], "MQTT Up") == 0);
    assert(strcmp(displayLines[2], "M1:Opn M2:Clsd") == 0);
    assert(strcmp(displayLines[3], "M3:ERR M4:Mov") == 0);
    status_display::formatLines(false, true, displayIp, displayMotors, displayLines);
    assert(strcmp(displayLines[0], "Down") == 0);
    assert(strcmp(displayLines[1], "MQTT Down") == 0);

    const valve::Status shiftMotors[] = {
        Status::Open, Status::Open, Status::Open, Status::Open};
    status_display::formatLines(false, false, displayIp, shiftMotors, displayLines);
    unsigned displayOffset = 0;
    for (const unsigned expected : {0U, 8U, 16U, 0U}) {
        const int offset = status_display::fitHorizontalOffset(displayLines, displayOffset);
        assert(offset == static_cast<int>(expected));
        displayOffset = static_cast<unsigned>(offset) + status_display::kCharacterAdvance;
    }

    // A longer address must reset a shift that fitted the previous rows.
    const uint8_t longestIp[] = {255, 255, 255, 255};
    status_display::formatLines(true, true, longestIp, displayMotors, displayLines);
    assert(status_display::fitHorizontalOffset(displayLines, 16) == 0);
    assert(status_display::fitHorizontalOffset(displayLines, 8) == 0);
    assert(strcmp(displayLines[0], "255.255.255.255") == 0);
    status_display::formatLines(false, false, longestIp, shiftMotors, displayLines);
    assert(status_display::fitHorizontalOffset(displayLines, 8) == 8);
    assert(status_display::fitHorizontalOffset(displayLines, 24) == 0);

    status_display::formatLines(false, false, longestIp, displayMotors, displayLines);
    assert(status_display::fitHorizontalOffset(displayLines, 8) == 8);
    assert(status_display::fitHorizontalOffset(displayLines, 16) == 0);

    strcpy(displayLines[3], "1234567890123456");
    assert(status_display::fitHorizontalOffset(displayLines, 0) == -ENOSPC);

    for (const char *payload : {"open", "on", "close", "off", "OPEN", "on\n", "", "openx"}) {
        const Command expected = strcmp(payload, "open") == 0 || strcmp(payload, "on") == 0
            ? Command::Open : strcmp(payload, "close") == 0 || strcmp(payload, "off") == 0
            ? Command::Close : Command::Invalid;
        assert(valve::parseCommand(reinterpret_cast<const uint8_t *>(payload),
                                   strlen(payload)) == expected);
    }
    const uint8_t embeddedNull[] = {'o', 'n', 0};
    assert(valve::parseCommand(embeddedNull, sizeof(embeddedNull)) == Command::Invalid);
    const uint8_t notTerminated[] = {'o', 'p', 'e', 'n'};
    assert(valve::parseCommand(notTerminated, sizeof(notTerminated)) == Command::Open);
    // The wildcard subscription also receives our own retained availability message.
    for (const char *topic : {"heater-valves/availability", "heater-valves/valve1/state",
                              "heater-valves/valve0", "heater-valves/valve5",
                              "heater-valves/valve10", "heater-valves/valve1/setx",
                              "other/valve1", "heater-valves/valve1/SET", ""}) {
        assert(valve::commandValve(reinterpret_cast<const uint8_t *>(topic),
                                   strlen(topic), "heater-valves") == -1);
    }
    for (unsigned index = 0; index < 4; ++index) {
        char topic[64];
        snprintf(topic, sizeof(topic), "heater-valves/valve%u", index + 1);
        assert(valve::commandValve(reinterpret_cast<const uint8_t *>(topic),
                                   strlen(topic), "heater-valves") == static_cast<int>(index));
        strcat(topic, "/set");
        assert(valve::commandValve(reinterpret_cast<const uint8_t *>(topic),
                                   strlen(topic), "heater-valves") == static_cast<int>(index));
    }

    for (const bool clockwise : {false, true}) {
        assert(motor::outputFor(Motion::Stopped, clockwise) == 0);
        const int32_t opening = motor::outputFor(Motion::Opening, clockwise);
        const int32_t closing = motor::outputFor(Motion::Closing, clockwise);
        assert(opening == -closing);
        assert(clockwise ? opening > 0 : opening < 0);
    }
    printf("Valve behavior tests passed (%s).\n", motor::kControllerName);
}
