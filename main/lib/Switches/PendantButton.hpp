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
#ifndef PendantButton_h
#define PendantButton_h

#include <stdint.h>

// A pendant button as a switch: the link posts its edges and level, the
// switch thread takes them as presses and releases in order. No locking:
// the caller serializes.
struct PendantButton
{
    static constexpr uint8_t MAX_PENDING_EDGES = 32;

    enum class Step : uint8_t
    {
        None,
        Press,
        Release,
        // The level changed without an edge (a new baseline, a lost link): no action.
        Adopt,
    };

    // The level the switch thread has applied.
    bool level = false;
    uint8_t pendingEdges = 0;
    // The pendant's level before and after the pending edges.
    bool from = false;
    bool held = false;

    void post(uint8_t edges, bool nowHeld)
    {
        if (pendingEdges == 0) {
            from = held;
        }
        unsigned total = (unsigned)pendingEdges + edges;
        pendingEdges = total < MAX_PENDING_EDGES ? (uint8_t)total : MAX_PENDING_EDGES;
        held = nowHeld;
    }

    Step next()
    {
        if (pendingEdges > 0 && level != from) {
            level = from;
            return Step::Adopt;
        }
        if (pendingEdges > 0) {
            pendingEdges--;
            level = !level;
            from = level;
            return level ? Step::Press : Step::Release;
        }
        if (level != held) {
            level = from = held;
            return Step::Adopt;
        }
        return Step::None;
    }
};

#endif
