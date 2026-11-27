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
#include "GcodeEval.hpp"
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
        {"elseif", Node::Elseif},
        {"do", Node::Do},
        {"break", Node::Break},
        {"continue", Node::Continue},
        {"return", Node::Return},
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

    const char *owordLabel(const char *&p, char (&label)[LABEL_MAX + 1], size_t &labelLen, bool &indirect)
    {
        p++;
        indirect = *p == '[' || *p == '#';
        labelLen = 0;
        label[0] = '\0';
        if (indirect) {
            return nullptr;
        }
        if (*p == '<') {
            return readName(p, label, labelLen) ? nullptr : "bad O-word";
        }
        bool negative = *p == '-';
        p += *p == '-' || *p == '+';
        Number number;
        if (!readNumber(p, number)) {
            return "bad O-word";
        }
        if (!integerLabel(negative ? -number.value : number.value, label)) {
            return "bad label";
        }
        labelLen = strlen(label);
        return nullptr;
    }

    const char *owordKeyword(const char *&p, Node &kind)
    {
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
        Node kind = Node::Call;
        char label[LABEL_MAX + 1];
        size_t labelLen;
        bool indirect;
        const char *err = owordLabel(p, label, labelLen, indirect);
        if (!err && !indirect) {
            err = owordKeyword(p, kind);
        }
        if (err) {
            return err;
        }
        if (kind == Node::While && resolver && resolver->closesDo(label)) {
            kind = Node::DoWhile;
        }
        uint32_t node = beginStmt(e, kind, line);
        e.put8((uint8_t)labelLen);
        e.put(label, labelLen + 1);
        uint32_t fields = e.pos();
        switch (kind) {
        case Node::Sub:
            e.put32(NO_LINK);
            e.put32(NO_LINK);
            e.put32(NO_LINK);
            e.put8(0);
            break;
        case Node::Endsub:
        case Node::Return:
            e.put32(NO_LINK);
            e.put8(0);
            break;
        case Node::Call:
            e.put8(0);
            e.put8(indirect);
            break;
        case Node::If:
        case Node::While:
        case Node::Do:
        case Node::Repeat:
        case Node::Break:
        case Node::Continue:
            e.put32(NO_LINK);
            e.put32(NO_LINK);
            if (kind == Node::Break || kind == Node::Continue) {
                e.put8(0);
            }
            break;
        case Node::Endif:
        case Node::Line:
            break;
        default:
            e.put32(NO_LINK);
            break;
        }
        if (indirect) {
            err = compileOperand(e, p, 0);
            Node named;
            if (!err) {
                err = owordKeyword(p, named);
            }
            if (!err && named != Node::Call) {
                err = "bad O-word";
            }
            if (err) {
                return err;
            }
        }
        bool oneArg = kind == Node::If || kind == Node::Elseif || kind == Node::While || kind == Node::DoWhile || kind == Node::Repeat;
        bool optionalArg = kind == Node::Endsub || kind == Node::Return;
        size_t count = 0;
        while (*p == '[' || (kind == Node::Call && *p == '(')) {
            if (*p == '(') {
                p++;
                continue;
            }
            if (kind != Node::Call && !oneArg && !optionalArg) {
                return "unexpected O-word value";
            }
            if (count >= (oneArg || optionalArg ? 1 : LOCAL_COUNT)) {
                return "too many arguments";
            }
            err = compileOperand(e, p, 0);
            if (err) {
                return err;
            }
            count++;
        }
        while (*p == '(') {
            p++;
        }
        if (*p) {
            return "malformed O-word";
        }
        if (oneArg && count != 1) {
            return "O-word needs a value";
        }
        uint8_t counted = (uint8_t)count;
        if (kind == Node::Call) {
            e.patch(fields, &counted, sizeof(counted));
        } else if (optionalArg) {
            e.patch(fields + sizeof(uint32_t), &counted, sizeof(counted));
        }
        endStmt(e, node);
        if (e.full() || !resolver) {
            return nullptr;
        }
        return resolver->add(kind, node, line);
    }

    constexpr uint8_t DECIMALS_D = 0;
    constexpr uint8_t DECIMALS_F = 4;
    constexpr uint32_t NUMBER_CAP = 100000;

    // The characters after a '%' that make a format, and its decimals; 0 if none.
    size_t readFormat(const char *p, uint8_t &decimals)
    {
        if (p[0] == 'd') {
            decimals = DECIMALS_D;
            return 1;
        }
        if (p[0] == 'f') {
            decimals = DECIMALS_F;
            return 1;
        }
        if (p[0] == '.' && isDigit(p[1]) && p[2] == 'f') {
            decimals = (uint8_t)(p[1] - '0');
            return 3;
        }
        return 0;
    }

    const char *compilePrint(Emitter &e, const char *message)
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
            uint8_t decimals;
            size_t used = *p == '%' ? readFormat(p + 1, decimals) : 0;
            if (used) {
                flush();
                e.put8(Piece::FORMAT);
                e.put8(decimals);
                p += 1 + used;
                continue;
            }
            if (*p != '#') {
                text[textLen++] = *p++;
                continue;
            }
            const char *s = p + 1;
            if (!*s) {
                return "parameter not terminated";
            }
            if (isDigit(*s)) {
                uint32_t number = 0;
                for (; isDigit(*s); s++) {
                    number = number >= NUMBER_CAP ? NUMBER_CAP : number * 10 + (uint32_t)(*s - '0');
                }
                flush();
                e.put8(Piece::NUMBER);
                e.put32(number);
                p = s;
                continue;
            }
            if (*s == '<') {
                char name[LABEL_MAX + 1];
                size_t nameLen = 0;
                bool tooLong = false;
                for (s++; *s && *s != '>'; s++) {
                    if (isSpace(*s)) {
                        continue;
                    }
                    if (nameLen < LABEL_MAX) {
                        name[nameLen++] = lower(*s);
                    } else {
                        tooLong = true;
                    }
                }
                if (!*s) {
                    return "parameter not terminated";
                }
                nameLen = tooLong ? 0 : nameLen;
                name[nameLen] = '\0';
                flush();
                e.put8(Piece::NAME);
                e.put8((uint8_t)nameLen);
                e.put(name, nameLen + 1);
                p = s + 1;
                continue;
            }
            text[textLen++] = *p++;
        }
        flush();
        e.put8(Piece::END);
        return nullptr;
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
            if (c == '(') {
                p++;
                continue;
            }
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
                if (c == 'n') {
                    return "N word not first";
                }
                p++;
                err = compileOperand(e, p, (uint8_t)(c - 'a'));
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
        if (prepared.comment == Comment::Msg) {
            size_t len = strlen(prepared.message);
            e.put8((uint8_t)len);
            e.put(prepared.message, len + 1);
        } else if (prepared.comment != Comment::None) {
            const char *err = compilePrint(e, prepared.message);
            if (err) {
                return err;
            }
        }
        endStmt(e, start);
        return nullptr;
    }

    const char *statement(Emitter &e, Resolver *resolver, const char *raw, size_t len, uint32_t line, bool blockDelete)
    {
        Prepared prepared;
        const char *err = prepare(raw, len, prepared);
        if (err) {
            return err;
        }
        if (prepared.blockDelete && blockDelete) {
            return nullptr;
        }
        const char *p = prepared.text;
        if (!skipLineNumber(p)) {
            return "bad line number";
        }
        err = *p == 'o' ? oword(e, resolver, p, line) : lineStmt(e, prepared, p, line);
        return e.full() ? TOO_COMPLEX : err;
    }

    bool isBlank(const char *raw, size_t len)
    {
        for (size_t i = 0; i < len; i++) {
            if (!isSpace(raw[i])) {
                return false;
            }
        }
        return true;
    }

    bool isPercent(const char *raw, size_t len)
    {
        size_t i = 0;
        while (i < len && isSpace(raw[i])) {
            i++;
        }
        return i < len && raw[i] == '%' && isBlank(raw + i + 1, len - i - 1);
    }

    bool opensSub(const char *raw, size_t len, bool blockDelete)
    {
        Prepared prepared;
        if (prepare(raw, len, prepared) || (prepared.blockDelete && blockDelete)) {
            return false;
        }
        const char *p = prepared.text;
        if (!skipLineNumber(p)) {
            return false;
        }
        char label[LABEL_MAX + 1];
        size_t labelLen;
        bool indirect;
        Node kind;
        return *p == 'o' && !owordLabel(p, label, labelLen, indirect) && !indirect && !owordKeyword(p, kind) && kind == Node::Sub;
    }

    bool endsProgram(const Stmt &stmt)
    {
        const uint8_t *p = stmt.body;
        size_t count = *p++;
        p++;
        for (size_t i = 0; i < count; i++) {
            uint8_t letter = *p & ASSIGN_TAG;
            uint8_t kind = *p >> 5;
            if (letter == ASSIGN_TAG) {
                p = skipOperand(skipOperand(p + 1));
                continue;
            }
            if (letter == 'm' - 'a' && kind == Code::PUSH_I8 && (loadI8(p + 1) == 2 || loadI8(p + 1) == 30)) {
                return true;
            }
            p = skipOperand(p);
        }
        return false;
    }
}

namespace Gcode
{
    const char *parse(const char *text, size_t len, Ast &ast, uint32_t &line, bool endRequired, bool blockDelete)
    {
        ast.clear();
        Emitter e(ast);
        Resolver resolver(ast);
        line = 0;
        if (!resolver.ok()) {
            return TOO_COMPLEX;
        }
        bool content = false;
        bool percentOpen = false;
        bool percentEnd = false;
        bool ended = false;
        bool hasEnd = false;
        size_t pos = 0;
        while (pos < len) {
            line++;
            size_t end = pos;
            while (end < len && text[end] != '\n') {
                end++;
            }
            size_t n = end - pos;
            if (n + (end < len) >= MAX_LINE_LEN - 1) {
                return "line too long";
            }
            if (n && text[pos + n - 1] == '\r') {
                n--;
            }
            const char *raw = text + pos;
            pos = end < len ? end + 1 : end;
            if (isBlank(raw, n)) {
                continue;
            }
            size_t depth = resolver.depth();
            bool ignored = ended && depth == 0;
            if (isPercent(raw, n)) {
                if (!content) {
                    percentOpen = true;
                    content = true;
                    continue;
                }
                if (percentOpen) {
                    percentEnd = true;
                    break;
                }
                if (ignored) {
                    continue;
                }
                return "unexpected %";
            }
            content = true;
            if (ignored && !opensSub(raw, n, blockDelete)) {
                continue;
            }
            uint32_t at = ast.size();
            const char *err = statement(e, &resolver, raw, n, line, blockDelete);
            if (err) {
                return err;
            }
            if (ast.size() != at && ast.at(at).kind == Node::Line && endsProgram(ast.at(at))) {
                hasEnd = true;
                ended = ended || depth == 0;
            }
        }
        const char *err = resolver.finish(line);
        if (err) {
            return err;
        }
        if (endRequired && !hasEnd && !percentEnd) {
            line = 0;
            return "program end missing";
        }
        ast.setEnd(endRequired, percentEnd);
        return nullptr;
    }

    const char *parseLine(const char *text, size_t len, Ast &ast)
    {
        if (len >= MAX_LINE_LEN) {
            return "line too long";
        }
        size_t first = 0;
        while (first < len && isSpace(text[first])) {
            first++;
        }
        if (first < len && text[first] == '/') {
            return "block delete not in MDI";
        }
        ast.clear();
        Emitter e(ast);
        return statement(e, nullptr, text, len, 1, false);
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
