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
    int64_t jogSteps(int64_t countDelta, int32_t motorSteps, float handwheelPpr, int32_t travelDu,
                     int32_t screwPitchDu, double &remainder);
}

#endif
