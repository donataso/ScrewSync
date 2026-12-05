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
#ifndef GcodeTestUtil_h
#define GcodeTestUtil_h

#include "GcodeEval.hpp"
#include "GcodeParser.hpp"
#include <string.h>

namespace GcodeTest
{
    // Live parameters: #31-#5601 are stored.
    struct LiveParams : Gcode::Params
    {
        double storage[Gcode::CELL_COUNT];
        LiveParams()
        {
            attach(storage);
        }
    };

    // One line: parsed and evaluated. The comment data is valid until the next call.
    inline const char *evalText(const char *text, Gcode::Context &ctx, Gcode::LineValues &out)
    {
        static uint8_t mem[2048];
        static Gcode::Ast ast;
        ast.init(mem, sizeof(mem));
        const char *err = Gcode::parseLine(text, strlen(text), ast);
        if (err) {
            return err;
        }
        if (!ast.size()) {
            out.words.count = 0;
            out.assignCount = 0;
            out.comment = Gcode::Comment::None;
            return nullptr;
        }
        return Gcode::evalLine(ast.at(0), ctx, out);
    }
}

#endif
