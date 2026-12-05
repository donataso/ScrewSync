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
#ifndef Command_h
#define Command_h

#include <stddef.h>

namespace Command
{
    constexpr size_t MAX_REPLY_LEN = 768;

    void apply(const char *line, char *out, size_t outMax);
    // "settings" or "settings get": the reply can be longer than MAX_REPLY_LEN.
    bool isSettingsQuery(const char *line);
}

#endif
