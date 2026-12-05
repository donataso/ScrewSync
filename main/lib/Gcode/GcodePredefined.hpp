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
#ifndef GcodePredefined_h
#define GcodePredefined_h

#include "GcodeParams.hpp"

// Read-only values of the interpreter state: the predefined "_" names and
// the numbers #5021-#5029, #5400-#5413, #5420-#5428. No Zephyr dependency;
// no heap.
namespace Gcode
{
    // "M.N.m", also with a leading v and a "-..." tail, gives _vmajor = M.N and
    // _vminor = 0.m, as LinuxCNC reads its version. Anything else (a commit hash,
    // "dev") gives 0 and false.
    bool parseVersion(const char *text, double &major, double &minor);
    void setVersion(const char *text);

    // False if name is not served here. live: the value depends on the machine.
    bool stateName(const char *name, const Context &ctx, double &value, bool &live);

    // n is a read-only number.
    bool stateNumber(int32_t n, const Context &ctx, double &value, bool &live);
}

#endif
