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
#include "GcodeParserInternal.hpp"

// Values and [expressions] to postfix code, in one pass with an operator
// stack, so that the nesting does not use the call stack.
namespace
{
    using namespace Gcode;
    using namespace Gcode::Lexer;

    constexpr size_t OP_STACK = 128;
    constexpr uint8_t PREFIX_NEG = 1;
    constexpr uint8_t PREFIX_PARAM = 2;
    constexpr uint8_t MARK_BRACKET = 3;
    constexpr uint8_t MARK_ATAN_SECOND = 4;
    constexpr uint8_t MARK_FUNC = 0x40; // plus the function code
    constexpr uint8_t MARK_UNKNOWN_FUNC = 0x7F;
    constexpr const char *TOO_DEEP = "expression too deep";

    struct Keyword
    {
        const char *text;
        uint8_t code;
    };

    const Keyword OPS[] = {
        {"**", Code::POW},
        {"*", Code::MUL},
        {"/", Code::DIV},
        {"mod", Code::MOD},
        {"+", Code::ADD},
        {"-", Code::SUB},
        {"eq", Code::EQ},
        {"ne", Code::NE},
        {"gt", Code::GT},
        {"ge", Code::GE},
        {"lt", Code::LT},
        {"le", Code::LE},
        {"and", Code::AND},
        {"or", Code::OR},
        {"xor", Code::XOR},
    };

    const Keyword FUNCS[] = {
        {"atan", Code::ATAN},
        {"abs", Code::ABS},
        {"acos", Code::ACOS},
        {"asin", Code::ASIN},
        {"cos", Code::COS},
        {"sin", Code::SIN},
        {"tan", Code::TAN},
        {"exp", Code::EXP},
        {"fix", Code::FIX},
        {"fup", Code::FUP},
        {"round", Code::ROUND},
        {"ln", Code::LN},
        {"sqrt", Code::SQRT},
    };

    int precedence(uint8_t op)
    {
        switch (op) {
        case Code::POW:
            return 4;
        case Code::MUL:
        case Code::DIV:
        case Code::MOD:
            return 3;
        case Code::ADD:
        case Code::SUB:
            return 2;
        case Code::AND:
        case Code::OR:
        case Code::XOR:
            return 0;
        default:
            return 1;
        }
    }

    bool isBinary(uint8_t op)
    {
        return op >= Code::BIN_FIRST && op <= Code::BIN_LAST;
    }

    uint8_t peekOp(const char *p, size_t &len)
    {
        for (const Keyword &k : OPS) {
            size_t n = strlen(k.text);
            if (!strncmp(p, k.text, n)) {
                len = n;
                return k.code;
            }
        }
        return 0;
    }

    uint8_t functionCode(const char *name, size_t len)
    {
        for (const Keyword &k : FUNCS) {
            if (strlen(k.text) == len && !strncmp(name, k.text, len)) {
                return k.code;
            }
        }
        return 0;
    }

    struct Compiler
    {
        Emitter &e;
        const char *&p;
        size_t depth;
        uint8_t ops[OP_STACK];
        size_t opCount = 0;
        size_t values = 0;
        uint32_t instructions = 0;
        uint32_t lastPos = 0;
        uint8_t lastOp = 0;

        const char *push(uint8_t op)
        {
            if (opCount >= OP_STACK) {
                return TOO_DEEP;
            }
            ops[opCount++] = op;
            return nullptr;
        }

        void emit(uint8_t op)
        {
            lastPos = e.pos();
            lastOp = op;
            instructions++;
            e.put8(op);
        }

        const char *grow()
        {
            return ++values > EXPR_STACK ? TOO_DEEP : nullptr;
        }

        void emitBinary(uint8_t op)
        {
            emit(op);
            values--;
        }

        const char *number(const Number &n, bool negative)
        {
            bool compact = n.exact && !(negative && n.value == 0);
            if (compact && n.decimals == 0) {
                int32_t v = negative ? -(int32_t)n.mantissa : (int32_t)n.mantissa;
                if (v >= INT8_MIN && v <= INT8_MAX) {
                    emit(Code::PUSH_I8);
                    e.put8((uint8_t)(int8_t)v);
                } else if (v >= INT16_MIN && v <= INT16_MAX) {
                    emit(Code::PUSH_I16);
                    e.put16((uint16_t)(int16_t)v);
                } else {
                    emit(Code::PUSH_SCALED);
                    e.put32((uint32_t)v);
                    e.put8(0);
                }
            } else if (compact) {
                int32_t m = negative ? -(int32_t)n.mantissa : (int32_t)n.mantissa;
                emit(Code::PUSH_SCALED);
                e.put32((uint32_t)m);
                e.put8(n.decimals);
            } else {
                double v = negative ? -n.value : n.value;
                emit(Code::PUSH_DOUBLE);
                e.put(&v, sizeof(v));
            }
            return grow();
        }

        const char *name()
        {
            char text[LABEL_MAX + 1];
            size_t len;
            if (!readName(p, text, len)) {
                return "bad parameter name";
            }
            emit(Code::PUSH_NAME);
            e.put8((uint8_t)len);
            e.put(text, len + 1);
            return grow();
        }

        bool numberParam()
        {
            if (e.full()) {
                return false;
            }
            const uint8_t *code = e.at(lastPos);
            int32_t n;
            if (lastOp == Code::PUSH_I8) {
                n = loadI8(code + 1);
            } else if (lastOp == Code::PUSH_I16) {
                int16_t v;
                memcpy(&v, code + 1, sizeof(v));
                n = v;
            } else {
                return false;
            }
            if (n < 1) {
                return false;
            }
            instructions--;
            e.truncate(lastPos);
            emit(Code::PUSH_NUM);
            e.put16((uint16_t)n);
            return true;
        }

        void complete()
        {
            bool direct = true;
            while (opCount && (ops[opCount - 1] == PREFIX_NEG || ops[opCount - 1] == PREFIX_PARAM)) {
                uint8_t prefix = ops[--opCount];
                if (prefix == PREFIX_NEG) {
                    emit(Code::NEG);
                } else {
                    depth--;
                    if (!direct || !numberParam()) {
                        emit(Code::PARAM);
                    }
                }
                direct = false;
            }
        }

        const char *close(bool &second)
        {
            while (opCount && isBinary(ops[opCount - 1])) {
                emitBinary(ops[--opCount]);
            }
            uint8_t mark = ops[--opCount];
            p++;
            depth--;
            second = false;
            if (mark == MARK_ATAN_SECOND) {
                emitBinary(Code::ATAN);
            } else if (mark == MARK_UNKNOWN_FUNC) {
                return "unknown function";
            } else if (mark >= MARK_FUNC) {
                uint8_t code = (uint8_t)(mark - MARK_FUNC);
                if (code != Code::ATAN) {
                    emit(code);
                } else {
                    if (*p != '/' || p[1] != '[') {
                        return "bad expression";
                    }
                    p += 2;
                    if (++depth > EXPR_DEPTH) {
                        return TOO_DEEP;
                    }
                    second = true;
                    return push(MARK_ATAN_SECOND);
                }
            }
            return nullptr;
        }

        const char *exists()
        {
            if (p[0] != '[' || p[1] != '#' || p[2] != '<') {
                return "bad expression";
            }
            p += 2;
            char text[LABEL_MAX + 1];
            size_t len;
            if (!readName(p, text, len)) {
                return "bad parameter name";
            }
            if (*p++ != ']') {
                return "bad expression";
            }
            emit(Code::PUSH_EXISTS);
            e.put8((uint8_t)len);
            e.put(text, len + 1);
            return grow();
        }

        const char *function(bool &atom)
        {
            const char *start = p;
            while (isAlpha(*p)) {
                p++;
            }
            size_t len = (size_t)(p - start);
            atom = len == 6 && !strncmp(start, "exists", len);
            if (atom) {
                return exists();
            }
            if (*p != '[') {
                return "bad expression";
            }
            if (++depth > EXPR_DEPTH) {
                return TOO_DEEP;
            }
            p++;
            uint8_t code = functionCode(start, len);
            return push(code ? (uint8_t)(MARK_FUNC + code) : MARK_UNKNOWN_FUNC);
        }

        const char *run()
        {
            bool signOk = true;
            while (true) {
                char c = *p;
                const char *err = nullptr;
                if (c == '-' || c == '+') {
                    if (!signOk) {
                        return "malformed word";
                    }
                    signOk = false;
                    p++;
                    err = c == '-' ? push(PREFIX_NEG) : nullptr;
                    if (err) {
                        return err;
                    }
                    continue;
                }
                if (c == '[') {
                    if (++depth > EXPR_DEPTH) {
                        return TOO_DEEP;
                    }
                    p++;
                    err = push(MARK_BRACKET);
                    if (err) {
                        return err;
                    }
                    signOk = true;
                    continue;
                }
                if (c == '#') {
                    if (++depth > EXPR_DEPTH) {
                        return TOO_DEEP;
                    }
                    p++;
                    if (*p != '<') {
                        err = push(PREFIX_PARAM);
                        if (err) {
                            return err;
                        }
                        signOk = true;
                        continue;
                    }
                    err = name();
                    depth--;
                    if (err) {
                        return err;
                    }
                } else if (isAlpha(c)) {
                    bool atom;
                    err = function(atom);
                    if (err) {
                        return err;
                    }
                    if (!atom) {
                        signOk = true;
                        continue;
                    }
                } else {
                    Number n;
                    if (!readNumber(p, n)) {
                        return "malformed word";
                    }
                    bool negative = opCount && ops[opCount - 1] == PREFIX_NEG;
                    opCount -= negative;
                    err = number(n, negative);
                    if (err) {
                        return err;
                    }
                }
                complete();
                bool more = afterValue(err);
                if (err) {
                    return err;
                }
                if (!more) {
                    return nullptr;
                }
                signOk = true;
            }
        }

        bool afterValue(const char *&err)
        {
            err = nullptr;
            while (opCount) {
                if (*p == ']') {
                    bool second;
                    err = close(second);
                    if (err) {
                        return false;
                    }
                    if (second) {
                        return true;
                    }
                    complete();
                    continue;
                }
                size_t len = 0;
                uint8_t op = peekOp(p, len);
                if (!op) {
                    err = "bad expression";
                    return false;
                }
                while (opCount && isBinary(ops[opCount - 1]) && precedence(ops[opCount - 1]) >= precedence(op)) {
                    emitBinary(ops[--opCount]);
                }
                p += len;
                err = push(op);
                return err == nullptr;
            }
            return false;
        }
    };

    const char *finish(Emitter &e, uint32_t tagPos, const Compiler &c, uint8_t letter, bool target, bool name)
    {
        if (e.full()) {
            return TOO_COMPLEX;
        }
        uint32_t codeStart = tagPos + 3;
        uint32_t length = e.pos() - codeStart;
        uint8_t kind = Code::BLOCK;
        const uint8_t *code = e.at(codeStart);
        bool reads = target && !name && code[0] >= Code::PUSH_NUM;
        if (c.instructions == 1 && (code[0] <= Code::PUSH_NAME || code[0] == Code::PUSH_EXISTS) && !reads) {
            kind = code[0];
            int32_t n = 0;
            if (target && kind == Code::PUSH_I8) {
                n = loadI8(code + 1);
            } else if (target && kind == Code::PUSH_I16) {
                int16_t v;
                memcpy(&v, code + 1, sizeof(v));
                n = v;
            }
            if (n >= 1) {
                e.truncate(tagPos + 1);
                e.put16((uint16_t)n);
                kind = Code::PUSH_NUM;
            } else {
                memmove(e.at(tagPos + 1), code + 1, length - 1);
                e.truncate(tagPos + length);
            }
        } else {
            uint16_t len16 = (uint16_t)length;
            e.patch(tagPos + 1, &len16, sizeof(len16));
        }
        e.at(tagPos)[0] = (uint8_t)((kind << 5) | letter);
        return nullptr;
    }
}

namespace Gcode
{
    const char *compileOperand(Emitter &e, const char *&p, uint8_t letter)
    {
        uint32_t tagPos = e.pos();
        e.put8(0);
        e.put16(0);
        Compiler c{e, p, 0};
        const char *err = c.run();
        return err ? err : finish(e, tagPos, c, letter, false, false);
    }

    const char *compileTarget(Emitter &e, const char *&p)
    {
        uint32_t tagPos = e.pos();
        e.put8(0);
        e.put16(0);
        Compiler c{e, p, 0};
        bool name = *p == '<';
        const char *err = name ? c.name() : c.run();
        return err ? err : finish(e, tagPos, c, 0, true, name);
    }
}
