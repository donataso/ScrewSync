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
#include <math.h>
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

        void use(const RoutineText *texts, size_t count)
        {
            texts_ = texts;
            count_ = count;
        }

        size_t finds = 0;

        const Ast *find(const char *label, const char *&) override
        {
            finds++;
            for (size_t i = 0; i < count_; i++) {
                if (!strcmp(texts_[i].label, label)) {
                    asts_[i].init(mem_[i], sizeof(mem_[i]));
                    uint32_t line;
                    zassert_is_null(parse(texts_[i].text, texts_[i].len, asts_[i], line, false), "line %u", line);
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

    Ast &parsed(const char *text, const char *&error, uint32_t &line, bool endRequired = false)
    {
        static uint8_t mem[256 * 1024];
        static Ast ast;
        ast.init(mem, sizeof(mem));
        error = parse(text, strlen(text), ast, line, endRequired);
        return ast;
    }

    // Runs to the end; probe steps trip at their target.
    const char *run(const char *text, Collect &sink, Source *source = nullptr, RoutineSource *routines = nullptr, bool endRequired = false)
    {
        static Program program;
        const char *error;
        uint32_t line;
        Ast &ast = parsed(text, error, line, endRequired);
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

    const char *parseError(const char *text, uint32_t &line, bool endRequired = false)
    {
        const char *error;
        parsed(text, error, line, endRequired);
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
    zassert_equal(*p++, 0);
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
    parsedLine("o100 foo [1]", error);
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
    const char *loop = "o1 repeat [3]\nG0 X1\nG0 X0\no1 endrepeat\nM2\n";
    static uint8_t mem[4096];
    static Ast ast;
    ast.init(mem, sizeof(mem));
    GcodeMeta::ValidateResult r = GcodeMeta::validateProgram(loop, strlen(loop), dialect, ast);
    zassert_true(r.ok);
    zassert_true(r.stepsKnown);
    zassert_equal(r.steps, 6);

    const char *probe = "G0 X1\nG38.2 Z-1 F10\nG0 X#5061\nM2\n";
    r = GcodeMeta::validateProgram(probe, strlen(probe), dialect, ast);
    zassert_true(r.ok);
    zassert_false(r.stepsKnown);

    const char *call = "G0 X1\no<elsewhere> call\nM2\n";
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
    static uint8_t mem[560];
    static Ast ast;
    ast.init(mem, sizeof(mem));
    const char *text = "G1 X10.123 Z-12.456 F100\nG1 X10.123 Z-12.456 F100\nG1 X10.123 Z-12.456 F100\n";
    uint32_t line = 0;
    zassert_str_equal(parse(text, strlen(text), ast, line, false), "program too complex");
    zassert_equal(line, 2);
    ast.init(mem, sizeof(mem));
    zassert_is_null(parse(text, 25, ast, line, false));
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

namespace
{
    int32_t mm(int32_t value)
    {
        return value * DU_PER_MM;
    }

    const char *runWith(const char *text, Collect &sink, const RoutineText *texts, size_t count)
    {
        static Routines routines(nullptr, 0);
        routines.use(texts, count);
        return run(text, sink, nullptr, &routines);
    }
}

ZTEST(gcode_ngc, test_elseif_selects_one_branch)
{
    const char *chain = "#1 = %d\n"
                        "o1 if [#1 EQ 1]\n"
                        "  G0 X1\n"
                        "o1 elseif [#1 EQ 2]\n"
                        "  G0 X2\n"
                        "o1 elseif [#1 EQ 2]\n"
                        "  G0 X3\n"
                        "o1 else\n"
                        "  G0 X4\n"
                        "o1 endif\n";
    int expected[] = {1, 2, 4};
    int input[] = {1, 2, 9};
    for (size_t i = 0; i < 3; i++) {
        char text[256];
        snprintf(text, sizeof(text), chain, input[i]);
        Collect sink;
        zassert_is_null(run(text, sink));
        zassert_equal(sink.count, 1);
        zassert_equal(sink.steps[0].xDu, mm(expected[i]));
    }
    Collect none;
    zassert_is_null(run("#1 = 9\no1 if [0]\no1 elseif [#1 EQ 1]\nG0 X1\no1 endif\n", none));
    zassert_equal(none.count, 0);
}

ZTEST(gcode_ngc, test_elseif_conditions_are_all_evaluated)
{
    Collect sink;
    zassert_str_equal(run("o1 if [1]\nG0 X1\no1 elseif [1 / 0]\nG0 X2\no1 endif\n", sink), "division by zero");
    zassert_equal(sink.count, 1);
    Collect later;
    zassert_str_equal(run("o1 if [0]\no1 elseif [1]\nG0 X1\no1 elseif [1 / 0]\nG0 X2\no1 endif\n", later), "division by zero");
    zassert_equal(later.count, 1);
    uint32_t line;
    zassert_str_equal(parseError("o1 if [1]\no1 else\no1 elseif [1]\no1 endif\n", line), "unmatched elseif");
    zassert_equal(line, 3);
    zassert_str_equal(parseError("o1 elseif [1]\n", line), "unmatched elseif");
    zassert_str_equal(parseError("o1 if [1]\no1 elseif\no1 endif\n", line), "O-word needs a value");
}

ZTEST(gcode_ngc, test_do_while_runs_the_body_first)
{
    Collect sink;
    zassert_is_null(run("#<n> = 0\no1 do\n#<n> = [#<n> + 1]\nG0 X#<n>\no1 while [#<n> LT 3]\n", sink));
    zassert_equal(sink.count, 3);
    zassert_equal(sink.steps[2].xDu, mm(3));
    Collect once;
    zassert_is_null(run("#<n> = 5\no1 do\nG0 X#<n>\no1 while [#<n> LT 3]\n", once));
    zassert_equal(once.count, 1);
    uint32_t line;
    zassert_str_equal(parseError("o1 do\no2 while [1]\n", line), "O-word not closed");
    zassert_equal(line, 2);
    zassert_str_equal(parseError("o1 do\no1 endwhile\n", line), "unmatched O-word");
    zassert_str_equal(parseError("o1 while [1]\no1 while [1]\no1 endwhile\n", line), "label already used");
}

ZTEST(gcode_ngc, test_labels_are_used_once_per_scope)
{
    uint32_t line;
    zassert_str_equal(parseError("o1 do\no1 while [0]\no1 do\no1 while [0]\n", line), "label already used");
    zassert_equal(line, 3);
    zassert_str_equal(parseError("o1 while [0]\no1 endwhile\no1 while [0]\no1 endwhile\n", line), "label already used");
    zassert_str_equal(parseError("o1 if [0]\no1 endif\no1 repeat [1]\no1 endrepeat\n", line), "label already used");
    zassert_str_equal(parseError("o<A b> if [0]\no<ab> endif\no<AB> if [0]\no<ab> endif\n", line), "label already used");
    zassert_is_null(parseError("o1 if [0]\no1 endif\no<a> sub\no1 if [0]\no1 endif\no<a> endsub\no<b> sub\no1 if [0]\no1 endif\no<b> endsub\n", line));
    zassert_is_null(parseError("o100 if [0]\no<100> endif\n", line));
    zassert_is_null(parseError("o0100 if [0]\no<100> endif\n", line));
    zassert_str_equal(parseError("o<a> sub\no<a> endsub\no<a> sub\no<a> endsub\n", line), "sub already defined");
    zassert_equal(line, 3);
    static char text[8192];
    size_t n = 0;
    for (size_t i = 0; i <= SUB_MAX; i++) {
        n += (size_t)sprintf(text + n, "o<s%u> sub\no<s%u> endsub\n", (unsigned)i, (unsigned)i);
    }
    zassert_str_equal(parseError(text, line), "too many subs");
}

ZTEST(gcode_ngc, test_break_and_continue)
{
    Collect sink;
    const char *whileLoop = "#<n> = 0\n"
                            "o1 while [1]\n"
                            "  #<n> = [#<n> + 1]\n"
                            "  o2 if [#<n> EQ 2]\n"
                            "    o1 continue\n"
                            "  o2 endif\n"
                            "  o3 if [#<n> GT 4]\n"
                            "    o1 break\n"
                            "  o3 endif\n"
                            "  G0 X#<n>\n"
                            "o1 endwhile\n"
                            "G0 X9\n";
    zassert_is_null(run(whileLoop, sink));
    zassert_equal(sink.count, 4);
    zassert_equal(sink.steps[0].xDu, mm(1));
    zassert_equal(sink.steps[1].xDu, mm(3));
    zassert_equal(sink.steps[2].xDu, mm(4));
    zassert_equal(sink.steps[3].xDu, mm(9));

    Collect doLoop;
    const char *doText = "#<n> = 0\n"
                         "o1 do\n"
                         "  #<n> = [#<n> + 1]\n"
                         "  o2 if [#<n> LT 3]\n"
                         "    o1 continue\n"
                         "  o2 endif\n"
                         "  G0 X#<n>\n"
                         "  o3 if [#<n> EQ 4]\n"
                         "    o1 break\n"
                         "  o3 endif\n"
                         "o1 while [#<n> LT 6]\n"
                         "G0 X9\n";
    zassert_is_null(run(doText, doLoop));
    zassert_equal(doLoop.count, 3);
    zassert_equal(doLoop.steps[0].xDu, mm(3));
    zassert_equal(doLoop.steps[1].xDu, mm(4));
    zassert_equal(doLoop.steps[2].xDu, mm(9));

    uint32_t line;
    zassert_str_equal(parseError("o1 repeat [2]\no1 break\no1 endrepeat\n", line), "no matching while or do");
    zassert_str_equal(parseError("o1 if [1]\no1 continue\no1 endif\n", line), "no matching while or do");
    zassert_str_equal(parseError("G0 X1\no9 break\n", line), "no matching while or do");
    zassert_equal(line, 2);
    zassert_str_equal(parseError("o1 while [1]\no1 endwhile\no1 break\n", line), "no matching while or do");
    zassert_str_equal(parseError("o1 while [1]\no1 break [1]\no1 endwhile\n", line), "unexpected O-word value");
}

ZTEST(gcode_ngc, test_leaving_a_repeat_drops_its_count)
{
    Collect sink;
    const char *text = "#<n> = 0\n"
                       "#<k> = 0\n"
                       "o1 while [#<n> LT 2]\n"
                       "  #<n> = [#<n> + 1]\n"
                       "  o2 repeat [3]\n"
                       "    o3 if [#<n> EQ 1]\n"
                       "      o1 continue\n"
                       "    o3 endif\n"
                       "    #<k> = [#<k> + 1]\n"
                       "    G0 X#<k>\n"
                       "  o2 endrepeat\n"
                       "o1 endwhile\n";
    zassert_is_null(run(text, sink));
    zassert_equal(sink.count, 3);
    Collect broken;
    const char *breakText = "o1 while [1]\n"
                            "  o2 repeat [5]\n"
                            "    o3 repeat [5]\n"
                            "      o1 break\n"
                            "    o3 endrepeat\n"
                            "  o2 endrepeat\n"
                            "o1 endwhile\n"
                            "#<k> = 0\n"
                            "o4 repeat [2]\n"
                            "  #<k> = [#<k> + 1]\n"
                            "  G0 X#<k>\n"
                            "o4 endrepeat\n";
    zassert_is_null(run(breakText, broken));
    zassert_equal(broken.count, 2);
}

ZTEST(gcode_ngc, test_repeat_count_rounds_ties_to_even)
{
    double counts[] = {2.5, 3.5, 0.5, 1.5, -1, 0, 2};
    size_t expected[] = {2, 4, 0, 2, 0, 0, 2};
    for (size_t i = 0; i < 7; i++) {
        char text[128];
        snprintf(text, sizeof(text), "#<k> = 0\no1 repeat [%s%f]\n#<k> = [#<k> + 1]\nG0 X#<k>\no1 endrepeat\n", counts[i] < 0 ? "0 - " : "", fabs(counts[i]));
        Collect sink;
        zassert_is_null(run(text, sink));
        zassert_equal(sink.total, expected[i], "%f", counts[i]);
    }
}

ZTEST(gcode_ngc, test_return_values)
{
    Collect sink;
    const char *text = "o<f> sub\n"
                       "  o1 if [#1 GT 0]\n"
                       "    o<f> return [#1 * 2]\n"
                       "  o1 endif\n"
                       "o<f> endsub [-1]\n"
                       "o<f> call [4]\n"
                       "G0 X#<_value>\n"
                       "G0 X#<_value_returned>\n"
                       "o<f> call [0]\n"
                       "G0 X#<_value>\n"
                       "o<g> sub\n"
                       "o<g> endsub\n"
                       "o<g> call\n"
                       "G0 X[#<_value> + #<_value_returned>]\n";
    zassert_is_null(run(text, sink));
    zassert_equal(sink.count, 4);
    zassert_equal(sink.steps[0].xDu, mm(8));
    zassert_equal(sink.steps[1].xDu, mm(1));
    zassert_equal(sink.steps[2].xDu, mm(-1));
    zassert_equal(sink.steps[3].xDu, 0);
    Collect kept;
    zassert_is_null(run("o<a> sub\no<a> endsub [5]\no<b> sub\nG0 X#<_value>\no<b> endsub\no<a> call\no<b> call\n", kept));
    zassert_equal(kept.steps[0].xDu, mm(5));
    Collect written;
    zassert_str_equal(run("#<_value> = 1\n", written), "read-only parameter");
    zassert_str_equal(run("#<_value_returned> = 1\n", written), "read-only parameter");
    uint32_t line;
    zassert_str_equal(parseError("G0 X1\no<f> return\n", line), "return outside a sub");
    zassert_equal(line, 2);
    zassert_is_null(parseError("o<a> sub\no<b> return\no<a> endsub\n", line));
    zassert_str_equal(parseError("o<a> sub\no<a> return [1] [2]\no<a> endsub\n", line), "too many arguments");
    zassert_is_null(parseError("o<a> sub\no1 if [1]\no<a> return\no1 endif\no<a> endsub\n", line));
    Collect other;
    zassert_is_null(run("o<a> sub\no<b> return [1 / 0]\nG0 X1\no<a> endsub\nG0 Z1\n", other));
    zassert_equal(other.count, 1);
    Collect early;
    zassert_is_null(run("o<a> sub\nG0 X1\no<z> return\nG0 X2\no<a> endsub\no<a> call\nG0 Z1\n", early));
    zassert_equal(early.count, 2);
    zassert_equal(early.steps[0].xDu, mm(1));
    zassert_str_equal(run("o<a> sub\no<b> return [1 / 0]\no<a> endsub\no<a> call\n", early), "division by zero");
}

ZTEST(gcode_ngc, test_return_values_are_read_when_main_passes_a_sub)
{
    Collect sink;
    zassert_is_null(run("o<f> sub\no<f> return [2]\no<f> endsub [3]\nG0 X#<_value>\n", sink));
    zassert_equal(sink.steps[0].xDu, mm(3));
    Collect error;
    zassert_str_equal(run("G0 X1\no<f> sub\no<f> endsub [1 / 0]\n", error), "division by zero");
    zassert_equal(error.count, 1);
    Collect inner;
    zassert_is_null(run("o<f> sub\no<f> return [#<nope>]\no<f> endsub\n", inner));
    zassert_str_equal(run("o<f> sub\no<f> return [#<nope>]\no<f> endsub\no<f> call\n", inner), "undefined parameter");
}

ZTEST(gcode_ngc, test_indirect_call_and_numeric_labels)
{
    Collect sink;
    const char *text = "o<2> sub\n"
                       "  G0 X#1\n"
                       "o<2> endsub\n"
                       "o<100> sub\n"
                       "  G0 Z#1\n"
                       "o<100> endsub\n"
                       "#1 = 1\n"
                       "o[#1 + 1] call [3]\n"
                       "o0100 call [1]\n"
                       "o[99.99995] call [2]\n"
                       "o2 call [4]\n"
                       "o[2.00005] call [5]\n";
    zassert_is_null(run(text, sink));
    zassert_equal(sink.count, 5);
    zassert_equal(sink.steps[0].xDu, mm(3));
    zassert_equal(sink.steps[1].zDu, mm(1));
    zassert_equal(sink.steps[2].zDu, mm(2));
    zassert_equal(sink.steps[3].xDu, mm(4));
    zassert_equal(sink.steps[4].xDu, mm(5));
    Collect bad;
    zassert_str_equal(run("o[1.5] call\n", bad), "bad label");
    zassert_str_equal(run("o[7] call\n", bad), "unknown routine");
    zassert_str_equal(run("o[1 / 0] call\n", bad), "division by zero");
    uint32_t line;
    zassert_str_equal(parseError("o[1] if [1]\no[1] endif\n", line), "bad O-word");
    zassert_str_equal(parseError("o[1] sub\n", line), "bad O-word");
    zassert_is_null(parseError("o[1] call [2] [3]\n", line));
    Collect hashed;
    zassert_is_null(run("o<7> sub\nG0 X#1\no<7> endsub\n#<n> = 7\n#2 = 7\no#<n> call [1]\no#2 call [2]\n", hashed));
    zassert_equal(hashed.count, 2);
    zassert_equal(hashed.steps[1].xDu, mm(2));
    zassert_str_equal(parseError("o#1 if [1]\no#1 endif\n", line), "bad O-word");
}

ZTEST(gcode_ngc, test_missing_arguments_are_zero_and_locals_are_restored)
{
    Collect sink;
    zassert_is_null(run("o<s> sub\nG0 X#1 Z#2\no<s> endsub\n#1 = 7\n#2 = 8\no<s> call [5]\nG0 X#1 Z#2\n", sink));
    zassert_equal(sink.steps[0].xDu, mm(5));
    zassert_equal(sink.steps[0].zDu, 0);
    zassert_equal(sink.steps[1].xDu, mm(7));
    zassert_equal(sink.steps[1].zDu, mm(8));
}

ZTEST(gcode_ngc, test_call_depth)
{
    const char *recursion = "#<_d> = 0\n"
                            "o<r> sub\n"
                            "  #<_d> = [#<_d> + 1]\n"
                            "  o1 if [#<_d> LT %d]\n"
                            "    o<r> call\n"
                            "  o1 endif\n"
                            "o<r> endsub\n"
                            "o<r> call\n";
    char text[256];
    Collect sink;
    snprintf(text, sizeof(text), recursion, 9);
    zassert_is_null(run(text, sink));
    snprintf(text, sizeof(text), recursion, 10);
    zassert_str_equal(run(text, sink), "calls too deep");
}

ZTEST(gcode_ngc, test_sub_after_its_call)
{
    Collect sink;
    zassert_is_null(run("o<f> call\nM2\no<f> sub\nG0 X1\no<f> endsub\n", sink));
    zassert_equal(sink.count, 2);
    zassert_equal(sink.steps[0].xDu, mm(1));
    zassert_equal(sink.steps[1].kind, StepKind::End);
    Collect reached;
    zassert_str_equal(run("o<f> call\no<f> sub\nG0 X1\no<f> endsub\n", reached), "sub reached after its call");
    zassert_equal(reached.count, 1);
}

ZTEST(gcode_ngc, test_file_and_sub_resolution)
{
    static const char FILE_F[] = "o<f> sub\nG0 X5\no<f> endsub\n";
    static const RoutineText TEXTS[] = {{"f", FILE_F, sizeof(FILE_F) - 1}};
    Collect later;
    zassert_is_null(runWith("o<f> call\nM2\no<f> sub\nG0 X1\no<f> endsub\n", later, TEXTS, 1));
    zassert_equal(later.steps[0].xDu, mm(5));
    Collect passed;
    zassert_is_null(runWith("o<f> sub\nG0 X1\no<f> endsub\no<f> call\n", passed, TEXTS, 1));
    zassert_equal(passed.steps[0].xDu, mm(1));
    Collect file;
    zassert_is_null(runWith("o<f> call\n", file, TEXTS, 1));
    zassert_equal(file.steps[0].xDu, mm(5));
}

ZTEST(gcode_ngc, test_exists)
{
    Collect sink;
    const char *text = "#<a> = 1\n"
                       "#<e1> = EXISTS[#<a>]\n"
                       "#<e2> = exists[#<nope>]\n"
                       "G0 X#<e1> Z#<e2>\n"
                       "o<s> sub\n"
                       "  #<in> = EXISTS[#<a>]\n"
                       "  #<ing> = EXISTS[#<_g>]\n"
                       "  G0 X#<in> Z#<ing>\n"
                       "o<s> endsub\n"
                       "#<_g> = 3\n"
                       "o<s> call\n";
    zassert_is_null(run(text, sink));
    zassert_equal(sink.steps[0].xDu, mm(1));
    zassert_equal(sink.steps[0].zDu, 0);
    zassert_equal(sink.steps[1].xDu, 0);
    zassert_equal(sink.steps[1].zDu, mm(1));
    uint32_t line;
    zassert_str_equal(parseError("G0 X[EXISTS[#1]]\n", line), "bad expression");
    zassert_str_equal(parseError("G0 X[EXISTS[1]]\n", line), "bad expression");
    zassert_str_equal(parseError("G0 X[EXISTS[#<a> + 1]]\n", line), "bad expression");
    zassert_str_equal(parseError("G0 X[EXISTS #<a>]\n", line), "bad expression");
    zassert_is_null(parseError("#<b> = [1 + EXISTS[#<a>]]\n", line));
}

ZTEST(gcode_ngc, test_comparison_tolerance_and_precedence)
{
    zassert_within(eval("[1 EQ 1.0000005]"), 1.0, 1e-9);
    zassert_within(eval("[1 EQ 1.00001]"), 0.0, 1e-9);
    zassert_within(eval("[1 NE 1.0000005]"), 0.0, 1e-9);
    zassert_within(eval("[1 NE 1.00001]"), 1.0, 1e-9);
    zassert_within(eval("[1 GE 1.0000005]"), 1.0, 1e-9);
    zassert_within(eval("[1 LE 0.9999995]"), 1.0, 1e-9);
    zassert_within(eval("[1 GE 1.00001]"), 0.0, 1e-9);
    zassert_within(eval("[1 GT 1.0000005]"), 0.0, 1e-9);
    zassert_within(eval("[1.0000005 GT 1]"), 1.0, 1e-9);
    zassert_within(eval("[1 LT 1.0000005]"), 1.0, 1e-9);
    zassert_within(eval("[1.0000005 LT 1]"), 0.0, 1e-9);
    zassert_within(eval("[2 ** 3 ** 2]"), 64.0, 1e-9);
    zassert_within(eval("[2 - 3 - 4]"), -5.0, 1e-9);
    zassert_within(eval("[8 / 2 / 2]"), 2.0, 1e-9);
    zassert_within(eval("[-2 ** 2]"), 4.0, 1e-9);
    zassert_within(eval("[-[2] ** 2]"), 4.0, 1e-9);
    zassert_within(eval("[1 OR 0 AND 0]"), 0.0, 1e-9);
    zassert_within(eval("[1 AND 0 OR 1]"), 1.0, 1e-9);
    zassert_within(eval("[1 EQ 1 + 1]"), 0.0, 1e-9);
    zassert_within(eval("[7 MOD -3]"), 1.0, 1e-9);
    zassert_within(eval("[2.5 + ROUND[-2.5]]"), -0.5, 1e-9);
    zassert_str_equal(evalError("[5 MOD 0]"), "division by zero");
}

ZTEST(gcode_ngc, test_parallel_assignments)
{
    Collect sink;
    zassert_str_equal(run("#<a> = 5 #<b> = #<a>\n", sink), "undefined parameter");
    double v;
    zassert_false(g_params.named("a", v));
    zassert_str_equal(run("#<a> = 5 G0 X#<nope>\n#<c> = 1\n", sink), "undefined parameter");
    zassert_false(g_params.named("a", v));
    zassert_false(g_params.named("c", v));
}

ZTEST(gcode_ngc, test_percent_lines)
{
    uint32_t line;
    zassert_is_null(parseError("%\nG0 X1\nM2\n%\nthis is not parsed !!\n", line));
    zassert_is_null(parseError("\n  \n % \nG0 X1\n%\n", line, true));
    zassert_str_equal(parseError("G0 X1\n%\n", line), "unexpected %");
    zassert_equal(line, 2);
    zassert_str_equal(parseError("(note)\n%\nG0 X1\n%\n", line), "unexpected %");
    zassert_is_null(parseError("%\nG0 X1\n%\n%\n", line));
    zassert_str_equal(parseError("% (note)\nG0 X1\nM2\n%\n", line), "malformed word");
    zassert_equal(line, 1);
    zassert_str_equal(parseError("%\nG0 X1\n% x\n", line), "malformed word");
    zassert_equal(line, 3);
    zassert_is_null(parseError("%\nG0 X1\nM2\n", line, true));
    Collect sink;
    zassert_is_null(run("%\nG0 X1\n%\nG0 X2\n", sink));
    zassert_equal(sink.count, 1);
}

ZTEST(gcode_ngc, test_program_needs_an_end)
{
    uint32_t line;
    zassert_str_equal(parseError("G0 X1\n", line, true), "program end missing");
    zassert_equal(line, 0);
    zassert_is_null(parseError("G0 X1\nM2\n", line, true));
    zassert_is_null(parseError("G0 X1\nm30 (done)\n", line, true));
    zassert_is_null(parseError("%\nG0 X1\nM2\n", line, true));
    zassert_str_equal(parseError("%\nG0 X1\n", line, true), "program end missing");
    zassert_is_null(parseError("o1 if [1]\nM2\no1 endif\n", line, true));
    zassert_is_null(parseError("o<s> sub\nM2\no<s> endsub\n", line, true));
    zassert_str_equal(parseError("G0 X1\nM2x\n", line, true), "malformed word");
    zassert_is_null(parseError("G0 X1\n", line, false));
}

ZTEST(gcode_ngc, test_text_after_the_end_is_ignored_but_subs)
{
    uint32_t line;
    zassert_is_null(parseError("M2\nG0 X[1 +\n o1 foo bar\nM2\n(c) ((\n%\n", line, true));
    zassert_is_null(parseError("G0 X1\nM30\no1 if [1]\no1 endif\n#<a> = \n", line, true));
    zassert_str_equal(parseError("M2\no<s> sub\nG0 X[1 +\no<s> endsub\n", line, true), "malformed word");
    zassert_equal(line, 3);
    zassert_str_equal(parseError("M2\nG1 X1 Y\no<s> sub\n", line, true), "O-word not closed");
    zassert_equal(line, 3);
    zassert_is_null(parseError("M2\nn5 o<s> sub\nG0 X1\no<s> endsub\nG0 X[\n", line, true));
    zassert_is_null(parseError("M2\nO <S> SUB\nG0 X1\nO <S> ENDSUB\n", line, true));
    zassert_is_null(parseError("M2\n%\nG0 X[\n", line, true));
    zassert_is_null(parseError("%\nG0 X1\nM2\n%\nG0 X[\n", line, true));
    static char longLine[MAX_LINE_LEN + 8];
    memset(longLine, 'x', sizeof(longLine));
    longLine[sizeof(longLine) - 1] = '\0';
    static char text[256];
    snprintf(text, sizeof(text), "M2\n%s\n", longLine);
    zassert_str_equal(parseError(text, line, true), "line too long");
    zassert_equal(line, 2);
}

ZTEST(gcode_ngc, test_forward_call_to_a_sub_after_the_end)
{
    Collect sink;
    const char *text = "o<f> call [1]\nM2\nthis is [ not ) parsed\no9 endif\no<f> sub\nG0 X#1\no<f> endsub\nM2\n@@\n";
    zassert_is_null(run(text, sink, nullptr, nullptr, true));
    zassert_equal(sink.count, 2);
    zassert_equal(sink.steps[0].xDu, mm(1));
    zassert_equal(sink.steps[1].kind, StepKind::End);
    Collect none;
    zassert_is_null(run("G0 X1\nM2\nG0 X[\n#<x\n", none, nullptr, nullptr, true));
    zassert_equal(none.count, 2);
}

ZTEST(gcode_ngc, test_an_m2_anywhere_is_an_end)
{
    Collect taken;
    zassert_is_null(run("o1 if [1]\nM2\no1 endif\nG0 X1\n", taken, nullptr, nullptr, true));
    zassert_equal(taken.count, 1);
    zassert_equal(taken.steps[0].kind, StepKind::End);
    Collect untaken;
    zassert_str_equal(run("o1 if [0]\nM2\no1 endif\nG0 X1\n", untaken, nullptr, nullptr, true), "program end missing");
    zassert_equal(untaken.count, 1);
    Collect called;
    zassert_is_null(run("o<s> sub\nM30\no<s> endsub\no<s> call\nG0 X1\n", called, nullptr, nullptr, true));
    zassert_equal(called.count, 1);
    zassert_equal(called.steps[0].kind, StepKind::End);
    Collect uncalled;
    zassert_str_equal(run("o<s> sub\nM2\no<s> endsub\nG0 X1\n", uncalled, nullptr, nullptr, true), "program end missing");
    zassert_equal(uncalled.count, 1);
    uint32_t line;
    zassert_str_equal(parseError("G0 X1\n(M2)\n", line, true), "program end missing");
    zassert_equal(line, 0);
}

ZTEST(gcode_ngc, test_numeric_labels_are_read_as_integers)
{
    Collect sink;
    const char *text = "o100.0 sub\nG0 X#1\no100 endsub\no+00100 call [1]\no100.00005 call [2]\no<100> call [3]\no[100] call [4]\n";
    zassert_is_null(run(text, sink));
    zassert_equal(sink.count, 4);
    zassert_equal(sink.steps[3].xDu, mm(4));
    Collect negative;
    zassert_is_null(run("o-5.0 sub\nG0 X#1\no<-5> endsub\no[0 - 5] call [1]\no-5 call [2]\n", negative));
    zassert_equal(negative.count, 2);
    uint32_t line;
    zassert_str_equal(parseError("o100.5 if [1]\no100 endif\n", line), "bad label");
    zassert_equal(line, 1);
    zassert_str_equal(parseError("o100.5 call\n", line), "bad label");
    zassert_is_null(parseError("o99.99995 if [1]\no<100> endif\n", line));
    zassert_str_equal(parseError("o.5 call\n", line), "bad label");
    zassert_str_equal(parseError("o call\n", line), "bad O-word");
    zassert_is_null(parseError("o00100 while [0]\no100 endwhile\n", line));
}

ZTEST(gcode_ngc, test_running_off_the_end_is_an_error)
{
    static Program program;
    const char *error;
    uint32_t line;
    Ast &ast = parsed("G0 X1\n", error, line);
    zassert_is_null(error);
    ast.setEnd(true, false);
    g_params.clear();
    program.begin({find("linuxcnc"), &g_params, nullptr, nullptr, false}, ast, 0, 0);
    Collect sink;
    Program::Status status = Program::Status::Steps;
    while (status == Program::Status::Steps || status == Program::Status::Busy) {
        status = program.next(sink, 100);
    }
    zassert_equal(status, Program::Status::Error);
    zassert_str_equal(program.error(), "program end missing");
    zassert_equal(program.errorLine(), 0);
}

ZTEST(gcode_ngc, test_validation_needs_an_end_for_linuxcnc_programs)
{
    static uint8_t mem[4096];
    static Ast ast;
    ast.init(mem, sizeof(mem));
    GcodeMeta::ValidateResult r = GcodeMeta::validateProgram("G0 X1\n", 6, *find("linuxcnc"), ast);
    zassert_false(r.ok);
    zassert_str_equal(r.error, "program end missing");
    r = GcodeMeta::validateProgram("G0 X1\n", 6, *find("lathecode"), ast);
    zassert_true(r.ok);
    r = GcodeMeta::validateProgram("G0 X1\nM2\n", 9, *find("linuxcnc"), ast);
    zassert_true(r.ok);
}

ZTEST(gcode_ngc, test_undefined_names_in_returns_read_as_zero_when_passing)
{
    const char *text = "o<f> sub\n#<r> = 3\nG0 X#<r>\no<f> endsub [#<r>]\no<f> call\nG0 Z#<_value>\n";
    Collect sink;
    zassert_is_null(run(text, sink));
    zassert_equal(sink.count, 2);
    zassert_equal(sink.steps[0].xDu, mm(3));
    zassert_equal(sink.steps[1].zDu, mm(3));
    static uint8_t mem[4096];
    static Ast ast;
    ast.init(mem, sizeof(mem));
    static char withEnd[256];
    snprintf(withEnd, sizeof(withEnd), "%sM2\n", text);
    GcodeMeta::ValidateResult r = GcodeMeta::validateProgram(withEnd, strlen(withEnd), *find("linuxcnc"), ast);
    zassert_true(r.ok);
    zassert_true(r.stepsKnown);
    zassert_equal(r.steps, 2);
    Collect error;
    zassert_str_equal(run("o<f> sub\no<f> endsub [#<r> / 0]\n", error), "division by zero");
    zassert_str_equal(run("o<f> call\no<f> sub\n#<r> = 1\no<f> endsub [#<r>]\n", error), "sub reached after its call");
}

ZTEST(gcode_ngc, test_forward_sub_does_not_ask_the_routines_again)
{
    static Routines routines(nullptr, 0);
    routines.finds = 0;
    Collect sink;
    zassert_is_null(run("o<f> call [1]\no<f> call [2]\no<f> call [3]\nM2\no<f> sub\nG0 X#1\no<f> endsub\n", sink, nullptr, &routines));
    zassert_equal(sink.count, 4);
    zassert_equal(routines.finds, 1);
}
