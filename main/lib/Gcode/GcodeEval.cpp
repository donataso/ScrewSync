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
#include "GcodeInterpreter.hpp"
#include "GcodePredefined.hpp"
#include <math.h>
#include <stdio.h>

namespace
{
    using namespace Gcode;

    constexpr double TOLERANCE_EQUAL = 1e-6;
    constexpr int DEFAULT_DECIMALS = 6;
    constexpr size_t VALUE_MAX = 30;
    constexpr double DEG = 3.14159265358979323846 / 180.0;
    constexpr uint32_t POWERS_OF_TEN[] = {1, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000, 1000000000};

    constexpr const char *NUMBER_RANGE = "parameter number out of range";

    // How LinuxCNC reads an integer: 0.0001 tolerance.
    bool integral(double value, int32_t &out)
    {
        double whole = floor(value);
        if (value - whole > 0.9999) {
            whole = ceil(value);
        } else if (value - whole > 0.0001) {
            return false;
        }
        if (!(fabs(whole) <= 1e9)) {
            return false;
        }
        out = (int32_t)whole;
        return true;
    }

    const char *readNumbered(Context &ctx, int32_t number, double &out)
    {
        out = 0;
        if (number < 1 || number > NUMBER_MAX) {
            return NUMBER_RANGE;
        }
        bool live = false;
        if (isReadOnlyNumber(number)) {
            if (!stateNumber(number, ctx, out, live)) {
                return "parameter not available";
            }
            ctx.unknown = ctx.unknown || (live && ctx.dryRun);
            return nullptr;
        }
        size_t system;
        uint8_t axis;
        if (ctx.interp && wcsNumber(number, system, axis)) {
            ctx.unknown = ctx.unknown || ctx.dryRun;
            out = ctx.interp->storedOffset(system, axis);
            return nullptr;
        }
        if (number >= PROBE_FIRST && number <= PROBE_LAST && ctx.dryRun) {
            ctx.unknown = true;
            return nullptr;
        }
        bool known = true;
        const char *err = ctx.params->numbered(number, out, known);
        if (err || known) {
            return err;
        }
        if (!ctx.dryRun) {
            return "undefined parameter";
        }
        ctx.unknown = true;
        return nullptr;
    }

    const char *readNamed(Context &ctx, const char *name, double &out)
    {
        out = 0;
        if (name[0] == '_') {
            bool live = false;
            if (stateName(name, ctx, out, live)) {
                ctx.unknown = ctx.unknown || (live && ctx.dryRun);
                return nullptr;
            }
        }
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
        if ((name[0] == '_' && stateName(name, ctx, v, live)) || (name[0] == '_' && ctx.source && ctx.source->get(name, v, length, live)) ||
            ctx.params->named(name, v)) {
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
                err = integral(stack[top - 1], number) ? readNumbered(ctx, number, stack[top - 1]) : "bad parameter";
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

    // A number that cannot be read or does not fit is "######", as in LinuxCNC.
    void formatPrint(const uint8_t *pieces, Context &ctx, char *out, size_t outMax)
    {
        int decimals = DEFAULT_DECIMALS;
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
            if (piece == Piece::FORMAT) {
                decimals = *p++;
                continue;
            }
            double v = 0;
            const char *err;
            if (piece == Piece::NUMBER) {
                uint32_t number = loadU32(p);
                p += sizeof(number);
                err = number == 0 ? nullptr : readNumbered(ctx, (int32_t)number, v);
            } else {
                err = readNamed(ctx, (const char *)p + 1, v);
                p += (size_t)p[0] + 2;
            }
            char value[VALUE_MAX];
            int w = snprintf(value, sizeof(value), "%.*f", decimals, fabs(v) < TOLERANCE_EQUAL ? 0.0 : v);
            const char *shown = !err && w > 0 && (size_t)w < sizeof(value) ? value : "######";
            for (; *shown && n + 1 < outMax; shown++) {
                out[n++] = *shown;
            }
        }
        out[n] = '\0';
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
            if (!integral(v, out.number)) {
                return "bad parameter";
            }
            out.name = nullptr;
        }
        if (out.name == nullptr) {
            if (out.number < 1 || out.number > NUMBER_MAX) {
                return NUMBER_RANGE;
            }
            if (isReadOnlyNumber(out.number)) {
                return "read-only parameter";
            }
        }
        return evalOperand(p, ctx, out.value);
    }
}

namespace Gcode
{
    bool integerLabel(double value, char (&out)[LABEL_MAX + 1])
    {
        int32_t whole;
        if (!integral(value, whole)) {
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
                if (!err) {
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

    const char *applyOffsetAssigns(const LineValues &line, Context &ctx, StepSink &sink, uint32_t lineNo)
    {
        Step steps[WCS_COUNT] = {};
        for (size_t i = 0; i < line.assignCount && ctx.interp; i++) {
            const Assignment &a = line.assigns[i];
            size_t system;
            uint8_t axis;
            if (a.name || !wcsNumber(a.number, system, axis)) {
                continue;
            }
            const char *err = ctx.interp->setStoredOffset(system, axis, a.value);
            if (err) {
                return err;
            }
            steps[system].axes |= axis;
        }
        for (size_t system = 0; system < WCS_COUNT; system++) {
            Step &step = steps[system];
            if (step.axes) {
                step.kind = StepKind::SetOffset;
                step.line = lineNo;
                step.wcs = (uint8_t)system;
                step.zDu = ctx.interp->wcs().offsetDu[system][0];
                step.xDu = ctx.interp->wcs().offsetDu[system][1];
                sink.emit(step);
            }
        }
        return nullptr;
    }

    const char *applyAssigns(const LineValues &line, Context &ctx)
    {
        for (size_t i = 0; i < line.assignCount; i++) {
            const Assignment &a = line.assigns[i];
            const char *err;
            if (!a.name) {
                size_t system;
                uint8_t axis;
                if (ctx.interp && wcsNumber(a.number, system, axis)) {
                    continue;
                }
                bool known = true;
                err = ctx.params->setNumbered(a.number, a.value, known);
                ctx.unknown = ctx.unknown || !known;
            } else {
                double v;
                bool length;
                bool live;
                if (a.name[0] == '_' && ctx.source && ctx.source->get(a.name, v, length, live)) {
                    return "read-only parameter";
                }
                err = ctx.params->setNamed(a.name, a.value);
            }
            if (err) {
                return err;
            }
        }
        return nullptr;
    }

    const char *expandComment(const LineValues &line, Context &ctx, char *out, size_t outMax, bool &shown)
    {
        shown = true;
        if (line.comment == Comment::Debug) {
            double flag = 0;
            const char *err = readNumbered(ctx, DEBUG_NUMBER, flag);
            if (err) {
                return err;
            }
            shown = flag > 0;
            if (!shown) {
                out[0] = '\0';
                return nullptr;
            }
        }
        formatPrint(line.commentData, ctx, out, outMax);
        return nullptr;
    }

    PrintKind printKind(Comment comment)
    {
        switch (comment) {
        case Comment::Log:
            return PrintKind::Log;
        case Comment::Debug:
            return PrintKind::Debug;
        default:
            return PrintKind::Print;
        }
    }
}
