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
#ifndef GcodeEval_h
#define GcodeEval_h

#include "GcodeAst.hpp"
#include "GcodeCore.hpp"
#include "GcodeParams.hpp"

// Values of the statements of an Ast. A value is computed only when its
// statement runs. No Zephyr dependency; no heap.
namespace Gcode
{
    struct Assignment
    {
        int32_t number;
        const char *name;
        double value;
    };

    struct LineValues
    {
        Words words;
        Assignment assigns[ASSIGN_MAX];
        size_t assignCount;
        Comment comment;
        const uint8_t *commentData;

        const char *message() const
        {
            return (const char *)commentData + 1;
        }
    };

    // nullptr on success, else the reason. A value that is not known in a
    // dry run sets ctx.unknown.
    const char *evalLine(const Stmt &stmt, Context &ctx, LineValues &out);

    const char *evalOperand(const uint8_t *&p, Context &ctx, double &out);

    // The label text of a number, read as LinuxCNC reads an integer (0.0001
    // tolerance). False if it is not one.
    bool integerLabel(double value, char (&out)[LABEL_MAX + 1]);

    // The stored offsets of work systems (#5221+): into the interpreter, and one
    // SetOffset step for each system written. Before the words of the line.
    const char *applyOffsetAssigns(const LineValues &line, Context &ctx, StepSink &sink, uint32_t lineNo);

    // The other assignments; a dry run that cannot keep a value sets ctx.unknown.
    const char *applyAssigns(const LineValues &line, Context &ctx);

    // PRINT, DEBUG, LOG and ABORT: the text with the parameters in. A DEBUG
    // that #5599 does not turn on gives shown false.
    const char *expandComment(const LineValues &line, Context &ctx, char *out, size_t outMax, bool &shown);

    PrintKind printKind(Comment comment);
}

#endif
