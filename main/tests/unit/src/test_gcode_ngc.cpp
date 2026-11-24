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
#include <zephyr/ztest.h>
#include <stdio.h>
#include <string.h>
#include "GcodeDialects.hpp"
#include "GcodeMeta.hpp"
#include "GcodeParser.hpp"
#include "GcodeProgram.hpp"
#include "gcode_test_util.hpp"

using namespace Gcode;

namespace
{
    Params g_params;
    LineValues g_values;

    struct Source : ParamSource
    {
        double contact = 0;
        double hasX = 1;
        bool get(const char *name, double &value, bool &length, bool &live) override
        {
            length = false;
            live = false;
            if (!strcmp(name, "_probe_feed")) {
                value = 30 * DU_PER_MM;
                length = true;
                return true;
            }
            if (!strcmp(name, "_has_x") || !strcmp(name, "_has_probe")) {
                value = hasX;
                return true;
            }
            if (!strcmp(name, "_probe_contact")) {
                value = contact;
                live = true;
                return true;
            }
            return false;
        }
    };

    struct RoutineText
    {
        const char *label;
        const char *text;
        size_t len;
    };

    class Routines : public RoutineSource
    {
    public:
        static constexpr size_t MAX = 4;

        Routines(const RoutineText *texts, size_t count) : texts_(texts), count_(count)
        {}

        const Ast *find(const char *label, const char *&) override
        {
            for (size_t i = 0; i < count_; i++) {
                if (!strcmp(texts_[i].label, label)) {
                    asts_[i].init(mem_[i], sizeof(mem_[i]));
                    uint32_t line;
                    zassert_is_null(parse(texts_[i].text, texts_[i].len, asts_[i], line), "line %u", line);
                    asts_[i].setName(label);
                    return &asts_[i];
                }
            }
            return nullptr;
        }

    private:
        const RoutineText *texts_;
        size_t count_;
        uint8_t mem_[MAX][4096];
        Ast asts_[MAX];
    };

    struct Collect : StepSink
    {
        Step steps[32];
        size_t count = 0;
        size_t total = 0;
        void emit(const Step &step) override
        {
            if (count < 32) {
                steps[count++] = step;
            }
            total++;
        }
    };

    double eval(const char *expr)
    {
        char text[MAX_LINE_LEN];
        snprintf(text, sizeof(text), "#<_r> = %s", expr);
        Context ctx{&g_params, nullptr, DU_PER_MM};
        zassert_is_null(GcodeTest::evalText(text, ctx, g_values), "%s", expr);
        zassert_is_null(applyAssigns(g_values, g_params, nullptr));
        double v = 0;
        zassert_true(g_params.named("_r", v));
        return v;
    }

    const char *evalError(const char *expr)
    {
        char text[MAX_LINE_LEN];
        snprintf(text, sizeof(text), "#<_r> = %s", expr);
        Context ctx{&g_params, nullptr, DU_PER_MM};
        return GcodeTest::evalText(text, ctx, g_values);
    }

    Ast &parsed(const char *text, const char *&error, uint32_t &line)
    {
        static uint8_t mem[256 * 1024];
        static Ast ast;
        ast.init(mem, sizeof(mem));
        error = parse(text, strlen(text), ast, line);
        return ast;
    }

    // Runs to the end; probe steps trip at their target.
    const char *run(const char *text, Collect &sink, Source *source = nullptr, RoutineSource *routines = nullptr)
    {
        static Program program;
        const char *error;
        uint32_t line;
        Ast &ast = parsed(text, error, line);
        if (error) {
            return error;
        }
        g_params.clear();
        program.begin({find("linuxcnc"), &g_params, source, routines, false}, ast, 0, 0);
        while (true) {
            size_t before = sink.count;
            Program::Status s = program.next(sink, 1000);
            if (s == Program::Status::Error) {
                return program.error();
            }
            if (s == Program::Status::End) {
                return nullptr;
            }
            if (sink.count > before && sink.steps[sink.count - 1].kind == StepKind::Probe) {
                const Step &p = sink.steps[sink.count - 1];
                program.probeDone(p.zDu, p.xDu, p.zDu, p.xDu, true, p.zDu);
            }
        }
    }

    const char *parseError(const char *text, uint32_t &line)
    {
        const char *error;
        parsed(text, error, line);
        return error;
    }

    double namedValue(const char *name)
    {
        double v = 0;
        zassert_true(g_params.named(name, v));
        return v;
    }
}

ZTEST_SUITE(gcode_ngc, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(gcode_ngc, test_expressions)
{
    zassert_within(eval("[1 + 2 * 3]"), 7.0, 1e-9);
    zassert_within(eval("[[1 + 2] * 3]"), 9.0, 1e-9);
    zassert_within(eval("[2 ** 3 * 2]"), 16.0, 1e-9);
    zassert_within(eval("[7 MOD 3]"), 1.0, 1e-9);
    zassert_within(eval("[-7 mod 3]"), 2.0, 1e-9);
    zassert_within(eval("[1 + 1 EQ 2]"), 1.0, 1e-9);
    zassert_within(eval("[1 GT 2 OR 3 LT 4]"), 1.0, 1e-9);
    zassert_within(eval("[1 AND 0]"), 0.0, 1e-9);
    zassert_within(eval("[1 XOR 0]"), 1.0, 1e-9);
    zassert_within(eval("SIN[30]"), 0.5, 1e-9);
    zassert_within(eval("ATAN[1]/[1]"), 45.0, 1e-9);
    zassert_within(eval("ATAN[-0]/[-1]"), -180.0, 1e-9);
    zassert_within(eval("ATAN[0]/[-0]"), 180.0, 1e-9);
    zassert_within(eval("[SQRT[16] + ABS[-2]]"), 6.0, 1e-9);
    zassert_within(eval("FIX[-1.5]"), -2.0, 1e-9);
    zassert_within(eval("FUP[1.2]"), 2.0, 1e-9);
    zassert_within(eval("ROUND[2.5]"), 3.0, 1e-9);
    zassert_within(eval("-[2]"), -2.0, 1e-9);
    zassert_not_null(evalError("[1 / 0]"));
    zassert_not_null(evalError("SQRT[-1]"));
    zassert_not_null(evalError("[1 + 2"));
    zassert_not_null(evalError("FOO[1]"));
}

ZTEST(gcode_ngc, test_parameters)
{
    g_params.clear();
    zassert_within(eval("5"), 5.0, 1e-9);
    Context ctx{&g_params, nullptr, DU_PER_MM};
    // Values on a line are read before its assignments apply.
    zassert_is_null(GcodeTest::evalText("#1 = 2 #2 = #1", ctx, g_values));
    zassert_is_null(applyAssigns(g_values, g_params, nullptr));
    double v;
    zassert_is_null(g_params.numbered(2, v));
    zassert_within(v, 0.0, 1e-9);
    zassert_is_null(GcodeTest::evalText("#<My Value> = #[1 + 0]", ctx, g_values));
    zassert_is_null(applyAssigns(g_values, g_params, nullptr));
    zassert_true(g_params.named("myvalue", v));
    zassert_within(v, 2.0, 1e-9);
    zassert_not_null(GcodeTest::evalText("G0 X#<nope>", ctx, g_values));
    zassert_not_null(GcodeTest::evalText("G0 X#31", ctx, g_values));
    zassert_str_equal(GcodeTest::evalText("#[#2] = 1", ctx, g_values), "bad parameter");
    zassert_is_null(GcodeTest::evalText("#<a> = 3", ctx, g_values));
    zassert_is_null(applyAssigns(g_values, g_params, nullptr));
    zassert_is_null(GcodeTest::evalText("#[#<a> - 1] = 4", ctx, g_values));
    zassert_is_null(applyAssigns(g_values, g_params, nullptr));
    zassert_is_null(g_params.numbered(2, v));
    zassert_within(v, 4.0, 1e-9);
    zassert_is_null(GcodeTest::evalText("#5061 = 1", ctx, g_values));
    zassert_not_null(applyAssigns(g_values, g_params, nullptr));
}

ZTEST(gcode_ngc, test_source_in_program_units)
{
    Source source;
    Context ctx{&g_params, &source, DU_PER_INCH};
    zassert_is_null(GcodeTest::evalText("G1 F#<_probe_feed>", ctx, g_values));
    zassert_within(g_values.words.words[1].value, 30.0 / 25.4, 1e-9);
    zassert_is_null(GcodeTest::evalText("#<_probe_feed> = 1", ctx, g_values));
    zassert_not_null(applyAssigns(g_values, g_params, &source));
}

ZTEST(gcode_ngc, test_comments)
{
    Context ctx{&g_params, nullptr, DU_PER_MM};
    zassert_is_null(GcodeTest::evalText("G0 X1 (MSG, back off) (msg, second)", ctx, g_values));
    zassert_equal(g_values.comment, Comment::Msg);
    zassert_str_equal(g_values.message(), "back off");
    zassert_equal(g_values.words.count, 2);
    zassert_is_null(GcodeTest::evalText("(abort,  no contact )", ctx, g_values));
    zassert_equal(g_values.comment, Comment::Abort);
    zassert_str_equal(g_values.message(), "no contact");
}

namespace
{
    Stmt parsedLine(const char *text, const char *&error)
    {
        static uint8_t mem[512];
        static Ast ast;
        ast.init(mem, sizeof(mem));
        error = parseLine(text, strlen(text), ast);
        return ast.size() ? ast.at(0) : Stmt{Node::Line, 0, 0, nullptr};
    }
}

ZTEST(gcode_ngc, test_oword_parse)
{
    const char *error;
    Context ctx{&g_params, nullptr, DU_PER_MM};
    Stmt call = parsedLine("O<Probe Z> call [1] [-1 * 2]", error);
    zassert_is_null(error);
    zassert_equal(call.kind, Node::Call);
    zassert_str_equal(call.label(), "probez");
    const uint8_t *p = call.fields();
    zassert_equal(*p++, 2);
    double v = 0;
    zassert_is_null(evalOperand(p, ctx, v));
    zassert_within(v, 1.0, 1e-9);
    zassert_is_null(evalOperand(p, ctx, v));
    zassert_within(v, -2.0, 1e-9);
    Stmt ifLine = parsedLine("N10 o100 if [1]", error);
    zassert_is_null(error);
    zassert_equal(ifLine.kind, Node::If);
    zassert_str_equal(ifLine.label(), "100");
    zassert_equal(parsedLine("o101 endwhile (done)", error).kind, Node::Endwhile);
    zassert_is_null(error);
    zassert_equal(parsedLine("G0 X1", error).kind, Node::Line);
    zassert_str_equal(parsedLine("o100 if", error).label(), "100");
    zassert_str_equal(error, "O-word needs a value");
    parsedLine("o100 elseif [1]", error);
    zassert_str_equal(error, "unsupported O-word");
    parsedLine("G0 o100 endif", error);
    zassert_str_equal(error, "O-word not first");
}

ZTEST(gcode_ngc, test_flow)
{
    Collect sink;
    const char *text = "#1 = 0\n"
                       "o1 while [#1 LT 3]\n"
                       "  o2 if [#1 EQ 1]\n"
                       "    G0 Z1\n"
                       "  o2 else\n"
                       "    G0 Z2\n"
                       "  o2 endif\n"
                       "  #1 = [#1 + 1]\n"
                       "o1 endwhile\n"
                       "o3 repeat [2]\n"
                       "  #1 = [#1 + 1]\n"
                       "  G0 X#1\n"
                       "o3 endrepeat\n"
                       "o4 repeat [0]\n"
                       "  G0 X9\n"
                       "o4 endrepeat\n";
    zassert_is_null(run(text, sink));
    zassert_equal(sink.count, 5);
    zassert_equal(sink.steps[0].zDu, 2 * DU_PER_MM);
    zassert_equal(sink.steps[1].zDu, DU_PER_MM);
    zassert_equal(sink.steps[1].line, 4);
    zassert_equal(sink.steps[2].zDu, 2 * DU_PER_MM);
    zassert_equal(sink.steps[3].xDu, 4 * DU_PER_MM);
    zassert_equal(sink.steps[4].xDu, 5 * DU_PER_MM);
}

ZTEST(gcode_ngc, test_subs_and_routines)
{
    Collect sink;
    static const char BACK[] = "o<back> sub\nG91 G0 Z#1\nG90\no<back> endsub\n";
    static const RoutineText ROUTINE_TEXTS[] = {{"back", BACK, sizeof(BACK) - 1}};
    static Routines routines(ROUTINE_TEXTS, 1);
    const char *text = "o<twice> sub\n"
                       "  G0 Z[#1 * 2]\n"
                       "  o<back> call [-1]\n"
                       "o<twice> endsub\n"
                       "G0 X1\n"
                       "o<twice> call [3]\n"
                       "G0 X#1\n";
    zassert_is_null(run(text, sink, nullptr, &routines));
    zassert_equal(sink.count, 4);
    zassert_equal(sink.steps[1].zDu, 6 * DU_PER_MM);
    zassert_equal(sink.steps[2].zDu, 5 * DU_PER_MM);
    zassert_equal(sink.steps[2].line, 2);
    // Locals of the sub are gone after it returns.
    zassert_equal(sink.steps[3].xDu, 0);
    zassert_str_equal(run("o<none> call\n", sink, nullptr, &routines), "unknown routine");
}

ZTEST(gcode_ngc, test_probe_results)
{
    Collect sink;
    const char *text = "G38.2 Z-4 F10\n"
                       "G0 X[#5063 * 2] Z#5070\n";
    zassert_is_null(run(text, sink));
    zassert_equal(sink.steps[0].kind, StepKind::Probe);
    zassert_equal(sink.steps[1].xDu, -8 * DU_PER_MM);
    zassert_equal(sink.steps[1].zDu, DU_PER_MM);
}

ZTEST(gcode_ngc, test_abort)
{
    Collect sink;
    Source source;
    source.contact = 1;
    const char *err = run("o1 if [#<_probe_contact>]\n(ABORT, contact not lost)\no1 endif\nG0 X1\n", sink, &source);
    zassert_not_null(err);
    zassert_str_equal(err, "contact not lost");
    zassert_equal(sink.count, 0);
}

ZTEST(gcode_ngc, test_parse_matches_blocks)
{
    uint32_t line;
    zassert_is_null(parseError("o<a> sub\no1 if [1]\no1 else\no1 endif\no<a> endsub\no<a> call\n", line));
    zassert_str_equal(parseError("G0 X1\no1 while [1]\nG0 X2\n", line), "O-word not closed");
    zassert_equal(line, 2);
    zassert_str_equal(parseError("o1 if [1]\no2 while [1]\no1 endif\no2 endwhile\n", line), "unmatched O-word");
    zassert_equal(line, 3);
    zassert_str_equal(parseError("o1 if [1]\no<a> sub\no<a> endsub\no1 endif\n", line), "sub inside a block");
    zassert_equal(line, 2);
    zassert_str_equal(parseError("o1 if [1]\no1 else\no1 else\no1 endif\n", line), "unmatched else");
    zassert_equal(line, 3);
    zassert_str_equal(parseError("G0 X1\nG0 X[1 +\n", line), "malformed word");
    zassert_equal(line, 2);
}

ZTEST(gcode_ngc, test_validate_counts)
{
    Dialect &dialect = *find("linuxcnc");
    const char *loop = "o1 repeat [3]\nG0 X1\nG0 X0\no1 endrepeat\n";
    static uint8_t mem[4096];
    static Ast ast;
    ast.init(mem, sizeof(mem));
    GcodeMeta::ValidateResult r = GcodeMeta::validateProgram(loop, strlen(loop), dialect, ast);
    zassert_true(r.ok);
    zassert_true(r.stepsKnown);
    zassert_equal(r.steps, 6);

    const char *probe = "G0 X1\nG38.2 Z-1 F10\nG0 X#5061\n";
    r = GcodeMeta::validateProgram(probe, strlen(probe), dialect, ast);
    zassert_true(r.ok);
    zassert_false(r.stepsKnown);

    const char *call = "G0 X1\no<elsewhere> call\n";
    r = GcodeMeta::validateProgram(call, strlen(call), dialect, ast);
    zassert_true(r.ok);
    zassert_false(r.stepsKnown);

    const char *routine = "o<r> sub\nG0 X1\no<r> endsub\n";
    r = GcodeMeta::validateProgram(routine, strlen(routine), *find(ROUTINE_DIALECT), ast);
    zassert_true(r.ok);
    zassert_false(r.stepsKnown);
}

namespace
{
    const char PROBE_NGC[] = {
#include "routine_probe.inc"
    };

    struct ProbeSettings : ParamSource
    {
        bool get(const char *name, double &value, bool &length, bool &live) override
        {
            struct Entry
            {
                const char *name;
                double du;
            };
            static const Entry ENTRIES[] = {
                {"_probe_dst", 10 * DU_PER_MM},
                {"_probe_back_off", DU_PER_MM},
                {"_probe_feed", 30 * DU_PER_MM},
                {"_reprobe_feed", 10 * DU_PER_MM},
                {"_probe_offset", 2 * DU_PER_MM},
            };
            live = false;
            length = true;
            for (const Entry &e : ENTRIES) {
                if (!strcmp(name, e.name)) {
                    value = e.du;
                    return true;
                }
            }
            if (!strcmp(name, "_probe_contact")) {
                value = 0;
                length = false;
                live = true;
                return true;
            }
            return false;
        }
    };

}

ZTEST(gcode_ngc, test_builtin_probe)
{
    static const RoutineText ROUTINE_TEXTS[] = {{"probe", PROBE_NGC, sizeof(PROBE_NGC)}};
    static Routines routines(ROUTINE_TEXTS, 1);
    static Program program;
    ProbeSettings settings;
    Collect sink;
    const char *call = "o<probe> call [0] [-1]";
    const char *error;
    uint32_t line;
    Ast &ast = parsed(call, error, line);
    zassert_is_null(error);
    g_params.clear();
    program.begin({find("linuxcnc"), &g_params, &settings, &routines, false}, ast, 0, 0);
    // Each touch trips 3 mm short of its target.
    while (true) {
        size_t before = sink.count;
        Program::Status s = program.next(sink, 1000);
        zassert_not_equal(s, Program::Status::Error, "%s line %u: %s", program.errorRoutine(), program.errorLine(),
                          program.error() ? program.error() : "");
        if (s == Program::Status::End) {
            break;
        }
        Step &last = sink.steps[sink.count - 1];
        if (sink.count > before && last.kind == StepKind::Probe) {
            int32_t trip = last.zDu + 3 * DU_PER_MM;
            program.probeDone(trip, 0, trip, 0, true, trip);
            last.zDu = trip;
        }
    }
    zassert_equal(sink.count, 5);
    zassert_equal(sink.steps[0].kind, StepKind::Probe);
    zassert_equal(sink.steps[0].zDu, -7 * DU_PER_MM);
    zassert_equal(sink.steps[0].feed, 30 * DU_PER_MM);
    zassert_equal(sink.steps[1].kind, StepKind::Feed);
    zassert_equal(sink.steps[1].zDu, -6 * DU_PER_MM);
    zassert_equal(sink.steps[1].xDu, 0);
    zassert_equal(sink.steps[2].kind, StepKind::Probe);
    zassert_equal(sink.steps[2].zDu, -6 * DU_PER_MM - 3 * DU_PER_MM / 2 + 3 * DU_PER_MM);
    zassert_equal(sink.steps[3].kind, StepKind::Feed);
    zassert_equal(sink.steps[4].kind, StepKind::SetPosition);
    zassert_equal(sink.steps[4].axes, AXIS_Z);
    zassert_equal(sink.steps[4].zDu, 3 * DU_PER_MM);
}

namespace
{
    const char ZERO_NGC[] = {
#include "routine_zero.inc"
    };
    const char BACKLASH_NGC[] = {
#include "routine_backlash.inc"
    };

    const RoutineText BUILT_INS[] = {
        {"zero", ZERO_NGC, sizeof(ZERO_NGC)},
        {"backlash", BACKLASH_NGC, sizeof(BACKLASH_NGC)},
    };

    struct Prints : PrintSink
    {
        char last[128] = "";
        void print(const char *text) override
        {
            strncpy(last, text, sizeof(last) - 1);
        }
    };
}

ZTEST(gcode_ngc, test_builtin_zero)
{
    static Program program;
    static Routines routines(BUILT_INS, 2);
    Collect sink;
    const char *call = "o<zero> call [1] [1]";
    const char *error;
    uint32_t line;
    Ast &ast = parsed(call, error, line);
    zassert_is_null(error);
    g_params.clear();
    Source source;
    program.begin({find("linuxcnc"), &g_params, &source, &routines, false}, ast, 5 * DU_PER_MM, 2 * DU_PER_MM);
    while (program.next(sink, 1000) == Program::Status::Steps) {
    }
    zassert_equal(sink.count, 2);
    zassert_equal(sink.steps[0].zDu, 0);
    zassert_equal(sink.steps[0].xDu, 2 * DU_PER_MM);
    zassert_equal(sink.steps[1].xDu, 0);
    zassert_str_equal(program.message(), "position");

    Collect skipped;
    source.hasX = 0;
    g_params.clear();
    program.begin({find("linuxcnc"), &g_params, &source, &routines, false}, ast, 5 * DU_PER_MM, 2 * DU_PER_MM);
    while (program.next(skipped, 1000) == Program::Status::Steps) {
    }
    zassert_equal(skipped.count, 1);
}

namespace
{
    Program::Status runPrint(const char *text, Prints &prints, const char *&error)
    {
        static Program program;
        Collect sink;
        const char *parseFailure;
        uint32_t line;
        Ast &ast = parsed(text, parseFailure, line);
        zassert_is_null(parseFailure);
        g_params.clear();
        g_params.setNumbered(1, 2.5);
        program.begin({find("linuxcnc"), &g_params, nullptr, nullptr, false, &prints}, ast, 0, 0);
        Program::Status status;
        while ((status = program.next(sink, 1000)) == Program::Status::Steps) {
        }
        error = program.error();
        return status;
    }
}

ZTEST(gcode_ngc, test_print_formats_supported_parameters)
{
    Prints prints;
    const char *error = nullptr;
    zassert_not_equal(runPrint("(PRINT, a #1)\n", prints, error), Program::Status::Error);
    zassert_str_equal(prints.last, "a 2.500000");
}

ZTEST(gcode_ngc, test_print_unsupported_parameter_is_job_error)
{
    Prints prints;
    const char *error = nullptr;
    zassert_equal(runPrint("(PRINT, x #5241)\n", prints, error), Program::Status::Error);
    zassert_str_equal(error, "unsupported parameter");
    zassert_str_equal(prints.last, "");
}

ZTEST(gcode_ngc, test_print_undefined_named_parameter_is_job_error)
{
    Prints prints;
    const char *error = nullptr;
    zassert_equal(runPrint("(PRINT, x #<nope>)\n", prints, error), Program::Status::Error);
    zassert_str_equal(error, "undefined parameter");
    zassert_str_equal(prints.last, "");
}

ZTEST(gcode_ngc, test_builtin_backlash)
{
    static Program program;
    static Routines routines(BUILT_INS, 2);
    ProbeSettings settings;
    Prints prints;
    Collect sink;
    const char *call = "o<backlash> call [1] [-1] [2]";
    const char *error;
    uint32_t line;
    Ast &ast = parsed(call, error, line);
    zassert_is_null(error);
    g_params.clear();
    Program::Setup setup = {find("linuxcnc"), &g_params, &settings, &routines, false, &prints};
    program.begin(setup, ast, 0, 0);
    // Touches trip at their target. The motor travels 0.02 mm, then 0.04 mm,
    // more than the work position to open the contact.
    int32_t motor = 0;
    size_t releases = 0;
    while (true) {
        size_t before = sink.count;
        Program::Status s = program.next(sink, 1000);
        zassert_not_equal(s, Program::Status::Error, "%s line %u: %s", program.errorRoutine(), program.errorLine(),
                          program.error() ? program.error() : "");
        if (s == Program::Status::End) {
            break;
        }
        const Step &last = sink.steps[sink.count - 1];
        if (sink.count > before && last.kind == StepKind::Probe) {
            if (last.probe & PROBE_AWAY) {
                releases++;
                motor += (int32_t)(releases * 200);
            } else {
                motor = last.xDu;
            }
            program.probeDone(last.zDu, last.xDu, last.zDu, last.xDu, true, motor);
        }
    }
    zassert_equal(sink.count, 6);
    zassert_equal(sink.steps[0].xDu, -10 * DU_PER_MM);
    zassert_equal(sink.steps[1].probe, PROBE_AWAY);
    zassert_equal(sink.steps[1].xDu, -9 * DU_PER_MM);
    zassert_equal(sink.steps[3].xDu, -8 * DU_PER_MM - 3 * DU_PER_MM / 2);
    zassert_equal(sink.steps[3].feed, 10 * DU_PER_MM);
    zassert_str_equal(prints.last, "backlash 0.030000");
}

ZTEST(gcode_ngc, test_spaces_have_no_meaning)
{
    Context ctx{&g_params, nullptr, DU_PER_MM};
    zassert_is_null(GcodeTest::evalText("G1 X1 2.5 Z - 3 F 1 0 0", ctx, g_values));
    zassert_equal(g_values.words.count, 4);
    zassert_within(g_values.words.words[1].value, 12.5, 1e-9);
    zassert_within(g_values.words.words[2].value, -3.0, 1e-9);
    zassert_within(g_values.words.words[3].value, 100.0, 1e-9);
    zassert_is_null(GcodeTest::evalText("#<My  Long Name> = [1 2 + 3]", ctx, g_values));
    zassert_is_null(applyAssigns(g_values, g_params, nullptr));
    zassert_within(namedValue("mylongname"), 15.0, 1e-9);
}

ZTEST(gcode_ngc, test_arena_full)
{
    static uint8_t mem[64];
    static Ast ast;
    ast.init(mem, sizeof(mem));
    const char *text = "G1 X10.123 Z-12.456 F100\nG1 X10.123 Z-12.456 F100\nG1 X10.123 Z-12.456 F100\n";
    uint32_t line = 0;
    zassert_str_equal(parse(text, strlen(text), ast, line), "program too complex");
    zassert_equal(line, 3);
    ast.init(mem, sizeof(mem));
    zassert_is_null(parse(text, 50, ast, line));
}

ZTEST(gcode_ngc, test_loop_body_runs_from_the_parsed_program)
{
    Collect sink;
    const char *text = "#<count> = 0\n"
                       "o1 while [#<count> LT 5000]\n"
                       "  #<count> = [#<count> + 1]\n"
                       "  G0 X[#<count> MOD 7]\n"
                       "o1 endwhile\n"
                       "#<sum> = 0\n"
                       "o2 repeat [100000]\n"
                       "  #<sum> = [#<sum> + 2]\n"
                       "o2 endrepeat\n";
    const char *error;
    uint32_t line;
    uint32_t size = parsed(text, error, line).size();
    zassert_is_null(error);
    zassert_is_null(run(text, sink));
    zassert_equal(sink.total, 5000);
    zassert_within(namedValue("count"), 5000.0, 1e-9);
    zassert_within(namedValue("sum"), 200000.0, 1e-9);
    zassert_equal(parsed(text, error, line).size(), size);
}

namespace
{
    // count nested blocks, each with its own label.
    size_t nestedIfs(char *text, size_t blocks)
    {
        size_t n = 0;
        for (size_t i = 0; i < blocks; i++) {
            n += (size_t)sprintf(text + n, "o%u if [1]\n", (unsigned)i + 1);
        }
        n += (size_t)sprintf(text + n, "G0 X1\n");
        for (size_t i = blocks; i > 0; i--) {
            n += (size_t)sprintf(text + n, "o%u endif\n", (unsigned)i);
        }
        return n;
    }

    void nestedBrackets(char *text, size_t depth)
    {
        size_t n = (size_t)sprintf(text, "G0 X");
        memset(text + n, '[', depth);
        n += depth;
        text[n++] = '1';
        memset(text + n, ']', depth);
        text[n + depth] = '\0';
    }
}

ZTEST(gcode_ngc, test_nesting_limits)
{
    static char text[2048];
    uint32_t line;
    nestedIfs(text, BLOCK_DEPTH);
    zassert_is_null(parseError(text, line));
    nestedIfs(text, BLOCK_DEPTH + 1);
    zassert_str_equal(parseError(text, line), "blocks too deep");
    zassert_equal(line, BLOCK_DEPTH + 1);

    nestedBrackets(text, EXPR_DEPTH);
    zassert_is_null(parseError(text, line));
    nestedBrackets(text, EXPR_DEPTH + 1);
    zassert_str_equal(parseError(text, line), "expression too deep");
    size_t n = (size_t)sprintf(text, "G0 X[1");
    for (int i = 0; i < 40; i++) {
        n += (size_t)sprintf(text + n, "+%d", i % 10);
    }
    sprintf(text + n, "]");
    zassert_is_null(parseError(text, line));

    Collect sink;
    zassert_str_equal(run("o<r> sub\no<r> call\no<r> endsub\no<r> call\n", sink), "calls too deep");
    zassert_is_null(run("o<r> sub\nG0 X1\no<r> endsub\n", sink));
}

ZTEST(gcode_ngc, test_memory_per_text)
{
    static char text[64 * 1024];
    const char *plain = "G1 X10.123 Z-12.456 F100\n";
    size_t n = 0;
    while (n + strlen(plain) < sizeof(text) / 2) {
        n += (size_t)sprintf(text + n, "%s", plain);
    }
    const char *error;
    uint32_t line;
    Ast &ast = parsed(text, error, line);
    zassert_is_null(error);
    zassert_true((size_t)ast.size() * 10 <= n * 18, "%u bytes for %u", (unsigned)ast.size(), (unsigned)n);

    n = 0;
    const char *mixed = "N10 G1 X[#<radius> * 2] Z-#1 F[100 + 5] (MSG, cut)\n";
    while (n + strlen(mixed) < sizeof(text) / 2) {
        n += (size_t)sprintf(text + n, "%s", mixed);
    }
    Ast &mixedAst = parsed(text, error, line);
    zassert_is_null(error);
    zassert_true(mixedAst.size() <= n * 2, "%u bytes for %u", (unsigned)mixedAst.size(), (unsigned)n);
}
