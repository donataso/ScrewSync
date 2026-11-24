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
#include "GcodeParser.hpp"
#include "GcodeCore.hpp"
#include "GcodeLexer.hpp"
#include "GcodeParserInternal.hpp"

namespace
{
    using namespace Gcode;
    using namespace Gcode::Lexer;

    struct OwordName
    {
        const char *text;
        Node kind;
    };

    const OwordName OWORDS[] = {
        {"sub", Node::Sub},
        {"endsub", Node::Endsub},
        {"call", Node::Call},
        {"if", Node::If},
        {"else", Node::Else},
        {"endif", Node::Endif},
        {"while", Node::While},
        {"endwhile", Node::Endwhile},
        {"repeat", Node::Repeat},
        {"endrepeat", Node::Endrepeat},
    };

    uint32_t beginStmt(Emitter &e, Node kind, uint32_t line)
    {
        uint32_t start = e.pos();
        e.put8((uint8_t)kind);
        e.put16(0);
        e.put32(line);
        return start;
    }

    void endStmt(Emitter &e, uint32_t start)
    {
        uint16_t size = (uint16_t)(e.pos() - start);
        e.patch(start + 1, &size, sizeof(size));
    }

    const char *owordHead(const char *&p, Node &kind, char (&label)[LABEL_MAX + 1], size_t &labelLen)
    {
        p++;
        if (*p == '<') {
            if (!readName(p, label, labelLen)) {
                return "bad O-word";
            }
        } else {
            labelLen = 0;
            while (isDigit(*p)) {
                if (labelLen >= LABEL_MAX) {
                    return "bad O-word";
                }
                label[labelLen++] = *p++;
            }
            if (!labelLen) {
                return "bad O-word";
            }
            label[labelLen] = '\0';
        }
        const char *start = p;
        while (isAlpha(*p)) {
            p++;
        }
        size_t len = (size_t)(p - start);
        for (const OwordName &o : OWORDS) {
            if (strlen(o.text) == len && !strncmp(start, o.text, len)) {
                kind = o.kind;
                return nullptr;
            }
        }
        return "unsupported O-word";
    }

    const char *oword(Emitter &e, Resolver *resolver, const char *p, uint32_t line)
    {
        Node kind;
        char label[LABEL_MAX + 1];
        size_t labelLen;
        const char *err = owordHead(p, kind, label, labelLen);
        if (err) {
            return err;
        }
        uint32_t node = beginStmt(e, kind, line);
        e.put8((uint8_t)labelLen);
        e.put(label, labelLen + 1);
        uint32_t fields = e.pos();
        switch (kind) {
        case Node::Sub:
            e.put32(NO_LINK);
            e.put32(NO_LINK);
            break;
        case Node::Call:
            e.put8(0);
            break;
        case Node::Endsub:
        case Node::Endif:
        case Node::Line:
            break;
        default:
            e.put32(NO_LINK);
            break;
        }
        bool oneArg = kind == Node::If || kind == Node::While || kind == Node::Repeat;
        size_t count = 0;
        while (*p == '[') {
            if (kind != Node::Call && !oneArg) {
                return "unexpected O-word value";
            }
            if (count >= (oneArg ? 1 : LOCAL_COUNT)) {
                return "too many arguments";
            }
            err = compileOperand(e, p, 0);
            if (err) {
                return err;
            }
            count++;
        }
        if (*p) {
            return "malformed O-word";
        }
        if (oneArg && count != 1) {
            return "O-word needs a value";
        }
        if (kind == Node::Call) {
            uint8_t argc = (uint8_t)count;
            e.patch(fields, &argc, sizeof(argc));
        }
        endStmt(e, node);
        if (e.full() || !resolver) {
            return nullptr;
        }
        return resolver->add(kind, node, line);
    }

    void compilePrint(Emitter &e, const char *message)
    {
        char text[MESSAGE_MAX + 1];
        size_t textLen = 0;
        auto flush = [&]() {
            if (textLen) {
                e.put8(Piece::TEXT);
                e.put8((uint8_t)textLen);
                e.put(text, textLen);
                textLen = 0;
            }
        };
        for (const char *p = message; *p;) {
            if (*p != '#') {
                text[textLen++] = *p++;
                continue;
            }
            char ref[LABEL_MAX + 3];
            size_t len = 0;
            const char *s = p + 1;
            bool isName = *s == '<';
            if (isName) {
                while (*s && *s != '>' && len + 2 < sizeof(ref)) {
                    if (!isSpace(*s)) {
                        ref[len++] = lower(*s);
                    }
                    s++;
                }
                if (*s == '>') {
                    ref[len++] = *s++;
                }
            } else {
                while (isDigit(*s) && len + 1 < sizeof(ref)) {
                    ref[len++] = *s++;
                }
            }
            ref[len] = '\0';
            const char *r = ref;
            char name[LABEL_MAX + 1];
            size_t nameLen = 0;
            double number = 0;
            bool valid = len > 0;
            if (valid && isName) {
                valid = readName(r, name, nameLen) && !*r;
            } else if (valid) {
                for (; *r; r++) {
                    number = number * 10 + (*r - '0');
                }
                valid = number >= 1 && number <= 1e9;
            }
            if (!valid) {
                text[textLen++] = *p++;
                continue;
            }
            flush();
            if (isName) {
                e.put8(Piece::NAME);
                e.put8((uint8_t)nameLen);
                e.put(name, nameLen + 1);
            } else {
                e.put8(Piece::NUMBER);
                e.put32((uint32_t)number);
            }
            p = s;
        }
        flush();
        e.put8(Piece::END);
    }

    const char *lineStmt(Emitter &e, const Prepared &prepared, const char *p, uint32_t line)
    {
        uint32_t start = beginStmt(e, Node::Line, line);
        e.put8(0);
        e.put8((uint8_t)prepared.comment);
        uint8_t count = 0;
        size_t words = 0;
        size_t assigns = 0;
        while (*p) {
            char c = *p;
            uint32_t item = e.pos();
            const char *err;
            if (c == '#') {
                if (assigns >= ASSIGN_MAX) {
                    return "too many parameters";
                }
                assigns++;
                p++;
                e.put8(ASSIGN_TAG);
                err = compileTarget(e, p);
                if (err) {
                    return err;
                }
                if (*p != '=') {
                    return "malformed parameter";
                }
                p++;
                err = compileOperand(e, p, 0);
            } else {
                if (!isAlpha(c)) {
                    return "malformed word";
                }
                if (c == 'o') {
                    return "O-word not first";
                }
                p++;
                err = compileOperand(e, p, (uint8_t)(c - 'a'));
                if (!err && c == 'n') {
                    if ((e.at(item)[0] >> 5) <= Code::PUSH_DOUBLE) {
                        e.truncate(item);
                    } else {
                        count++;
                    }
                    continue;
                }
                if (!err && words++ >= MAX_WORDS) {
                    return "too many words";
                }
            }
            if (err) {
                return err;
            }
            count++;
        }
        if (!count && prepared.comment == Comment::None) {
            e.truncate(start);
            return nullptr;
        }
        e.patch(start + HEAD_SIZE, &count, sizeof(count));
        if (prepared.comment == Comment::Print) {
            compilePrint(e, prepared.message);
        } else if (prepared.comment != Comment::None) {
            size_t len = strlen(prepared.message);
            e.put8((uint8_t)len);
            e.put(prepared.message, len + 1);
        }
        endStmt(e, start);
        return nullptr;
    }

    const char *statement(Emitter &e, Resolver *resolver, const char *raw, size_t len, uint32_t line)
    {
        Prepared prepared;
        if (!prepare(raw, len, prepared)) {
            return "line too long";
        }
        const char *p = skipLineNumber(prepared.text);
        const char *err = *p == 'o' ? oword(e, resolver, p, line) : lineStmt(e, prepared, p, line);
        return e.full() ? TOO_COMPLEX : err;
    }
}

namespace Gcode
{
    const char *parse(const char *text, size_t len, Ast &ast, uint32_t &line)
    {
        ast.clear();
        Emitter e(ast);
        Resolver resolver(ast);
        line = 0;
        size_t pos = 0;
        while (pos < len) {
            line++;
            size_t end = pos;
            while (end < len && text[end] != '\n') {
                end++;
            }
            size_t n = end - pos;
            if (n && text[pos + n - 1] == '\r') {
                n--;
            }
            if (n >= MAX_LINE_LEN) {
                return "line too long";
            }
            const char *err = statement(e, &resolver, text + pos, n, line);
            if (err) {
                return err;
            }
            pos = end < len ? end + 1 : end;
        }
        return resolver.finish(line);
    }

    const char *parseLine(const char *text, size_t len, Ast &ast)
    {
        ast.clear();
        Emitter e(ast);
        return statement(e, nullptr, text, len, 1);
    }

    bool routineLabel(const char *name, size_t len, char (&label)[LABEL_MAX + 1])
    {
        size_t n = 0;
        for (size_t i = 0; i < len; i++) {
            if (isSpace(name[i])) {
                continue;
            }
            if (n >= LABEL_MAX || name[i] == '<' || name[i] == '>') {
                return false;
            }
            label[n++] = lower(name[i]);
        }
        label[n] = '\0';
        return n > 0;
    }
}
