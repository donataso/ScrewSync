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
#ifndef RapidDial_h
#define RapidDial_h

#include "GcodeCore.hpp"
#include <stddef.h>
#include <stdint.h>

// Rapid speed encoder: one jog speed for both axes, in machine units per minute.
// Pure logic, no Zephyr calls.
namespace RapidDial
{
    constexpr int32_t EDGES_PER_DETENT = 4;
    constexpr int32_t STEP_DU_PER_MIN = 10 * Gcode::DU_PER_MM;
    constexpr int32_t MIN_DU_PER_MIN = 10 * Gcode::DU_PER_MM;
    // A speed set elsewhere is rounded to this first.
    constexpr int32_t ROUND_DU_PER_MIN = Gcode::DU_PER_MM;
    constexpr uint32_t RATE_WINDOW_MS = 100;
    // Detents per second.
    constexpr int32_t MEDIUM_RATE = 5;
    constexpr int32_t FAST_RATE = 20;
    constexpr int32_t MEDIUM_MULTIPLIER = 10;
    constexpr int32_t FAST_MULTIPLIER = 100;
    constexpr size_t HISTORY = 16;

    // 0 = no override, the same as maxDuPerMin.
    int32_t nextSpeed(int32_t speedDuPerMin, int32_t detents, int32_t multiplier, int32_t maxDuPerMin);

    class Dial
    {
    public:
        // The new speed (0 = no override), from the current one.
        int32_t turn(int32_t edges, uint32_t nowMs, int32_t speedDuPerMin, int32_t maxDuPerMin);
        // Step multiplier from the detent rate: over the window, or since the previous turn if that is longer.
        int32_t multiplier(int32_t detents, uint32_t nowMs);

    private:
        struct Turn
        {
            uint32_t ms;
            int32_t detents;
        };

        // Edges since the last detent, under one detent either way.
        int32_t partialEdges = 0;
        Turn history[HISTORY] = {};
        size_t historyCount = 0;
        size_t historyHead = 0;
    };
}

#endif
