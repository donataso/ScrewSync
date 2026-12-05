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
#ifndef PendantLayers_h
#define PendantLayers_h

#include "PendantLink.hpp"
#include <stddef.h>
#include <stdint.h>

// Each pendant button has a switch per layer. A press goes to the layer active
// at that frame, and the release to the layer of its press. The other switch
// stays released. Pure logic, no Zephyr calls.
namespace PendantLayers
{
    constexpr size_t COUNT = 2;

    struct Post
    {
        bool due = false;
        uint8_t edges = 0;
        // The level after the edges.
        bool held = false;
    };

    class Router
    {
    public:
        // Edges since the last frame and the level after them.
        void route(size_t button, uint8_t edges, bool held, bool layer2, Post (&out)[COUNT]);
        // The layer whose switch follows the button's level.
        size_t layer(size_t button) const
        {
            return locks[button];
        }
        void reset();

    private:
        uint8_t locks[PendantLink::MAX_BUTTONS] = {};
    };
}

#endif
