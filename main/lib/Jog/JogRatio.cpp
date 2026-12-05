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
#include "JogRatio.hpp"
#include <math.h>
#include <stdlib.h>

namespace Jog
{
    int64_t jogSteps(int64_t countDelta, int32_t motorSteps, float handwheelPpr, double travelDu,
                     int32_t screwPitchDu, double &remainder)
    {
        double stepsPerCount = (double)motorSteps * travelDu / ((double)screwPitchDu * COUNTS_PER_PULSE * (double)handwheelPpr);
        double exact = (double)countDelta * stepsPerCount + remainder;
        double whole = round(exact);
        remainder = exact - whole;
        return (int64_t)whole;
    }

    void Smoother::add(int64_t steps, uint32_t nowMs)
    {
        uint32_t windowMs = nowMs - lastAddMs;
        windowMs = windowMs < 1 ? 1 : (windowMs > SMOOTH_MAX_MS ? SMOOTH_MAX_MS : windowMs);
        lastAddMs = nowMs;
        if (pendingSteps == 0) {
            lastTakeMs = nowMs;
            carry = 0;
        }
        pendingSteps += steps;
        stepsPerMs = (double)llabs(pendingSteps) / windowMs;
    }

    int64_t Smoother::take(uint32_t nowMs)
    {
        uint32_t elapsedMs = nowMs - lastTakeMs;
        lastTakeMs = nowMs;
        if (pendingSteps == 0) {
            return 0;
        }
        double due = stepsPerMs * elapsedMs + carry;
        int64_t left = llabs(pendingSteps);
        int64_t n = (int64_t)due < left ? (int64_t)due : left;
        carry = n == left ? 0 : due - (double)n;
        if (pendingSteps < 0) {
            n = -n;
        }
        pendingSteps -= n;
        return n;
    }
}
