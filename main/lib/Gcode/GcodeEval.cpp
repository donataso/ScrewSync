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
#include "GcodeEval.hpp"
#include <math.h>
#include <stdio.h>

namespace
{
    using namespace Gcode;

    constexpr double TOLERANCE_EQUAL = 1e-6;
    constexpr double DEG = 3.14159265358979323846 / 180.0;
    constexpr uint32_t POWERS_OF_TEN[] = {1, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000, 1000000000};

    bool integral(double v, int32_t &out)
    {
        double r = round(v);
        if (fabs(v - r) > 1e-6 || r > 1e9 || r < -1e9) {
            return false;
        }
        out = (int32_t)r;
        return true;
    }

    const char *readNumbered(Context &ctx, int32_t number, double &out)
    {
        out = 0;
        if (number >= PROBE_FIRST && number <= PROBE_LAST && ctx.dryRun) {
            ctx.unknown = true;
            return nullptr;
        }
        return ctx.params->numbered(number, out);
    }

    const char *readNamed(Context &ctx, const char *name, double &out)
    {
        out = 0;
        if (name[0] == '_' && ctx.source) {
            bool length = false;
            bool live = false;
            if (ctx.source->get(name, out, length, live)) {
                if (length) {
                    out /= ctx.unitScaleDu;
                }
                if (live && ctx.dryRun) {
                    ctx.unknown = true;
                }
                return nullptr;
            }
        }
        if (!strcmp(name, PROBE_MOTOR) && ctx.dryRun) {
            ctx.unknown = true;
            return nullptr;
        }
        if (ctx.params->named(name, out)) {
            return nullptr;
        }
        if (ctx.definingSub) {
            return nullptr;
        }
        if (ctx.dryRun) {
            ctx.unknown = true;
            return nullptr;
        }
        return "undefined parameter";
    }

    double existsNamed(Context &ctx, const char *name)
    {
        double v;
        bool length;
        bool live;
        if ((name[0] == '_' && ctx.source && ctx.source->get(name, v, length, live)) || ctx.params->named(name, v)) {
            return 1;
        }
        ctx.unknown = ctx.unknown || (ctx.dryRun && name[0] == '_');
        return 0;
    }

    double scaled(int32_t mantissa, uint8_t decimals)
    {
        uint32_t magnitude = mantissa < 0 ? 0u - (uint32_t)mantissa : (uint32_t)mantissa;
        uint32_t scale = POWERS_OF_TEN[decimals];
        uint32_t whole = magnitude / scale;
        uint32_t rest = magnitude % scale;
        double v = (double)whole + (double)rest / (double)scale;
        return mantissa < 0 ? -v : v;
    }

    const char *pushValue(uint8_t op, const uint8_t *p, Context &ctx, double &out, size_t &used)
    {
        switch (op) {
        case Code::PUSH_I8:
            out = (int8_t)p[0];
            used = 1;
            return nullptr;
        case Code::PUSH_I16:
        {
            int16_t v;
            memcpy(&v, p, sizeof(v));
            out = v;
            used = sizeof(v);
            return nullptr;
        }
        case Code::PUSH_SCALED:
        {
            int32_t m;
            memcpy(&m, p, sizeof(m));
            out = scaled(m, p[sizeof(m)]);
            used = sizeof(m) + 1;
            return nullptr;
        }
        case Code::PUSH_DOUBLE:
            memcpy(&out, p, sizeof(out));
            used = sizeof(out);
            return nullptr;
        case Code::PUSH_NUM:
        {
            int16_t n;
            memcpy(&n, p, sizeof(n));
            used = sizeof(n);
            return readNumbered(ctx, n, out);
        }
        case Code::PUSH_EXISTS:
            used = (size_t)p[0] + 2;
            out = existsNamed(ctx, (const char *)p + 1);
            return nullptr;
        default:
            used = (size_t)p[0] + 2;
            return readNamed(ctx, (const char *)p + 1, out);
        }
    }

    const char *binary(uint8_t op, double a, double b, double &out)
    {
        switch (op) {
        case Code::POW:
            out = pow(a, b);
            break;
        case Code::MUL:
            out = a * b;
            break;
        case Code::DIV:
            if (b == 0) {
                return "division by zero";
            }
            out = a / b;
            break;
        case Code::MOD:
            if (b == 0) {
                return "division by zero";
            }
            out = fmod(a, b);
            if (out < 0) {
                out += fabs(b);
            }
            break;
        case Code::ADD:
            out = a + b;
            break;
        case Code::SUB:
            out = a - b;
            break;
        case Code::EQ:
            out = fabs(a - b) < TOLERANCE_EQUAL;
            break;
        case Code::NE:
            out = fabs(a - b) >= TOLERANCE_EQUAL;
            break;
        case Code::GT:
            out = a > b;
            break;
        case Code::GE:
            out = fabs(a - b) < TOLERANCE_EQUAL || a >= b;
            break;
        case Code::LT:
            out = a < b;
            break;
        case Code::LE:
            out = fabs(a - b) < TOLERANCE_EQUAL || a <= b;
            break;
        case Code::AND:
            out = a != 0 && b != 0;
            break;
        case Code::OR:
            out = a != 0 || b != 0;
            break;
        default:
            out = (a != 0) != (b != 0);
            break;
        }
        return isfinite(out) ? nullptr : "bad math";
    }

    const char *function(uint8_t op, double a, double &out)
    {
        switch (op) {
        case Code::ABS:
            out = fabs(a);
            break;
        case Code::ACOS:
        case Code::ASIN:
            if (a < -1 || a > 1) {
                return "bad math";
            }
            out = (op == Code::ACOS ? acos(a) : asin(a)) / DEG;
            break;
        case Code::COS:
            out = cos(a * DEG);
            break;
        case Code::SIN:
            out = sin(a * DEG);
            break;
        case Code::TAN:
            out = tan(a * DEG);
            break;
        case Code::EXP:
            out = exp(a);
            break;
        case Code::FIX:
            out = floor(a);
            break;
        case Code::FUP:
            out = ceil(a);
            break;
        case Code::ROUND:
            out = round(a);
            break;
        case Code::LN:
            if (a <= 0) {
                return "bad math";
            }
            out = log(a);
            break;
        default:
            if (a < 0) {
                return "bad math";
            }
            out = sqrt(a);
            break;
        }
        return isfinite(out) ? nullptr : "bad math";
    }

    const char *runCode(const uint8_t *code, size_t len, Context &ctx, double &out)
    {
        double stack[EXPR_STACK];
        size_t top = 0;
        for (size_t i = 0; i < len;) {
            uint8_t op = code[i++];
            const char *err = nullptr;
            if (op <= Code::PUSH_NAME || op == Code::PUSH_EXISTS) {
                size_t used;
                err = pushValue(op, code + i, ctx, stack[top], used);
                top++;
                i += used;
            } else if (op >= Code::BIN_FIRST) {
                top--;
                err = binary(op, stack[top - 1], stack[top], stack[top - 1]);
            } else if (op == Code::ATAN) {
                top--;
                stack[top - 1] = atan2(stack[top - 1], stack[top]) / DEG;
            } else if (op == Code::NEG) {
                stack[top - 1] = -stack[top - 1];
            } else if (op == Code::PARAM) {
                int32_t number;
                err = integral(stack[top - 1], number) && number > 0 ? readNumbered(ctx, number, stack[top - 1]) : "bad parameter";
            } else {
                err = function(op, stack[top - 1], stack[top - 1]);
            }
            if (err) {
                return err;
            }
        }
        out = stack[0];
        return nullptr;
    }

    const char *evalAssignment(const uint8_t *&p, Context &ctx, Assignment &out)
    {
        uint8_t kind = *p >> 5;
        if (kind == Code::PUSH_NUM) {
            int16_t n;
            memcpy(&n, p + 1, sizeof(n));
            out.number = n;
            out.name = nullptr;
            p += 1 + sizeof(n);
        } else if (kind == Code::PUSH_NAME) {
            out.number = 0;
            out.name = (const char *)p + 2;
            p += 1 + 1 + (size_t)p[1] + 1;
        } else {
            double v;
            const char *err = evalOperand(p, ctx, v);
            if (err) {
                return err;
            }
            if (!integral(v, out.number) || out.number <= 0) {
                return "bad parameter";
            }
            out.name = nullptr;
        }
        return evalOperand(p, ctx, out.value);
    }
}

namespace Gcode
{
    bool integerLabel(double value, char (&out)[LABEL_MAX + 1])
    {
        double whole = floor(value);
        if (value - whole > 0.9999) {
            whole = ceil(value);
        } else if (value - whole > 0.0001) {
            return false;
        }
        if (fabs(whole) > 1e9) {
            return false;
        }
        snprintf(out, sizeof(out), "%d", (int)whole);
        return true;
    }

    const char *evalOperand(const uint8_t *&p, Context &ctx, double &out)
    {
        uint8_t kind = *p++ >> 5;
        if (kind == Code::BLOCK) {
            size_t len = loadU16(p);
            const uint8_t *code = p + sizeof(uint16_t);
            p = code + len;
            return runCode(code, len, ctx, out);
        }
        size_t used;
        const char *err = pushValue(kind, p, ctx, out, used);
        p += used;
        return err;
    }

    const char *evalLine(const Stmt &stmt, Context &ctx, LineValues &out)
    {
        const uint8_t *p = stmt.body;
        size_t count = *p++;
        out.comment = (Comment)*p++;
        out.words.count = 0;
        out.assignCount = 0;
        for (size_t i = 0; i < count; i++) {
            uint8_t letter = *p & ASSIGN_TAG;
            const char *err;
            if (letter == ASSIGN_TAG) {
                p++;
                err = evalAssignment(p, ctx, out.assigns[out.assignCount]);
                out.assignCount += err == nullptr;
            } else {
                double v;
                err = evalOperand(p, ctx, v);
                if (!err && letter != 'n' - 'a') {
                    out.words.words[out.words.count++] = {(char)('A' + letter), v};
                }
            }
            if (err) {
                return err;
            }
        }
        out.commentData = p;
        return nullptr;
    }

    const char *applyAssigns(const LineValues &line, Params &params, ParamSource *source)
    {
        for (size_t i = 0; i < line.assignCount; i++) {
            const Assignment &a = line.assigns[i];
            const char *err;
            if (!a.name) {
                err = params.setNumbered(a.number, a.value);
            } else {
                double v;
                bool length;
                bool live;
                if (a.name[0] == '_' && source && source->get(a.name, v, length, live)) {
                    return "read-only parameter";
                }
                err = params.setNamed(a.name, a.value);
            }
            if (err) {
                return err;
            }
        }
        return nullptr;
    }

    const char *formatPrint(const uint8_t *pieces, Context &ctx, char *out, size_t outMax)
    {
        size_t n = 0;
        for (const uint8_t *p = pieces; *p != Piece::END && n + 1 < outMax;) {
            uint8_t piece = *p++;
            if (piece == Piece::TEXT) {
                size_t len = *p++;
                for (size_t i = 0; i < len && n + 1 < outMax; i++) {
                    out[n++] = (char)p[i];
                }
                p += len;
                continue;
            }
            double v = 0;
            const char *err;
            if (piece == Piece::NUMBER) {
                uint32_t number = loadU32(p);
                p += sizeof(number);
                err = readNumbered(ctx, (int32_t)number, v);
            } else {
                err = readNamed(ctx, (const char *)p + 1, v);
                p += (size_t)p[0] + 2;
            }
            if (err) {
                return err;
            }
            int w = snprintf(out + n, outMax - n, "%.6f", v);
            n = w > 0 && (size_t)w < outMax - n ? n + (size_t)w : outMax - 1;
        }
        out[n] = '\0';
        return nullptr;
    }
}
