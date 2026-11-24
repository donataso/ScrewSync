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
#include "GcodeLexer.hpp"

namespace
{
    using namespace Gcode;
    using namespace Gcode::Lexer;

    bool startsWith(const char *s, const char *prefix)
    {
        for (; *prefix; s++, prefix++) {
            if (lower(*s) != *prefix) {
                return false;
            }
        }
        return true;
    }

    void takeComment(const char *c, size_t len, Prepared &out)
    {
        while (len && isSpace(*c)) {
            c++;
            len--;
        }
        Comment kind = Comment::None;
        size_t skip = 0;
        if (len >= 4 && startsWith(c, "msg,")) {
            kind = Comment::Msg;
            skip = 4;
        } else if (len >= 6 && startsWith(c, "abort,")) {
            kind = Comment::Abort;
            skip = 6;
        } else if (len >= 6 && startsWith(c, "print,")) {
            kind = Comment::Print;
            skip = 6;
        }
        if (kind == Comment::None || out.comment != Comment::None) {
            return;
        }
        c += skip;
        len -= skip;
        while (len && isSpace(*c)) {
            c++;
            len--;
        }
        while (len && isSpace(c[len - 1])) {
            len--;
        }
        if (len > MESSAGE_MAX) {
            len = MESSAGE_MAX;
        }
        memcpy(out.message, c, len);
        out.message[len] = '\0';
        out.comment = kind;
    }
}

namespace Gcode::Lexer
{
    bool isSpace(char c)
    {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    }

    bool isDigit(char c)
    {
        return c >= '0' && c <= '9';
    }

    bool isAlpha(char c)
    {
        return c >= 'a' && c <= 'z';
    }

    char lower(char c)
    {
        return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
    }

    bool prepare(const char *raw, size_t len, Prepared &out)
    {
        out.comment = Comment::None;
        out.message[0] = '\0';
        size_t n = 0;
        const char *commentStart = nullptr;
        for (size_t i = 0;; i++) {
            char c = i < len ? raw[i] : '\0';
            if (commentStart) {
                if (!c || c == ')') {
                    takeComment(commentStart, (size_t)(raw + i - commentStart), out);
                    commentStart = nullptr;
                }
                if (!c) {
                    break;
                }
                continue;
            }
            if (!c || c == ';') {
                break;
            }
            if (c == '(') {
                commentStart = raw + i + 1;
                continue;
            }
            if (isSpace(c)) {
                continue;
            }
            if (n + 1 >= sizeof(out.text)) {
                return false;
            }
            out.text[n++] = lower(c);
        }
        out.text[n] = '\0';
        if (out.text[0] == '%' && out.text[1] == '\0') {
            out.text[0] = '\0';
        }
        return true;
    }

    bool readNumber(const char *&p, Number &out)
    {
        const char *s = p;
        double intPart = 0;
        double frac = 0;
        double scale = 1;
        uint64_t mantissa = 0;
        size_t digits = 0;
        uint8_t decimals = 0;
        while (isDigit(*s)) {
            intPart = intPart * 10 + (*s - '0');
            mantissa = mantissa * 10 + (uint64_t)(*s - '0');
            digits++;
            s++;
        }
        if (*s == '.') {
            s++;
            while (isDigit(*s)) {
                scale *= 10;
                frac = frac * 10 + (*s - '0');
                mantissa = mantissa * 10 + (uint64_t)(*s - '0');
                digits++;
                decimals++;
                s++;
            }
        }
        if (!digits) {
            return false;
        }
        out.value = intPart + frac / scale;
        out.exact = digits <= 9;
        out.mantissa = out.exact ? (uint32_t)mantissa : 0;
        out.decimals = decimals;
        p = s;
        return true;
    }

    bool readName(const char *&p, char (&out)[LABEL_MAX + 1], size_t &len)
    {
        if (*p != '<') {
            return false;
        }
        const char *s = p + 1;
        size_t n = 0;
        while (*s && *s != '>') {
            if (n >= LABEL_MAX) {
                return false;
            }
            out[n++] = *s++;
        }
        if (*s != '>' || n == 0) {
            return false;
        }
        out[n] = '\0';
        len = n;
        p = s + 1;
        return true;
    }

    const char *skipLineNumber(const char *p)
    {
        if (*p == 'n') {
            const char *s = p + 1;
            Number number;
            if (readNumber(s, number)) {
                return s;
            }
        }
        return p;
    }
}
