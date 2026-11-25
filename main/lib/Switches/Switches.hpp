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

// Switch inputs of the pin map. Each press runs the function's action
// through the command dispatcher, the same as a display command. Jog
// buttons tap, hold and release like the display's. A mist switch toggles
// the mist output at once. Also runs the jog step and feed override encoders.
namespace Switches
{
    // Call after Pins::begin() and the modules that the commands use.
    void begin();
}

#endif
