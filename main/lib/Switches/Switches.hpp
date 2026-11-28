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
#ifndef Switches_h
#define Switches_h

#include "PinMap.hpp"
#include <stddef.h>
#include <stdint.h>

// Switch inputs of the pin map and the pendant buttons. Each press runs the
// function's action through the command dispatcher, the same as a display
// command. Jog buttons tap, hold and release like the display's. A mist
// switch toggles the mist output at once. Also runs the jog step and feed
// override encoders.
namespace Switches
{
    constexpr size_t MAX_PENDANT_BUTTONS = 32;

    // Call after Pins::begin() and the modules that the commands use.
    void begin();

    // Pendant button i runs fns[i] (PinMap::Fn::Count: nothing). A held button is released first.
    void mapPendantButtons(const PinMap::Fn *fns, size_t count);
    // Edges since the last post, and the level after them.
    void postPendantButton(size_t i, uint8_t edges, bool held);
    // A new baseline: the level changes with no action.
    void baselinePendantButton(size_t i, bool held);
    void releasePendantButtons();

    // The pendant feeds these dials; they run from now on.
    void enableDials(bool jogStep, bool feedOverride);
}

#endif
