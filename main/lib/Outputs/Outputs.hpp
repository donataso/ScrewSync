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
#ifndef Outputs_h
#define Outputs_h

#include "PinMap.hpp"

// Output functions of the pin map.
namespace Outputs
{
    // Call after Pins::begin().
    void begin();

    bool commanded(PinMap::Fn fn);

    // True if a Mist output pin is assigned.
    bool hasMist();
    bool mist();
    // nullptr, or the refusal. With no Mist pin they do nothing.
    const char *setMist(bool on);
    const char *toggleMist();
}

#endif
