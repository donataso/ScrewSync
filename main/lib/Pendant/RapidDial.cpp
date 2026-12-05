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
#include "RapidDial.hpp"
#include <stdlib.h>

namespace RapidDial
{
    int32_t nextSpeed(int32_t speedDuPerMin, int32_t detents, int32_t multiplier, int32_t maxDuPerMin)
    {
        int64_t rounded = ((int64_t)speedDuPerMin + ROUND_DU_PER_MIN / 2) / ROUND_DU_PER_MIN * ROUND_DU_PER_MIN;
        int64_t base = speedDuPerMin <= 0 || rounded > maxDuPerMin ? maxDuPerMin : rounded;
        int64_t next = base + (int64_t)detents * multiplier * STEP_DU_PER_MIN;
        if (next >= maxDuPerMin) {
            return 0;
        }
        int64_t floor = MIN_DU_PER_MIN < maxDuPerMin ? MIN_DU_PER_MIN : maxDuPerMin;
        return (int32_t)(next < floor ? floor : next);
    }

    int32_t Dial::multiplier(int32_t detents, uint32_t nowMs)
    {
        int32_t count = abs(detents);
        if (historyCount == 0) {
            return 1;
        }
        const Turn &previous = history[(historyHead + HISTORY - 1) % HISTORY];
        uint32_t spanMs = nowMs - previous.ms > RATE_WINDOW_MS ? nowMs - previous.ms : RATE_WINDOW_MS;
        for (size_t i = 0; i < historyCount; i++) {
            const Turn &t = history[(historyHead + HISTORY - 1 - i) % HISTORY];
            if (nowMs - t.ms >= spanMs) {
                break;
            }
            count += t.detents;
        }
        int64_t countMs = (int64_t)count * 1000;
        if (countMs < (int64_t)MEDIUM_RATE * spanMs) {
            return 1;
        }
        return countMs < (int64_t)FAST_RATE * spanMs ? MEDIUM_MULTIPLIER : FAST_MULTIPLIER;
    }

    int32_t Dial::turn(int32_t edges, uint32_t nowMs, int32_t speedDuPerMin, int32_t maxDuPerMin)
    {
        partialEdges += edges;
        int32_t detents = partialEdges / EDGES_PER_DETENT;
        partialEdges -= detents * EDGES_PER_DETENT;
        if (detents == 0) {
            return speedDuPerMin;
        }
        int32_t step = multiplier(detents, nowMs);
        history[historyHead] = {nowMs, abs(detents)};
        historyHead = (historyHead + 1) % HISTORY;
        historyCount += historyCount < HISTORY;
        return nextSpeed(speedDuPerMin, detents, step, maxDuPerMin);
    }
}
