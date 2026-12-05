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
#include "PendantLayers.hpp"

namespace PendantLayers
{
    void Router::route(size_t button, uint8_t edges, bool held, bool layer2, Post (&out)[COUNT])
    {
        out[0] = {};
        out[1] = {};
        if (button >= PendantLink::MAX_BUTTONS || edges == 0) {
            return;
        }
        uint8_t active = layer2 ? 1 : 0;
        bool heldBefore = held != ((edges & 1) != 0);
        uint8_t &lock = locks[button];
        if (heldBefore && lock != active) {
            out[lock] = {true, 1, false};
            edges--;
        }
        if (edges > 0) {
            out[active] = {true, edges, held};
            lock = active;
        }
    }

    void Router::reset()
    {
        for (uint8_t &lock : locks) {
            lock = 0;
        }
    }
}
