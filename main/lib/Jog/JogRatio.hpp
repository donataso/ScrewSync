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
#ifndef JogRatio_h
#define JogRatio_h

#include <stdint.h>

namespace Jog
{
    // Handwheel counts per encoder pulse.
    constexpr int COUNTS_PER_PULSE = 2;

    // Whole steps for a count change; the fraction stays in remainder.
    int64_t jogSteps(int64_t countDelta, int32_t motorSteps, float handwheelPpr, double travelDu,
                     int32_t screwPitchDu, double &remainder);

    // Longest time one handwheel move is spread over.
    constexpr uint32_t SMOOTH_MAX_MS = 150;

    // Spreads each handwheel move over the time since the previous one, so a slow turn moves evenly.
    class Smoother
    {
    public:
        void add(int64_t steps, uint32_t nowMs);
        // Steps due by nowMs.
        int64_t take(uint32_t nowMs);
        int64_t pending() const
        {
            return pendingSteps;
        }

    private:
        int64_t pendingSteps = 0;
        double stepsPerMs = 0;
        double carry = 0;
        uint32_t lastAddMs = 0;
        uint32_t lastTakeMs = 0;
    };
}

#endif
