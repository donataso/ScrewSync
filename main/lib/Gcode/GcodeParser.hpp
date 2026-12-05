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
#ifndef GcodeParser_h
#define GcodeParser_h

#include "GcodeAst.hpp"
#include <stddef.h>
#include <stdint.h>

// LinuxCNC NGC text to an Ast: parameters, [...] expressions, O-words and
// (MSG,...)/(ABORT,...)/(PRINT,...) comments. All syntax errors come from
// here, and O-words are matched and linked. No Zephyr dependency; no heap.
namespace Gcode
{
    // blockDelete: a line that starts with '/' is skipped; else it runs as if the '/' were not there.
    const char *parse(const char *text, size_t len, Ast &ast, uint32_t &line, bool endRequired, bool blockDelete);

    // One line as it is, for MDI: its O-words are not matched. A line that starts with '/' is an error.
    const char *parseLine(const char *text, size_t len, Ast &ast);

    // A program name as an O-word label: lower case, no spaces.
    bool routineLabel(const char *name, size_t len, char (&label)[LABEL_MAX + 1]);
}

#endif
