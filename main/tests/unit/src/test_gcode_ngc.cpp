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
#include <initializer_list>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "GcodeDialects.hpp"
#include "GcodeMeta.hpp"
#include "GcodeParser.hpp"
#include "GcodePredefined.hpp"
#include "GcodeProgram.hpp"
#include "gcode_test_util.hpp"

using namespace Gcode;

namespace
{
    GcodeTest::LiveParams g_params;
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
                    zassert_is_null(parse(texts_[i].text, texts_[i].len, asts_[i], line, false, true), "line %u", line);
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
        zassert_is_null(applyAssigns(g_values, ctx));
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

    Ast &parsed(const char *text, const char *&error, uint32_t &line, bool endRequired = false, bool blockDelete = true)
    {
        static uint8_t mem[256 * 1024];
        static Ast ast;
        ast.init(mem, sizeof(mem));
        error = parse(text, strlen(text), ast, line, endRequired, blockDelete);
        return ast;
    }

    // Runs to the end; probe steps trip at their target.
    const char *run(const char *text, Collect &sink, Source *source = nullptr, RoutineSource *routines = nullptr, bool endRequired = false,
                    bool blockDelete = true)
    {
        static Program program;
        const char *error;
        uint32_t line;
        Ast &ast = parsed(text, error, line, endRequired, blockDelete);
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

    const char *parseError(const char *text, uint32_t &line, bool endRequired = false, bool blockDelete = true)
    {
        const char *error;
        parsed(text, error, line, endRequired, blockDelete);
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
    zassert_is_null(applyAssigns(g_values, ctx));
    double v;
    bool known;
    zassert_is_null(g_params.numbered(2, v, known));
    zassert_within(v, 0.0, 1e-9);
    zassert_is_null(GcodeTest::evalText("#<My Value> = #[1 + 0]", ctx, g_values));
    zassert_is_null(applyAssigns(g_values, ctx));
    zassert_true(g_params.named("myvalue", v));
    zassert_within(v, 2.0, 1e-9);
    zassert_not_null(GcodeTest::evalText("G0 X#<nope>", ctx, g_values));
    zassert_str_equal(GcodeTest::evalText("#[#2] = 1", ctx, g_values), "parameter number out of range");
    zassert_is_null(GcodeTest::evalText("#<a> = 3", ctx, g_values));
    zassert_is_null(applyAssigns(g_values, ctx));
    zassert_is_null(GcodeTest::evalText("#[#<a> - 1] = 4", ctx, g_values));
    zassert_is_null(applyAssigns(g_values, ctx));
    zassert_is_null(g_params.numbered(2, v, known));
    zassert_within(v, 4.0, 1e-9);
    zassert_is_null(GcodeTest::evalText("#5061 = 1", ctx, g_values));
    zassert_is_null(applyAssigns(g_values, ctx));
}

ZTEST(gcode_ngc, test_source_in_program_units)
{
    Source source;
    Context ctx{&g_params, &source, DU_PER_INCH};
    zassert_is_null(GcodeTest::evalText("G1 F#<_probe_feed>", ctx, g_values));
    zassert_within(g_values.words.words[1].value, 30.0 / 25.4, 1e-9);
    zassert_is_null(GcodeTest::evalText("#<_probe_feed> = 1", ctx, g_values));
    zassert_not_null(applyAssigns(g_values, ctx));
}

ZTEST(gcode_ngc, test_comments)
{
    Context ctx{&g_params, nullptr, DU_PER_MM};
    zassert_is_null(GcodeTest::evalText("G0 X1 (MSG, back off) (msg, second)", ctx, g_values));
    zassert_equal(g_values.comment, Comment::Msg);
    zassert_str_equal(g_values.message(), "second");
    zassert_equal(g_values.words.count, 2);
    zassert_is_null(GcodeTest::evalText("(abort,  no contact )", ctx, g_values));
    zassert_equal(g_values.comment, Comment::Abort);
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
    GcodeMeta::ValidateResult r = GcodeMeta::validateProgram(loop, strlen(loop), dialect, ast, true);
    zassert_true(r.ok);
    zassert_true(r.stepsKnown);
    zassert_equal(r.steps, 6);

    const char *probe = "G0 X1\nG38.2 Z-1 F10\nG0 X#5061\nM2\n";
    r = GcodeMeta::validateProgram(probe, strlen(probe), dialect, ast, true);
    zassert_true(r.ok);
    zassert_false(r.stepsKnown);

    const char *call = "G0 X1\no<elsewhere> call\nM2\n";
    r = GcodeMeta::validateProgram(call, strlen(call), dialect, ast, true);
    zassert_true(r.ok);
    zassert_false(r.stepsKnown);

    const char *routine = "o<r> sub\nG0 X1\no<r> endsub\n";
    r = GcodeMeta::validateProgram(routine, strlen(routine), *find(ROUTINE_DIALECT), ast, true);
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
        PrintKind lastKind = PrintKind::Print;
        size_t count = 0;
        void print(PrintKind kind, const char *text) override
        {
            lastKind = kind;
            count++;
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

ZTEST(gcode_ngc, test_dry_run_enters_routines)
{
    static Program program;
    static Routines routines(BUILT_INS, 2);
    const char *error;
    uint32_t line;
    Ast &ast = parsed("o<zero> call [1] [1]", error, line);
    zassert_is_null(error);
    Source source;
    struct Case
    {
        double hasX;
        RoutineSource *routines;
        size_t steps;
        bool unknown;
    };
    const Case cases[] = {{1, &routines, 2, false}, {0, &routines, 1, false}, {1, nullptr, 0, true}};
    for (const Case &c : cases) {
        Collect sink;
        source.hasX = c.hasX;
        g_params.clear();
        program.begin({find("linuxcnc"), &g_params, &source, c.routines, true}, ast, 5 * DU_PER_MM, 2 * DU_PER_MM);
        while (program.next(sink, 1000) == Program::Status::Steps) {
        }
        zassert_equal(sink.count, c.steps);
        zassert_equal(program.unknown(), c.unknown);
    }
}

ZTEST(gcode_ngc, test_dry_run_enters_later_subs)
{
    static Program program;
    static Routines routines(BUILT_INS, 2);
    const char *error;
    uint32_t line;
    Ast &ast = parsed("G21\no<later> call\nG0 Z2\nM2\no<later> sub\nG0 Z1\no<later> endsub\n", error, line);
    zassert_is_null(error);
    struct Case
    {
        RoutineSource *routines;
        bool unknown;
    };
    const Case cases[] = {{&routines, false}, {nullptr, true}};
    for (const Case &c : cases) {
        Collect sink;
        g_params.clear();
        program.begin({find("linuxcnc"), &g_params, nullptr, c.routines, true}, ast, 0, 0);
        Program::Status status;
        while ((status = program.next(sink, 1000)) == Program::Status::Steps) {
        }
        zassert_equal(status, Program::Status::End);
        zassert_equal(program.unknown(), c.unknown);
        if (c.unknown) {
            zassert_equal(sink.count, 0);
        } else {
            zassert_true(sink.count >= 2);
            zassert_equal(sink.steps[0].zDu, DU_PER_MM);
            zassert_equal(sink.steps[1].zDu, 2 * DU_PER_MM);
        }
    }
}

namespace
{
    Program::Status runPrint(const char *text, Prints &prints, const char *&error, bool dryRun = false)
    {
        static Program program;
        Collect sink;
        const char *parseFailure;
        uint32_t line;
        Ast &ast = parsed(text, parseFailure, line);
        zassert_is_null(parseFailure);
        g_params.clear();
        memset(g_params.storage, 0, sizeof(g_params.storage));
        bool known;
        g_params.setNumbered(1, 2.5, known);
        program.begin({find("linuxcnc"), &g_params, nullptr, nullptr, dryRun, &prints}, ast, 0, 0);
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

ZTEST(gcode_ngc, test_print_unreadable_parameter_prints_hashes)
{
    Prints prints;
    const char *error = nullptr;
    zassert_not_equal(runPrint("(PRINT, x #5602)\n", prints, error), Program::Status::Error);
    zassert_str_equal(prints.last, "x ######");
    zassert_not_equal(runPrint("(PRINT, x #<nope>)\n", prints, error), Program::Status::Error);
    zassert_str_equal(prints.last, "x ######");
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
    zassert_is_null(applyAssigns(g_values, ctx));
    zassert_within(namedValue("mylongname"), 15.0, 1e-9);
}

ZTEST(gcode_ngc, test_arena_full)
{
    static uint8_t mem[560];
    static Ast ast;
    ast.init(mem, sizeof(mem));
    const char *text = "G1 X10.123 Z-12.456 F100\nG1 X10.123 Z-12.456 F100\nG1 X10.123 Z-12.456 F100\n";
    uint32_t line = 0;
    zassert_str_equal(parse(text, strlen(text), ast, line, false, true), "program too complex");
    zassert_equal(line, 2);
    ast.init(mem, sizeof(mem));
    zassert_is_null(parse(text, 25, ast, line, false, true));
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
    static char text[MAX_LINE_LEN + 16];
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
    GcodeMeta::ValidateResult r = GcodeMeta::validateProgram("G0 X1\n", 6, *find("linuxcnc"), ast, true);
    zassert_false(r.ok);
    zassert_str_equal(r.error, "program end missing");
    r = GcodeMeta::validateProgram("G0 X1\n", 6, *find("lathecode"), ast, true);
    zassert_true(r.ok);
    r = GcodeMeta::validateProgram("G0 X1\nM2\n", 9, *find("linuxcnc"), ast, true);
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
    GcodeMeta::ValidateResult r = GcodeMeta::validateProgram(withEnd, strlen(withEnd), *find("linuxcnc"), ast, true);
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

namespace
{
    struct Session
    {
        GcodeTest::LiveParams live;
        Program program;
        Collect sink;
        WcsState wcs = {};
        bool unknown = false;
        bool mist = false;
        bool diameter = false;

        // On the live parameters, or on dry (no storage) in a dry run.
        const char *run(const char *text, Params *dry = nullptr, int32_t zDu = 0, int32_t xDu = 0)
        {
            const char *error;
            uint32_t line;
            Ast &ast = parsed(text, error, line);
            if (error) {
                return error;
            }
            Params *params = dry ? dry : &live;
            program.begin({find("linuxcnc"), params, nullptr, nullptr, dry != nullptr, nullptr, nullptr, DU_PER_MM, mist, diameter}, ast, zDu, xDu, wcs);
            while (true) {
                Program::Status status = program.next(sink, 1000);
                unknown = program.unknown();
                if (status == Program::Status::Error) {
                    return program.error();
                }
                if (status == Program::Status::End) {
                    return nullptr;
                }
            }
        }

        double cell(int32_t n)
        {
            double v;
            bool known;
            zassert_is_null(live.numbered(n, v, known));
            zassert_true(known);
            return v;
        }

        double named(const char *name)
        {
            double v = NAN;
            zassert_true(live.named(name, v), "%s", name);
            return v;
        }
    };
}

ZTEST(gcode_ngc, test_numbers_are_global_zero_and_survive_programs)
{
    static Session s;
    s.live.clear();
    zassert_is_null(s.run("#<a> = #31 #<b> = #5000 #<c> = #5001 #<d> = #5601\n#31 = 7 #5000 = 8 #5001 = 9 #5601 = 10\nM2\n"));
    zassert_within(s.named("a"), 0.0, 1e-9);
    zassert_within(s.named("b"), 0.0, 1e-9);
    zassert_within(s.named("c"), 0.0, 1e-9);
    zassert_within(s.named("d"), 0.0, 1e-9);
    zassert_is_null(s.run("#<a> = [#31 + #5000 + #5001 + #5601]\n"));
    zassert_within(s.named("a"), 34.0, 1e-9);
    zassert_is_null(s.run("o<f> sub\n#31 = [#31 + 1]\no<f> endsub\no<f> call\no<f> call\n"));
    zassert_within(s.cell(31), 9.0, 1e-9);
}

ZTEST(gcode_ngc, test_number_range_and_tolerance)
{
    static Session s;
    s.live.clear();
    zassert_str_equal(s.run("#<a> = #0\n"), "parameter number out of range");
    zassert_str_equal(s.run("#<a> = #5602\n"), "parameter number out of range");
    zassert_str_equal(s.run("#<a> = #[-1]\n"), "parameter number out of range");
    zassert_str_equal(s.run("#5602 = 1\n"), "parameter number out of range");
    zassert_str_equal(s.run("#0 = 1\n"), "parameter number out of range");
    zassert_str_equal(s.run("#[-3] = 1\n"), "parameter number out of range");
    zassert_str_equal(s.run("#[31.0002] = 1\n"), "bad parameter");
    zassert_str_equal(s.run("#<a> = #[31.0002]\n"), "bad parameter");
    zassert_is_null(s.run("#[31.00005] = 5\n"));
    zassert_within(s.cell(31), 5.0, 1e-9);
    zassert_is_null(s.run("#[31.99995] = 6\n"));
    zassert_within(s.cell(32), 6.0, 1e-9);
    zassert_is_null(s.run("#<a> = #[32.00005] #<b> = #[31.99995]\n"));
    zassert_within(s.named("a"), 6.0, 1e-9);
    zassert_within(s.named("b"), 6.0, 1e-9);
    zassert_is_null(s.run("#5601 = 4\n#<a> = #5601\n"));
    zassert_within(s.named("a"), 4.0, 1e-9);
}

ZTEST(gcode_ngc, test_read_only_numbers)
{
    static Session s;
    s.live.clear();
    for (int32_t n : {5021, 5029, 5400, 5401, 5413, 5420, 5428}) {
        char text[32];
        snprintf(text, sizeof(text), "#%d = 1\n", (int)n);
        zassert_str_equal(s.run(text), "read-only parameter", "%d", (int)n);
    }
    for (int32_t n : {5020, 5030, 5061, 5063, 5070, 5071, 5081, 5399, 5414, 5419, 5429, 5599, 5600, 5601}) {
        char text[32];
        snprintf(text, sizeof(text), "#%d = 3\n", (int)n);
        zassert_is_null(s.run(text), "%d", (int)n);
        zassert_within(s.cell(n), 3.0, 1e-9);
    }
    zassert_str_equal(s.run("#[5000 + 21] = 1\n"), "read-only parameter");
}

ZTEST(gcode_ngc, test_state_numbers_read)
{
    static Session s;
    s.live.clear();
    s.wcs.offsetDu[0][0] = mm(5);
    s.wcs.offsetDu[0][1] = mm(2);
    s.wcs.appliedDu[0] = mm(5);
    s.wcs.appliedDu[1] = mm(2);
    zassert_is_null(s.run("G90 G0 X3 Z-4\n#<ax> = #5021 #<ay> = #5022 #<az> = #5023 #<rx> = #5420 #<rz> = #5422 #<rw> = #5428 #<t> = #5400 "
                          "#<t2> = #5413\n",
                          nullptr, 0, 0));
    zassert_within(s.named("ax"), 5.0, 1e-9);
    zassert_within(s.named("ay"), 0.0, 1e-9);
    zassert_within(s.named("az"), 1.0, 1e-9);
    zassert_within(s.named("rx"), 3.0, 1e-9);
    zassert_within(s.named("rz"), -4.0, 1e-9);
    zassert_within(s.named("rw"), 0.0, 1e-9);
    zassert_within(s.named("t"), 0.0, 1e-9);
    zassert_within(s.named("t2"), 0.0, 1e-9);
    zassert_is_null(s.run("G20 G0 X1 Z1\n#<rx> = #5420 #<ax> = #5021\n"));
    zassert_within(s.named("rx"), 1.0, 1e-9);
    zassert_within(s.named("ax"), 1.0 + 2.0 / 25.4, 1e-9);
}

ZTEST(gcode_ngc, test_predefined_names)
{
    static Session s;
    s.live.clear();
    s.wcs.offsetDu[0][0] = mm(5);
    s.wcs.offsetDu[0][1] = mm(2);
    s.wcs.appliedDu[0] = mm(5);
    s.wcs.appliedDu[1] = mm(2);
    const char *failure = s.run("#<m0> = #<_motion_mode> #<p0> = #<_plane> #<c0> = #<_coord_system> #<f0> = #<_feed>\n"
                                "G21 G90 G18 G0 X3 Z-4\n"
                                "#<x> = #<_x> #<z> = #<_z> #<ax> = #<_abs_x> #<az> = #<_abs_z>\n"
                                "#<met> = #<_metric> #<imp> = #<_imperial>\n"
                                "#<abs> = #<_absolute> #<inc> = #<_incremental>\n"
                                "#<m1> = #<_motion_mode> #<p1> = #<_plane>\n"
                                "G1 F100\n#<f1> = #<_feed> #<m2> = #<_motion_mode>\n"
                                "G91\n#<abs2> = #<_absolute> #<inc2> = #<_incremental>\n"
                                "G20\n#<met2> = #<_metric> #<imp2> = #<_imperial> #<f2> = #<_feed>\n"
                                "#<upm> = #<_units_per_minute> #<upr> = #<_units_per_rev>\n"
                                "#<ld> = #<_lathe_diameter_mode> #<lr> = #<_lathe_radius_mode>\n"
                                "#<rpm> = #<_rpm> #<on> = #<_spindle_on> #<fo> = #<_feed_override>\n");
    zassert_is_null(failure, "%s", failure);
    zassert_within(s.named("m0"), 800.0, 1e-9);
    zassert_within(s.named("p0"), 170.0, 1e-9);
    zassert_within(s.named("c0"), 540.0, 1e-9);
    zassert_within(s.named("f0"), 0.0, 1e-9);
    zassert_within(s.named("x"), 3.0, 1e-9);
    zassert_within(s.named("z"), -4.0, 1e-9);
    zassert_within(s.named("ax"), 5.0, 1e-9);
    zassert_within(s.named("az"), 1.0, 1e-9);
    zassert_within(s.named("met"), 1.0, 1e-9);
    zassert_within(s.named("imp"), 0.0, 1e-9);
    zassert_within(s.named("abs"), 1.0, 1e-9);
    zassert_within(s.named("inc"), 0.0, 1e-9);
    zassert_within(s.named("m1"), 0.0, 1e-9);
    zassert_within(s.named("p1"), 180.0, 1e-9);
    zassert_within(s.named("f1"), 100.0, 1e-9);
    zassert_within(s.named("m2"), 10.0, 1e-9);
    zassert_within(s.named("abs2"), 0.0, 1e-9);
    zassert_within(s.named("inc2"), 1.0, 1e-9);
    zassert_within(s.named("met2"), 0.0, 1e-9);
    zassert_within(s.named("imp2"), 1.0, 1e-9);
    zassert_within(s.named("f2"), 100.0 / 25.4, 1e-9);
    zassert_within(s.named("upm"), 1.0, 1e-9);
    zassert_within(s.named("upr"), 0.0, 1e-9);
    zassert_within(s.named("ld"), 0.0, 1e-9);
    zassert_within(s.named("lr"), 1.0, 1e-9);
    zassert_within(s.named("rpm"), 0.0, 1e-9);
    zassert_within(s.named("on"), 0.0, 1e-9);
    zassert_within(s.named("fo"), 1.0, 1e-9);
}

ZTEST(gcode_ngc, test_diameter_mode_names_and_radius_values)
{
    static Session s;
    s.live.clear();
    s.diameter = true;
    zassert_is_null(s.run("G0 X10\n#<d1> = #<_lathe_diameter_mode> #<r1> = #<_lathe_radius_mode> #<x> = #<_x>\n"
                          "G8\n#<d2> = #<_lathe_diameter_mode> #<r2> = #<_lathe_radius_mode>\n"));
    s.diameter = false;
    zassert_within(s.named("d1"), 1.0, 1e-9);
    zassert_within(s.named("r1"), 0.0, 1e-9);
    zassert_within(s.named("x"), 5.0, 1e-9);
    zassert_within(s.named("d2"), 0.0, 1e-9);
    zassert_within(s.named("r2"), 1.0, 1e-9);
}

ZTEST(gcode_ngc, test_m2_keeps_diameter_mode)
{
    Interpreter interp;
    Collect sink;
    interp.begin(0, 0, Interpreter::Motion::None, DU_PER_MM, true);
    zassert_is_null(interp.programEnd(1, sink));
    zassert_true(interp.diameter());
}

ZTEST(gcode_ngc, test_predefined_motion_mode_codes)
{
    static Session s;
    s.live.clear();
    zassert_is_null(s.run("G33 X1 K1\n#<a> = #<_motion_mode>\nG0 X0\n#<b> = #<_motion_mode>\n"));
    zassert_within(s.named("a"), 330.0, 1e-9);
    zassert_within(s.named("b"), 0.0, 1e-9);
}

ZTEST(gcode_ngc, test_predefined_line_and_call_level)
{
    static Session s;
    s.live.clear();
    zassert_is_null(s.run("#<l1> = #<_line>\no<f> sub\n#<l2> = #<_line> #<lv> = #<_call_level>\no<f> endsub\no<f> call\n#<lv0> = #<_call_level>\n"
                          "#<v> = #<_value> #<r> = #<_value_returned>\n"));
    zassert_within(s.named("l1"), 1.0, 1e-9);
    zassert_within(s.named("lv0"), 0.0, 1e-9);
    zassert_within(s.named("v"), 0.0, 1e-9);
    zassert_within(s.named("r"), 0.0, 1e-9);
    zassert_is_null(s.run("o<f> sub\nG0 X[#<_call_level>]\no<f> endsub\no<f> call\n"));
    zassert_equal(s.sink.steps[s.sink.count - 1].xDu, mm(1));
}

ZTEST(gcode_ngc, test_predefined_names_are_refused_when_written)
{
    static Session s;
    s.live.clear();
    for (const char *name : {"_x", "_z", "_abs_x", "_abs_z", "_metric", "_imperial", "_absolute", "_incremental", "_feed", "_rpm", "_spindle_on",
                             "_motion_mode", "_plane", "_coord_system", "_units_per_minute", "_units_per_rev", "_lathe_diameter_mode",
                             "_lathe_radius_mode", "_line", "_call_level", "_value", "_value_returned", "_feed_override", "_probe_motor", "_spindle_at_speed", "_y",
                             "_a", "_ccomp", "_mist", "_flood", "_spindle_cw", "_current_tool", "_task", "_remap_level"}) {
        zassert_true(isPredefinedName(name), "%s", name);
        char text[48];
        snprintf(text, sizeof(text), "#<%s> = 1\n", name);
        zassert_str_equal(s.run(text), "read-only parameter", "%s", name);
    }
    zassert_false(isPredefinedName("_probe_feed"));
    zassert_false(isPredefinedName("_xx"));
    zassert_is_null(s.run("#<_mine> = 1\n"));
}

ZTEST(gcode_ngc, test_constant_linuxcnc_names)
{
    static Session s;
    s.live.clear();
    zassert_is_null(s.run("#<a> = #<_y> #<b> = #<_mist> #<c> = #<_vmajor>\n"));
    for (const char *name : {"a", "b", "c"}) {
        zassert_within(s.named(name), 0.0, 1e-9);
    }
    zassert_is_null(s.run("#<a> = #<_ccomp> #<b> = #<_metric_machine> #<c> = #<_spindle_rpm_mode>\n"
                          "#<d> = #<_speed_override> #<e> = #<_task> #<f> = #<_retract_r_plane>\n"));
    zassert_within(s.named("a"), 400.0, 1e-9);
    for (const char *name : {"b", "c", "d", "e", "f"}) {
        zassert_within(s.named(name), 1.0, 1e-9);
    }
    zassert_is_null(s.run("#<a> = EXISTS[#<_x>] #<b> = EXISTS[#<_y>] #<c> = EXISTS[#<_rpm>] #<d> = EXISTS[#<_task>] #<e> = EXISTS[#<_zz>]\n"));
    zassert_within(s.named("a"), 1.0, 1e-9);
    zassert_within(s.named("b"), 1.0, 1e-9);
    zassert_within(s.named("c"), 1.0, 1e-9);
    zassert_within(s.named("d"), 1.0, 1e-9);
    zassert_within(s.named("e"), 0.0, 1e-9);
    zassert_str_equal(s.run("#<_mist> = 1\n"), "read-only parameter");
    static Params dry;
    dry.clear();
    zassert_is_null(s.run("#<a> = #<_y>\nG0 X1\n", &dry));
    zassert_false(s.unknown);
}

ZTEST(gcode_ngc, test_work_offset_numbers_are_interpreter_state_and_steps)
{
    static Session s;
    s.live.clear();
    s.wcs.offsetDu[0][0] = mm(3);
    s.wcs.offsetDu[0][1] = mm(2);
    s.wcs.appliedDu[0] = mm(3);
    s.wcs.appliedDu[1] = mm(2);
    s.wcs.offsetDu[1][1] = mm(7);
    zassert_is_null(s.run("#<z54> = #5223 #<x54> = #5221 #<x55> = #5241 #<y54> = #5222 #<z55> = #5243\n"));
    zassert_within(s.named("z54"), 3.0, 1e-9);
    zassert_within(s.named("x54"), 2.0, 1e-9);
    zassert_within(s.named("x55"), 7.0, 1e-9);
    zassert_within(s.named("y54"), 0.0, 1e-9);
    zassert_within(s.named("z55"), 0.0, 1e-9);
    zassert_equal(s.sink.count, 0);
    s.sink.count = 0;
    zassert_is_null(s.run("#5321 = 1.5 #5323 = 2\n#<a> = #5321\n"));
    zassert_equal(s.sink.count, 1);
    zassert_equal(s.sink.steps[0].kind, StepKind::SetOffset);
    zassert_equal(s.sink.steps[0].wcs, 5);
    zassert_equal(s.sink.steps[0].axes, AXIS_X | AXIS_Z);
    zassert_equal(s.sink.steps[0].xDu, mm(1) + mm(1) / 2);
    zassert_equal(s.sink.steps[0].zDu, mm(2));
    zassert_within(s.named("a"), 1.5, 1e-9);
    zassert_false(s.live.takePersistentDirty());
    s.sink.count = 0;
    zassert_is_null(s.run("#5261 = 1 #<a> = #5263\n"));
    zassert_equal(s.sink.steps[0].xDu, DU_PER_MM);
    zassert_equal(s.sink.steps[0].axes, AXIS_X);
    zassert_str_equal(s.run("#5221 = 1000000\n"), "value out of range");
}

ZTEST(gcode_ngc, test_work_offset_applies_when_the_system_is_selected)
{
    static Session s;
    s.live.clear();
    zassert_is_null(s.run("#5221 = 10\n#<x0> = #<_x>\nG54\n#<x1> = #<_x>\nG55\n#<x2> = #<_x>\nG54\n#<x3> = #<_x>\n#<a> = #<_abs_x>\n"));
    zassert_within(s.named("x0"), 0.0, 1e-9);
    zassert_within(s.named("x1"), 0.0, 1e-9);
    zassert_within(s.named("x2"), 0.0, 1e-9);
    zassert_within(s.named("x3"), -10.0, 1e-9);
    zassert_within(s.named("a"), 0.0, 1e-9);
}

ZTEST(gcode_ngc, test_work_offset_write_before_and_after_the_select_in_a_program)
{
    static Session s;
    s.live.clear();
    s.sink.count = 0;
    zassert_is_null(s.run("G55\n#5241 = 7\n#<x> = #<_x> #<a> = #<_abs_x>\n"));
    zassert_within(s.named("x"), 0.0, 1e-9);
    zassert_equal(s.sink.steps[0].kind, StepKind::SelectWcs);
    zassert_equal(s.sink.steps[1].kind, StepKind::SetOffset);
    zassert_equal(s.sink.steps[1].wcs, 1);
    s.sink.count = 0;
    zassert_is_null(s.run("#5241 = 7 G55\n#<x> = #<_x>\n"));
    zassert_equal(s.sink.steps[0].kind, StepKind::SetOffset);
    zassert_equal(s.sink.steps[1].kind, StepKind::SelectWcs);
    zassert_equal(s.sink.steps[1].xDu, -mm(7));
    zassert_within(s.named("x"), -7.0, 1e-9);
}

ZTEST(gcode_ngc, test_g10_then_select_uses_the_new_offset_in_a_program)
{
    static Session s;
    s.live.clear();
    s.sink.count = 0;
    zassert_is_null(s.run("G10 L20 P2 X0\nG55\n#<x> = #<_x> #<a> = #<_abs_x>\n", nullptr, 0, mm(5)));
    zassert_within(s.named("x"), 0.0, 1e-9);
    zassert_within(s.named("a"), 5.0, 1e-9);
    zassert_is_null(s.run("G10 L20 P2 X0 #5241 = 3\n#<a> = #5241\n", nullptr, 0, mm(5)));
    zassert_within(s.named("a"), 5.0, 1e-9);
}

ZTEST(gcode_ngc, test_a_line_with_the_most_assignments_and_words_fits)
{
    static Session s;
    s.live.clear();
    s.sink.count = 0;
    s.sink.total = 0;
    s.mist = true;
    zassert_is_null(s.run("#5221 = 1 #5241 = 1 #5261 = 1 #5281 = 1 #5301 = 1 #5321 = 1 #5223 = 1 #5243 = 1 G55 G0 X1 M7 M2\n"));
    s.mist = false;
    zassert_equal(s.sink.total, LINE_STEPS_MAX);
    zassert_equal(s.sink.count, LINE_STEPS_MAX);
}

ZTEST(gcode_ngc, test_selecting_a_system_sets_5220_and_a_write_selects_none)
{
    static Session s;
    s.live.clear();
    zassert_is_null(s.run("G55\n#<a> = #5220 #<c> = #<_coord_system>\nG54\n#<b> = #5220\n#5220 = 4\n#<d> = #5220 #<e> = #<_coord_system>\n"));
    zassert_within(s.named("a"), 2.0, 1e-9);
    zassert_within(s.named("c"), 550.0, 1e-9);
    zassert_within(s.named("b"), 1.0, 1e-9);
    zassert_within(s.named("d"), 4.0, 1e-9);
    zassert_within(s.named("e"), 540.0, 1e-9);
    zassert_true(s.live.takePersistentDirty());
    zassert_is_null(s.run("G54\n"));
    zassert_false(s.live.takePersistentDirty());
    zassert_is_null(s.run("G55\n"));
    zassert_true(s.live.takePersistentDirty());
}

ZTEST(gcode_ngc, test_only_the_numbers_of_linuxcnc_are_persistent)
{
    static Session s;
    s.live.clear();
    zassert_false(s.live.takePersistentDirty());
    zassert_is_null(s.run("#31 = 1 #5160 = 1 #5170 = 1 #5190 = 1 #5209 = 1\n#5231 = 1 #5240 = 1 #5251 = 1 #5391 = 1\n"));
    zassert_false(s.live.takePersistentDirty());
    for (int32_t n : {5161, 5169, 5181, 5189, 5210, 5219, 5220, 5222, 5230, 5242, 5250, 5342, 5381, 5390}) {
        char text[32];
        snprintf(text, sizeof(text), "#%d = 2\n", (int)n);
        zassert_is_null(s.run(text));
        zassert_true(s.live.takePersistentDirty(), "%d", (int)n);
        zassert_false(s.live.takePersistentDirty());
    }
    zassert_equal(PERSIST_COUNT, 119);
    for (size_t i = 0; i < PERSIST_COUNT; i++) {
        zassert_true(isPersistentNumber(persistentNumber(i)), "%d", (int)i);
        zassert_equal(i ? persistentNumber(i) > persistentNumber(i - 1) : true, true);
    }
    zassert_equal(persistentNumber(0), 5161);
    zassert_equal(persistentNumber(28), 5220);
    zassert_equal(persistentNumber(29), 5221);
    zassert_equal(persistentNumber(PERSIST_COUNT - 1), 5390);
}

ZTEST(gcode_ngc, test_persistent_numbers_round_trip_without_the_work_offsets)
{
    static Session s;
    s.live.clear();
    zassert_is_null(s.run("#5161 = 1.5 #5222 = 2 #5220 = 3 #5221 = 4 #5223 = 5 #5242 = 6 #5390 = 7 #31 = 8\n"));
    double saved[PERSIST_COUNT];
    s.live.savePersistent(saved);
    zassert_within(saved[0], 1.5, 1e-9);
    zassert_within(saved[28], 3.0, 1e-9);
    zassert_within(saved[30], 2.0, 1e-9);
    zassert_within(saved[29], 0.0, 1e-9);
    zassert_within(saved[31], 0.0, 1e-9);
    zassert_within(saved[29 + 10 + 1], 6.0, 1e-9);
    zassert_within(saved[PERSIST_COUNT - 1], 7.0, 1e-9);
    s.live.clear();
    s.live.loadPersistent(saved);
    zassert_false(s.live.takePersistentDirty());
    zassert_within(s.cell(5161), 1.5, 1e-9);
    zassert_within(s.cell(5220), 3.0, 1e-9);
    zassert_within(s.cell(5242), 6.0, 1e-9);
    zassert_within(s.cell(31), 0.0, 1e-9);
}

ZTEST(gcode_ngc, test_work_offsets_are_mm_whatever_the_program_units)
{
    static Session s;
    s.live.clear();
    s.sink.count = 0;
    zassert_is_null(s.run("G20\n#5221 = 1\n#<a> = #5221\n"));
    zassert_equal(s.sink.steps[0].xDu, mm(1));
    zassert_within(s.named("a"), 1.0, 1e-9);
}

ZTEST(gcode_ngc, test_debug_number_starts_at_one)
{
    static Session s;
    s.live.clear();
    zassert_within(s.cell(5599), 1.0, 1e-9);
    zassert_within(s.cell(5600), 0.0, 1e-9);
}

ZTEST(gcode_ngc, test_probe_results_can_be_written)
{
    static Session s;
    s.live.clear();
    zassert_is_null(s.run("#5063 = 4 #5070 = 1\n#<a> = #5063\n"));
    zassert_within(s.named("a"), 4.0, 1e-9);
    s.live.setProbe(1.5, 2.5, true, 3.5);
    zassert_within(s.cell(5063), 1.5, 1e-9);
    zassert_within(s.cell(5061), 2.5, 1e-9);
    zassert_within(s.cell(5070), 1.0, 1e-9);
}

ZTEST(gcode_ngc, test_dry_run_keeps_its_own_numbers)
{
    static Session s;
    static Params dry;
    s.live.clear();
    dry.clear();
    zassert_is_null(s.run("#100 = 5 #5161 = 6 #5221 = 3 #<g> = 1\n", &dry));
    zassert_within(s.cell(100), 0.0, 1e-9);
    zassert_within(s.cell(5161), 0.0, 1e-9);
    zassert_false(s.live.takePersistentDirty());
    zassert_false(s.unknown);
    zassert_false(dry.live());
    dry.clear();
    zassert_is_null(s.run("#100 = 5\n#<a> = #100\nG0 X#<a>\n", &dry));
    zassert_false(s.unknown);
    zassert_equal(s.sink.steps[s.sink.count - 1].xDu, mm(5));
    dry.clear();
    zassert_is_null(s.run("#<a> = #100\nG0 X1\n", &dry));
    zassert_true(s.unknown);
    dry.clear();
    zassert_is_null(s.run("#<a> = #5221\n", &dry));
    zassert_true(s.unknown);
    dry.clear();
    zassert_is_null(s.run("#<a> = #5063\n", &dry));
    zassert_true(s.unknown);
}

ZTEST(gcode_ngc, test_dry_run_is_unknown_when_it_cannot_keep_a_value)
{
    static Session s;
    static Params dry;
    dry.clear();
    char text[OVERLAY_MAX * 16 + 64] = "";
    for (size_t i = 0; i < OVERLAY_MAX; i++) {
        char one[16];
        snprintf(one, sizeof(one), "#%d = 1\n", (int)(100 + i));
        strcat(text, one);
    }
    zassert_is_null(s.run(text, &dry));
    zassert_false(s.unknown);
    zassert_is_null(s.run("#100 = 2 #<a> = #100\n", &dry));
    zassert_false(s.unknown);
    zassert_is_null(s.run("#900 = 2\nG0 X1\n", &dry));
    zassert_true(s.unknown);
}

ZTEST(gcode_ngc, test_dry_run_state_values)
{
    static Session s;
    static Params dry;
    dry.clear();
    zassert_is_null(s.run("G20 G91 #<a> = #<_metric> #<b> = #<_absolute> #<c> = #<_motion_mode> #<d> = #<_line>\n", &dry));
    zassert_false(s.unknown);
    for (const char *name : {"_x", "_z", "_abs_x", "_abs_z", "_coord_system"}) {
        char text[48];
        snprintf(text, sizeof(text), "#<a> = #<%s>\n", name);
        zassert_is_null(s.run(text, &dry));
        zassert_true(s.unknown, "%s", name);
    }
    for (int32_t n : {5021, 5023, 5420, 5422}) {
        char text[48];
        snprintf(text, sizeof(text), "#<a> = #%d\n", (int)n);
        zassert_is_null(s.run(text, &dry));
        zassert_true(s.unknown, "%d", (int)n);
    }
    zassert_is_null(s.run("#<a> = #5400 #<b> = #5022 #<c> = #5421\n", &dry));
    zassert_false(s.unknown);
}

ZTEST(gcode_ngc, test_parameters_are_kept_over_m2)
{
    static Session s;
    s.live.clear();
    zassert_is_null(s.run("#100 = 5 #<_g> = 6\nM2\n"));
    zassert_is_null(s.run("#<a> = #100 #<b> = #<_g>\n"));
    zassert_within(s.named("a"), 5.0, 1e-9);
    zassert_within(s.named("b"), 6.0, 1e-9);
}

ZTEST(gcode_ngc, test_spindle_at_speed_is_one_also_in_a_dry_run)
{
    static Session s;
    static Params dry;
    s.live.clear();
    zassert_is_null(s.run("#<a> = #<_spindle_at_speed> #<b> = EXISTS[#<_spindle_at_speed>]\n"));
    zassert_within(s.named("a"), 1.0, 1e-9);
    zassert_within(s.named("b"), 1.0, 1e-9);
    zassert_str_equal(s.run("#<_spindle_at_speed> = 0\n"), "read-only parameter");
    dry.clear();
    zassert_is_null(s.run("#<a> = #<_spindle_at_speed>\nG0 X1\n", &dry));
    zassert_false(s.unknown);
}

ZTEST(gcode_ngc, test_version_parse)
{
    double major, minor;
    zassert_true(parseVersion("v1.2.0", major, minor));
    zassert_within(major, 1.2, 1e-9);
    zassert_within(minor, 0.0, 1e-9);
    zassert_true(parseVersion("v1.2.0-6-g77c93ba-dirty", major, minor));
    zassert_within(major, 1.2, 1e-9);
    zassert_within(minor, 0.0, 1e-9);
    zassert_true(parseVersion("v1.2.3", major, minor));
    zassert_within(major, 1.2, 1e-9);
    zassert_within(minor, 0.3, 1e-9);
    zassert_true(parseVersion("2.10.14", major, minor));
    zassert_within(major, 2.1, 1e-9);
    zassert_within(minor, 0.14, 1e-9);
    for (const char *text : {"dev", "", "77c93ba", "77c93ba-dirty", "123456", "1.2", "v1.2.", "v1.2.3x", "v1.2.3.4", "1e5.2.3"}) {
        zassert_false(parseVersion(text, major, minor), "%s", text);
        zassert_within(major, 0.0, 1e-9);
        zassert_within(minor, 0.0, 1e-9);
    }
}

ZTEST(gcode_ngc, test_version_names)
{
    static Session s;
    static Params dry;
    s.live.clear();
    setVersion("v1.2.3-4-gabc");
    zassert_is_null(s.run("#<a> = #<_vmajor> #<b> = #<_vminor> #<c> = EXISTS[#<_vmajor>]\n"));
    zassert_within(s.named("a"), 1.2, 1e-9);
    zassert_within(s.named("b"), 0.3, 1e-9);
    zassert_within(s.named("c"), 1.0, 1e-9);
    zassert_str_equal(s.run("#<_vminor> = 1\n"), "read-only parameter");
    dry.clear();
    zassert_is_null(s.run("#<a> = #<_vmajor>\nG0 X1\n", &dry));
    zassert_false(s.unknown);
    setVersion("77c93ba");
    zassert_is_null(s.run("#<a> = #<_vmajor> #<b> = #<_vminor>\n"));
    zassert_within(s.named("a"), 0.0, 1e-9);
    zassert_within(s.named("b"), 0.0, 1e-9);
}

namespace
{
    constexpr char MOVE[] = "G0 X1";

    // n characters of G0 X1 and blanks, then the ending.
    const char *paddedLine(size_t n, const char *ending, uint32_t &line)
    {
        static char text[MAX_LINE_LEN + 16];
        memset(text, ' ', n);
        memcpy(text, MOVE, sizeof(MOVE) - 1);
        strcpy(text + n, ending);
        return parseError(text, line);
    }

    Stmt lineOf(const char *text, const char *&error)
    {
        return parsedLine(text, error);
    }
}

ZTEST(gcode_ngc, test_file_line_length_as_in_linuxcnc)
{
    uint32_t line;
    zassert_is_null(paddedLine(252, "\n", line));
    zassert_str_equal(paddedLine(253, "\n", line), "line too long");
    zassert_equal(line, 1);
    zassert_is_null(paddedLine(253, "", line));
    zassert_str_equal(paddedLine(254, "", line), "line too long");
    zassert_is_null(paddedLine(251, "\r\n", line));
    zassert_str_equal(paddedLine(252, "\r\n", line), "line too long");
    zassert_equal(MAX_LINE_LEN, 255);
}

ZTEST(gcode_ngc, test_mdi_line_length_as_in_linuxcnc)
{
    static char text[MAX_LINE_LEN + 8];
    const char *error;
    memset(text, ' ', sizeof(text));
    memcpy(text, MOVE, sizeof(MOVE) - 1);
    text[254] = '\0';
    lineOf(text, error);
    zassert_is_null(error);
    text[254] = ' ';
    text[255] = '\0';
    lineOf(text, error);
    zassert_str_equal(error, "line too long");
}

ZTEST(gcode_ngc, test_block_delete_skips_the_line)
{
    Collect sink;
    zassert_is_null(run("#1 = 1\n/#1 = 9\n  /  #1 = 8\n\t/G0 X1\n/n10 G0 X1\n//G0 X1\n", sink));
    zassert_equal(sink.count, 0);
    double v;
    bool known;
    zassert_is_null(g_params.numbered(1, v, known));
    zassert_within(v, 1.0, 1e-9);
}

ZTEST(gcode_ngc, test_block_delete_after_n_word_is_an_error)
{
    uint32_t line;
    zassert_not_null(parseError("N10 /G0 X1\n", line));
    zassert_not_null(parseError("G0 /X1\n", line));
    zassert_not_null(parseError("(c) /G0 X1\n", line));
    zassert_is_null(parseError("/N10 G0 X1\n", line));
}

ZTEST(gcode_ngc, test_block_delete_skips_the_whole_line)
{
    uint32_t line;
    zassert_is_null(parseError("/o1 if [1]\nG0 X1\n", line));
    zassert_is_null(parseError("/G0 X[\n", line));
    zassert_is_null(parseError("/o<s> sub\n/o<s> endsub\n/o<s> call\n", line));
    zassert_str_equal(parseError("o1 if [0]\n/o1 endif\n", line), "O-word not closed");
    zassert_str_equal(parseError("/(msg, open\n", line), "unclosed comment");
    zassert_str_equal(parseError("/(a (b))\n", line), "nested comment");
    Collect sink;
    zassert_is_null(run("o1 if [0]\nG0 X1\n/o1 endif\nG0 X2\no1 endif\n", sink));
    zassert_equal(sink.count, 0);
    zassert_is_null(run("/(abort, no)\n/(print, no)\n", sink));
}

ZTEST(gcode_ngc, test_block_delete_lines_do_not_end_the_program)
{
    uint32_t line;
    zassert_str_equal(parseError("G0 X1\n/M2\n", line, true), "program end missing");
    zassert_str_equal(parseError("G0 X1\n/M30\n", line, true), "program end missing");
    zassert_is_null(parseError("G0 X1\n/%\nM2\n", line, true));
    zassert_str_equal(parseError("G0 X1\n/ %\n", line, true), "program end missing");
    zassert_is_null(parseError("%\nG0 X1\n/%\nG0 X1\n%\n", line, true));
}

ZTEST(gcode_ngc, test_block_delete_after_the_end)
{
    Collect sink;
    zassert_is_null(run("o<s> call\nM2\no<s> sub\nG0 X1\no<s> endsub\n", sink));
    zassert_equal(sink.count, 2, "%u", (unsigned)sink.count);
    sink = Collect();
    zassert_str_equal(run("o<s> call\nM2\n/o<s> sub\nG0 X1\n/o<s> endsub\n", sink), "unknown routine");
    uint32_t line;
    zassert_is_null(parseError("M2\n/o<s> sub\n/(open\n", line, true));
}

ZTEST(gcode_ngc, test_block_delete_off_runs_the_line_without_the_slash)
{
    Collect sink;
    zassert_is_null(run("#1 = 1\n/#1 = 9\n  /  #2 = 8\n\t/G0 X1\n/n10 G0 X2\n", sink, nullptr, nullptr, false, false));
    zassert_equal(sink.count, 2);
    zassert_equal(sink.steps[0].xDu, mm(1));
    zassert_equal(sink.steps[1].xDu, mm(2));
    double v;
    bool known;
    zassert_is_null(g_params.numbered(1, v, known));
    zassert_within(v, 9.0, 1e-9);
    zassert_str_equal(run("//G0 X1\n", sink, nullptr, nullptr, false, false), "malformed word");
    uint32_t line;
    zassert_not_null(parseError("/G0 X[\n", line, false, false));
    zassert_str_equal(parseError("/(msg, open\n", line, false, false), "unclosed comment");
    zassert_is_null(parseError("/\n/ (c)\n", line, false, false));
}

ZTEST(gcode_ngc, test_block_delete_off_after_n_word_is_an_error)
{
    uint32_t line;
    for (bool blockDelete : {true, false}) {
        zassert_not_null(parseError("N10 /G0 X1\n", line, false, blockDelete));
        zassert_not_null(parseError("G0 /X1\n", line, false, blockDelete));
        zassert_not_null(parseError("(c) /G0 X1\n", line, false, blockDelete));
    }
    zassert_is_null(parseError("/N10 G0 X1\n", line, false, false));
}

ZTEST(gcode_ngc, test_block_delete_off_reads_o_word_lines)
{
    uint32_t line;
    zassert_str_equal(parseError("o1 if [0]\n/o1 endif\n", line, false, true), "O-word not closed");
    zassert_is_null(parseError("o1 if [0]\n/o1 endif\n", line, false, false));
    zassert_is_null(parseError("/o1 if [1]\nG0 X1\n", line, false, true));
    zassert_str_equal(parseError("/o1 if [1]\nG0 X1\n", line, false, false), "O-word not closed");
    Collect sink;
    zassert_is_null(run("/o<s> sub\nG0 X1\n/o<s> endsub\no<s> call\n", sink, nullptr, nullptr, false, false));
    zassert_equal(sink.count, 1);
    zassert_is_null(run("M2\n/o<s> sub\n/G0 X1\n/o<s> endsub\n", sink, nullptr, nullptr, true, false));
    zassert_str_equal(parseError("M2\n/o<s> sub\n/(open\n", line, true, false), "unclosed comment");
}

ZTEST(gcode_ngc, test_block_delete_off_ends_the_program_with_a_slash_m2)
{
    uint32_t line;
    zassert_is_null(parseError("G0 X1\n/M2\n", line, true, false));
    zassert_str_equal(parseError("G0 X1\n/M2\n", line, true, true), "program end missing");
    zassert_not_null(parseError("G0 X1\n/%\n", line, true, false));
}

ZTEST(gcode_ngc, test_validation_follows_block_delete)
{
    static uint8_t mem[4096];
    static Ast ast;
    ast.init(mem, sizeof(mem));
    const char *text = "G0 X1\n/G0 X2\nM2\n";
    GcodeMeta::ValidateResult r = GcodeMeta::validateProgram(text, strlen(text), *find("linuxcnc"), ast, true);
    zassert_true(r.ok);
    zassert_equal(r.steps, 1);
    r = GcodeMeta::validateProgram(text, strlen(text), *find("linuxcnc"), ast, false);
    zassert_true(r.ok);
    zassert_equal(r.steps, 2);
    const char *bad = "G0 X1\n/G0 X[\nM2\n";
    r = GcodeMeta::validateProgram(bad, strlen(bad), *find("linuxcnc"), ast, true);
    zassert_true(r.ok);
    r = GcodeMeta::validateProgram(bad, strlen(bad), *find("linuxcnc"), ast, false);
    zassert_false(r.ok);
    zassert_equal(r.line, 2);
}

ZTEST(gcode_ngc, test_last_comment_counts)
{
    Context ctx{&g_params, nullptr, DU_PER_MM};
    zassert_is_null(GcodeTest::evalText("(print, a) (msg, b)", ctx, g_values));
    zassert_equal(g_values.comment, Comment::Msg);
    zassert_str_equal(g_values.message(), "b");
    zassert_is_null(GcodeTest::evalText("(msg, a) (b)", ctx, g_values));
    zassert_equal(g_values.comment, Comment::None);
    zassert_is_null(GcodeTest::evalText("(msg, a) () G0 X1", ctx, g_values));
    zassert_equal(g_values.comment, Comment::None);
    zassert_equal(g_values.words.count, 2);
    zassert_is_null(GcodeTest::evalText("(msg, a) (print, b)", ctx, g_values));
    zassert_equal(g_values.comment, Comment::Print);
}

ZTEST(gcode_ngc, test_semicolon_comments_are_never_active)
{
    Context ctx{&g_params, nullptr, DU_PER_MM};
    zassert_is_null(GcodeTest::evalText(";(msg, a)", ctx, g_values));
    zassert_equal(g_values.comment, Comment::None);
    zassert_is_null(GcodeTest::evalText("G0 X1 ; (print, a)", ctx, g_values));
    zassert_equal(g_values.comment, Comment::None);
    zassert_equal(g_values.words.count, 2);
    zassert_is_null(GcodeTest::evalText("(msg, a) ; (print, b)", ctx, g_values));
    zassert_equal(g_values.comment, Comment::Msg);
    zassert_str_equal(g_values.message(), "a");
    zassert_is_null(GcodeTest::evalText("(msg, a;b) G0 X1", ctx, g_values));
    zassert_str_equal(g_values.message(), "a;b");
    zassert_equal(g_values.words.count, 2);
    zassert_is_null(GcodeTest::evalText("G0 X1 ; ((", ctx, g_values));
    zassert_is_null(GcodeTest::evalText("(msg, a) ; (", ctx, g_values));
}

ZTEST(gcode_ngc, test_nested_and_unclosed_comments_are_errors)
{
    Context ctx{&g_params, nullptr, DU_PER_MM};
    zassert_str_equal(GcodeTest::evalText("G0 X1 (a (b) c)", ctx, g_values), "nested comment");
    zassert_str_equal(GcodeTest::evalText("G0 X1 ((", ctx, g_values), "nested comment");
    zassert_str_equal(GcodeTest::evalText("G0 X1 (a", ctx, g_values), "unclosed comment");
    zassert_str_equal(GcodeTest::evalText("(a) (b", ctx, g_values), "unclosed comment");
    zassert_not_null(GcodeTest::evalText("G0 X1 )", ctx, g_values));
    zassert_str_equal(GcodeTest::evalText("G0 X1\nG0 X2", ctx, g_values), "newline inside line");
    zassert_is_null(GcodeTest::evalText("G0 X1\n", ctx, g_values));
    zassert_is_null(GcodeTest::evalText("(msg, a\nb)", ctx, g_values));
}

ZTEST(gcode_ngc, test_blanks_in_comment_words_are_not_recognized)
{
    Context ctx{&g_params, nullptr, DU_PER_MM};
    for (const char *text : {"( M S G , a)", "(msg ,a)", "(pr int,a)", "(de bug,a)", "(l og,a)", "(abort ,a)", "(logopen, a)", "(logappend, a)", "(logclose)"}) {
        zassert_is_null(GcodeTest::evalText(text, ctx, g_values), "%s", text);
        zassert_equal(g_values.comment, Comment::None, "%s", text);
    }
    zassert_is_null(GcodeTest::evalText("(  MsG,  a )", ctx, g_values));
    zassert_equal(g_values.comment, Comment::Msg);
    zassert_str_equal(g_values.message(), "a");
}

ZTEST(gcode_ngc, test_comments_only_between_words)
{
    Context ctx{&g_params, nullptr, DU_PER_MM};
    zassert_is_null(GcodeTest::evalText("N10 (c) G0 (c) X1 (c) Z2 (c)", ctx, g_values));
    zassert_equal(g_values.words.count, 3);
    zassert_not_null(GcodeTest::evalText("G0 X1 (c) 2", ctx, g_values));
    zassert_not_null(GcodeTest::evalText("G0 X(c)1", ctx, g_values));
    zassert_not_null(GcodeTest::evalText("G0 X[1 (c) + 2]", ctx, g_values));
    zassert_not_null(GcodeTest::evalText("#1 (c) = 2", ctx, g_values));
    zassert_not_null(GcodeTest::evalText("(c) o1 sub", ctx, g_values));
    zassert_not_null(GcodeTest::evalText("N10 (c) o1 sub", ctx, g_values));
    zassert_not_null(GcodeTest::evalText("o1 (c) sub", ctx, g_values));
}

ZTEST(gcode_ngc, test_comments_on_oword_lines)
{
    const char *error;
    Stmt call = lineOf("o<s> call (c) [1] (d) [2] (e)", error);
    zassert_is_null(error);
    zassert_equal(call.kind, Node::Call);
    zassert_equal(call.fields()[0], 2);
    zassert_equal(lineOf("o1 if [1] (c)", error).kind, Node::If);
    zassert_is_null(error);
    zassert_equal(lineOf("o1 endif (c) (d)", error).kind, Node::Endif);
    zassert_is_null(error);
    lineOf("o1 if (c) [1]", error);
    zassert_not_null(error);
    lineOf("o1 return (c) [1]", error);
    zassert_not_null(error);
    Collect sink;
    zassert_is_null(run("o1 if [1] (abort, no)\nG0 X1\no1 endif (abort, no)\n", sink));
    zassert_equal(sink.count, 1);
    zassert_is_null(run("o<s> sub (abort, no)\no<s> endsub (abort, no)\no1 while [0] (abort, no)\no1 endwhile (abort, no)\n", sink));
}

ZTEST(gcode_ngc, test_comments_in_skipped_blocks_do_not_run)
{
    Collect sink;
    zassert_is_null(run("o1 if [0]\n(abort, no)\no1 else\nG0 X1\no1 endif\n", sink));
    zassert_equal(sink.count, 1);
    zassert_is_null(run("o<s> sub\n(abort, no)\no<s> endsub\n", sink));
    zassert_is_null(run("o1 while [0]\n(abort, no)\no1 endwhile\n", sink));
}

ZTEST(gcode_ngc, test_assignments_are_stored_before_the_comment_runs)
{
    Prints prints;
    const char *error = nullptr;
    zassert_not_equal(runPrint("#1 = 5 (PRINT, v #1)\n", prints, error), Program::Status::Error);
    zassert_str_equal(prints.last, "v 5.000000");
    zassert_not_equal(runPrint("#<a> = 7 (PRINT, v #<a>)\n", prints, error), Program::Status::Error);
    zassert_str_equal(prints.last, "v 7.000000");
    zassert_not_equal(runPrint("#5599 = 1 (DEBUG, on)\n", prints, error), Program::Status::Error);
    zassert_str_equal(prints.last, "on");
    Collect sink;
    zassert_str_equal(run("#1 = 7 (ABORT, stop #1)\n", sink), "stop 7.000000");
    double v;
    bool known;
    zassert_is_null(g_params.numbered(1, v, known));
    zassert_within(v, 7.0, 1e-9);
}

ZTEST(gcode_ngc, test_print_formats)
{
    Prints prints;
    const char *error = nullptr;
    const struct
    {
        const char *program;
        const char *printed;
    } cases[] = {
        {"#1 = 2.6\n(PRINT, %d#1)\n", "3"},
        {"#1 = 1.23456\n(PRINT, %f#1)\n", "1.2346"},
        {"#1 = 1.23456\n(PRINT, %.2f#1)\n", "1.23"},
        {"#1 = 1.23456\n(PRINT, %.0f#1)\n", "1"},
        {"#1 = 1.26\n(PRINT, #1 %d#1 %.1f#1 %f#1)\n", "1.260000 1 1.3 1.2600"},
        {"#<a> = 1.26\n(PRINT, %d#<A> #1)\n", "1 2"},
        {"(PRINT, 50% %x %.5x %. %.f %d)\n", "50% %x %.5x %. %.f "},
        {"(PRINT, a # b #x)\n", "a # b #x"},
        {"#<my val> = 4\n(PRINT, #<MY  Val>)\n", "4.000000"},
        {"#1 = 0.0000001\n(PRINT, #1)\n", "0.000000"},
        {"#1 = -0.0000001\n(PRINT, #1)\n", "0.000000"},
        {"#1 = -0.4\n(PRINT, %d#1)\n", "-0"},
        {"#1 = [10 ** 21]\n(PRINT, #1)\n", "1000000000000000000000.000000"},
        {"#1 = [10 ** 22]\n(PRINT, #1)\n", "######"},
    };
    for (const auto &c : cases) {
        zassert_not_equal(runPrint(c.program, prints, error), Program::Status::Error, "%s: %s", c.program, error);
        zassert_str_equal(prints.last, c.printed, "%s -> %s", c.program, prints.last);
    }
}

ZTEST(gcode_ngc, test_unreadable_parameters_print_hashes)
{
    Prints prints;
    const char *error = nullptr;
    zassert_not_equal(runPrint("(LOG, #<nope> #0 #99999999999 #<0123456789012345678901234567890123>)\n", prints, error), Program::Status::Error);
    zassert_str_equal(prints.last, "###### 0.000000 ###### ######");
    zassert_not_equal(runPrint("#5599 = 1\n(DEBUG, %d#<nope>)\n", prints, error), Program::Status::Error);
    zassert_str_equal(prints.last, "######");
    zassert_not_equal(runPrint("(PRINT, #<>)\n", prints, error), Program::Status::Error);
    zassert_str_equal(prints.last, "######");
    Collect sink;
    zassert_str_equal(run("(ABORT, a #<nope>)\n", sink), "a ######");
}

ZTEST(gcode_ngc, test_unterminated_parameter_in_a_comment_is_an_error)
{
    uint32_t line;
    for (const char *kind : {"PRINT", "DEBUG", "LOG", "ABORT"}) {
        char text[64];
        snprintf(text, sizeof(text), "(%s, a #)\n", kind);
        zassert_str_equal(parseError(text, line), "parameter not terminated", "%s", text);
        snprintf(text, sizeof(text), "(%s, a #<b)\n", kind);
        zassert_str_equal(parseError(text, line), "parameter not terminated", "%s", text);
    }
    zassert_is_null(parseError("(MSG, a #)\n(MSG, #<b)\n", line));
}

ZTEST(gcode_ngc, test_msg_does_not_expand_and_abort_does)
{
    Context ctx{&g_params, nullptr, DU_PER_MM};
    zassert_is_null(GcodeTest::evalText("(MSG, #1 #<a> %d)", ctx, g_values));
    zassert_str_equal(g_values.message(), "#1 #<a> %d");
    Collect sink;
    zassert_str_equal(run("#1 = 3.5\n(ABORT, at %.1f#1)\n", sink), "at 3.5");
}

ZTEST(gcode_ngc, test_comment_kinds_reach_the_printer)
{
    Prints prints;
    const char *error = nullptr;
    zassert_not_equal(runPrint("(PRINT, p #1)\n", prints, error), Program::Status::Error);
    zassert_equal(prints.lastKind, PrintKind::Print);
    zassert_not_equal(runPrint("(LOG, l #1)\n", prints, error), Program::Status::Error);
    zassert_equal(prints.lastKind, PrintKind::Log);
    zassert_str_equal(prints.last, "l 2.500000");
    zassert_not_equal(runPrint("#5599 = 1\n(DEBUG, d #1)\n", prints, error), Program::Status::Error);
    zassert_equal(prints.lastKind, PrintKind::Debug);
    zassert_str_equal(prints.last, "d 2.500000");
}

ZTEST(gcode_ngc, test_debug_needs_5599_above_zero)
{
    Prints prints;
    const char *error = nullptr;
    zassert_not_equal(runPrint("(DEBUG, a)\n", prints, error), Program::Status::Error);
    zassert_equal(prints.count, 0, "unset");
    zassert_not_equal(runPrint("#5599 = 0\n(DEBUG, a)\n", prints, error), Program::Status::Error);
    zassert_equal(prints.count, 0);
    zassert_not_equal(runPrint("#5599 = -1\n(DEBUG, a)\n", prints, error), Program::Status::Error);
    zassert_equal(prints.count, 0, "neg");
    zassert_not_equal(runPrint("#5599 = 2\n(DEBUG, a)\n#5599 = 0\n(DEBUG, b)\n", prints, error), Program::Status::Error);
    zassert_equal(prints.count, 1);
    zassert_str_equal(prints.last, "a");
}

ZTEST(gcode_ngc, test_log_file_comments_are_ignored)
{
    Prints prints;
    const char *error = nullptr;
    zassert_not_equal(runPrint("(LOGOPEN, /x)\n(LOGAPPEND, /x)\n(LOGCLOSE)\n(LOG, a)\n", prints, error), Program::Status::Error);
    zassert_equal(prints.count, 1);
    zassert_str_equal(prints.last, "a");
}

ZTEST(gcode_ngc, test_nothing_is_logged_in_a_dry_run)
{
    Prints prints;
    const char *error = nullptr;
    runPrint("(PRINT, a)\n(LOG, b)\n#5599 = 1\n(DEBUG, c)\nG0 X1\n", prints, error, true);
    zassert_equal(prints.count, 0);
}

ZTEST(gcode_ngc, test_n_word_only_at_the_start_as_unsigned_integer)
{
    Context ctx{&g_params, nullptr, DU_PER_MM};
    for (const char *text : {"N10 G0 X1", "n0 G0 X1", "N10.5 G0 X1", "N10 (c) G0 X1", "N10"}) {
        zassert_is_null(GcodeTest::evalText(text, ctx, g_values), "%s", text);
    }
    zassert_is_null(GcodeTest::evalText("N10 G0 X1", ctx, g_values));
    zassert_equal(g_values.words.count, 2);
    for (const char *text : {"N-5 G0 X1", "N+5 G0 X1", "N.5 G0 X1", "N5. G0 X1", "N#1 G0 X1", "N[1] G0 X1", "N G0 X1", "G0 N5 X1", "G0 X1 N5",
                             "N5 N6 G0 X1", "(c) N5 G0 X1"}) {
        zassert_not_null(GcodeTest::evalText(text, ctx, g_values), "%s", text);
    }
    uint32_t line;
    zassert_not_null(parseError("N-5 o1 sub\no1 endsub\n", line));
    zassert_is_null(parseError("M2\nN-5 o<s> sub\nG0 X1\no<s> endsub\n", line, true));
    zassert_is_null(parseError("M2\nN5 o<s> sub\nG0 X1\no<s> endsub\no<s> call\n", line, true));
}
