/*
 * This file is part of the ScrewSync project.
 * Copyright (c) 2026 Donatas Olsevičius
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */
#ifndef Events_h
#define Events_h

#include <stddef.h>
#include <stdint.h>
#include <zephyr/zbus/zbus.h>

// zbus channels. Listeners run in the publisher's thread: keep them short, no blocking.
namespace Events
{
    struct Running
    {
        bool running;
    };

    struct Estop
    {
        bool estop;
    };

    // Stepper::Axis
    struct AxisArrived
    {
        uint8_t axis;
    };

    struct SettingsChanged
    {
        uint8_t unused;
    };

    constexpr size_t REFUSAL_MAX = 64;

    // A refused command from the display or a switch, without "err ".
    struct Refusal
    {
        char text[REFUSAL_MAX];
    };

    // One finished G38 move. found: the input changed before the target.
    struct ProbeResult
    {
        uint8_t axis; // Stepper::Axis
        bool found;
        int64_t posDu;   // work coordinates
        int64_t motorDu; // motor position, without backlash compensation
    };
    // "z found=1 pos=<du> motor=<du>"
    void formatProbe(const ProbeResult &r, char *out, size_t outMax);

    constexpr size_t PRINT_MAX = 128;

    // PRINT goes to the clients and the log; LOG and DEBUG only to the log.
    enum class PrintKind : uint8_t
    {
        Print,
        Log,
        Debug,
    };

    // A G-code (PRINT, ...) line, parameters filled in.
    struct Print
    {
        char text[PRINT_MAX];
        PrintKind kind;
    };

    void publish(const struct zbus_channel *chan, const void *msg);
    void publishRefusal(const char *reply);
}

ZBUS_CHAN_DECLARE(RUNNING_CHAN, ESTOP_CHAN, AXIS_ARRIVED_CHAN, SETTINGS_CHAN, REFUSAL_CHAN, PROBE_CHAN, PRINT_CHAN);

#endif
