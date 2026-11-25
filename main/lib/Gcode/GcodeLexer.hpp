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
#ifndef GcodeLexer_h
#define GcodeLexer_h

#include "GcodeAst.hpp"
#include "GcodeCore.hpp"

// Text to tokens for the parser. Spaces have no meaning and case does not
// matter, so a line is cleaned first: no spaces, lower case, each comment
// is one '(' and the last one is kept.
namespace Gcode::Lexer
{
    bool isSpace(char c);
    bool isDigit(char c);
    bool isAlpha(char c);
    char lower(char c);

    struct Prepared
    {
        char text[MAX_LINE_LEN];
        bool blockDelete;
        Comment comment;
        char message[MESSAGE_MAX + 1];
    };

    // nullptr on success, else the reason.
    const char *prepare(const char *raw, size_t len, Prepared &out);

    struct Number
    {
        double value;
        uint32_t mantissa;
        uint8_t decimals;
        bool exact;
    };

    bool readNumber(const char *&p, Number &out);

    bool readName(const char *&p, char (&out)[LABEL_MAX + 1], size_t &len);

    // An N word at the start: unsigned integer, optional .digits. False if malformed.
    bool skipLineNumber(const char *&p);
}

#endif
