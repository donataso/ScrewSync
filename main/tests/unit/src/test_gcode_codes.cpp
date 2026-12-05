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
#include <string.h>
#include "GcodeDialects.hpp"
#include "GcodeMdi.hpp"
#include "GcodeParser.hpp"
#include "GcodeProgram.hpp"
#include "gcode_test_util.hpp"

using namespace Gcode;

namespace
{
    struct Collect : StepSink
    {
        Step steps[16];
        size_t count = 0;
        void emit(const Step &step) override
        {
            if (count < 16) {
                steps[count++] = step;
            }
        }
    };

    struct Warnings : WarnSink
    {
        char text[16][96];
        size_t count = 0;
        void warn(uint8_t, const char *line) override
        {
            if (count < 16) {
                strncpy(text[count], line, sizeof(text[count]) - 1);
                text[count][sizeof(text[count]) - 1] = '\0';
                count++;
            }
        }
    };

    GcodeTest::LiveParams g_params;

    struct MistSource : ParamSource
    {
        bool on = false;
        bool get(const char *name, double &value, bool &length, bool &live) override
        {
            if (strcmp(name, MIST) != 0) {
                return false;
            }
            value = on;
            length = false;
            live = true;
            return true;
        }
    };

    struct Options
    {
        const char *dialect = "linuxcnc";
        Warnings *warnings = nullptr;
        bool dryRun = false;
        int32_t unitScaleDu = DU_PER_MM;
        WcsState wcs = {};
        MistSource *mist = nullptr; // a mist output: M7, M9 and the end give steps; the steps change this
        bool *unknown = nullptr;
    };

    void applyMist(MistSource &source, const Collect &sink, size_t from)
    {
        for (size_t i = from; i < sink.count; i++) {
            if (sink.steps[i].kind == StepKind::MistOn || sink.steps[i].kind == StepKind::MistOff) {
                source.on = sink.steps[i].kind == StepKind::MistOn;
            }
        }
    }

    const char *run(const char *text, Collect &sink, const Options &options = Options())
    {
        static uint8_t mem[64 * 1024];
        static Ast ast;
        static Program program;
        ast.init(mem, sizeof(mem));
        uint32_t line;
        const char *error = parse(text, strlen(text), ast, line, false, true);
        if (error) {
            return error;
        }
        g_params.clear();
        program.begin({find(options.dialect), &g_params, options.mist, nullptr, options.dryRun, nullptr, options.warnings, options.unitScaleDu, options.mist != nullptr},
                      ast, 0, 0, options.wcs);
        while (true) {
            size_t before = sink.count;
            Program::Status status = program.next(sink, 1000);
            if (options.mist) {
                applyMist(*options.mist, sink, before);
            }
            if (options.unknown) {
                *options.unknown = program.unknown();
            }
            if (status == Program::Status::Error) {
                return program.error();
            }
            if (status == Program::Status::End) {
                return nullptr;
            }
        }
    }

    double named(const char *name)
    {
        double v = -1;
        zassert_true(g_params.named(name, v), "%s", name);
        return v;
    }

    double cell(int32_t n)
    {
        double v = -1;
        bool known;
        zassert_is_null(g_params.numbered(n, v, known));
        return v;
    }

    Mdi session(Warnings *warnings = nullptr, int32_t unitScaleDu = DU_PER_MM)
    {
        g_params.clear();
        Mdi mdi;
        mdi.begin(*find("linuxcnc"), 0, 0, g_params, nullptr, nullptr, warnings, unitScaleDu);
        return mdi;
    }
}

ZTEST_SUITE(gcode_codes, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(gcode_codes, test_two_codes_of_one_group_are_refused)
{
    for (const char *text : {"G0 G1 X1", "G1 G33 X1 K1", "G1 G38.2 X1", "G90 G91", "G20 G21", "G17 G18", "G54 G55", "G10 G53", "G94 G94", "G40 G40",
                             "G49 G49", "G64 G64", "G97 G97", "M0 M1", "M0 M2", "M2 M30", "M3 M4", "M3 M5", "M7 M8", "M8 M9"}) {
        Collect sink;
        zassert_not_null(run(text, sink), "%s", text);
    }
    Collect sink;
    zassert_is_null(run("G90 G21 G17 G94 G54 G40 G49 G64 G97 M3 M7 M0\n", sink));
    zassert_equal(sink.count, 2);
    zassert_equal(sink.steps[0].kind, StepKind::SelectWcs);
    zassert_equal(sink.steps[1].kind, StepKind::Pause);
}

ZTEST(gcode_codes, test_g80_with_another_motion_code_gives_way)
{
    Collect sink;
    zassert_is_null(run("G80 G1 X1 F10\nG1 G80 X2\nG80 G80\n", sink));
    zassert_equal(sink.count, 2);
    zassert_equal(sink.steps[0].xDu, DU_PER_MM);
    zassert_equal(sink.steps[1].xDu, 2 * DU_PER_MM);
    Collect other;
    zassert_not_null(run("G80 G1 G0 X1 F10\n", other));
}

ZTEST(gcode_codes, test_axis_words_need_a_motion_code)
{
    Collect sink;
    zassert_not_null(run("X1\n", sink));
    zassert_not_null(run("G80 X1\n", sink));
    zassert_not_null(run("G53 X1\n", sink));
    zassert_not_null(run("G1 F10 X1\nG80\nX2\n", sink));
    zassert_is_null(run("G80 G10 L20 P1 X0\n", sink));
    zassert_not_null(run("G1 F10 G10 L20 P1 X0\n", sink));
    zassert_not_null(run("G33 Z-1\n", sink));
    zassert_not_null(run("G38.2 F1\n", sink));
}

ZTEST(gcode_codes, test_motion_mode_and_plane_follow_the_codes)
{
    Collect sink;
    zassert_is_null(run("#<a> = #<_motion_mode> #<p> = #<_plane>\nG0\n#<b> = #<_motion_mode>\nG1\n#<c> = #<_motion_mode>\n"
                        "G80\n#<d> = #<_motion_mode>\nG18\n#<q> = #<_plane>\nG17\n#<r> = #<_plane>\n",
                        sink));
    zassert_within(named("a"), 800.0, 1e-9);
    zassert_within(named("p"), 170.0, 1e-9);
    zassert_within(named("b"), 0.0, 1e-9);
    zassert_within(named("c"), 10.0, 1e-9);
    zassert_within(named("d"), 800.0, 1e-9);
    zassert_within(named("q"), 180.0, 1e-9);
    zassert_within(named("r"), 170.0, 1e-9);
    zassert_is_null(run("G33 Z-1 K1\n#<a> = #<_motion_mode>\n", sink));
    zassert_within(named("a"), 330.0, 1e-9);
}

ZTEST(gcode_codes, test_probe_is_modal)
{
    Collect sink;
    zassert_is_null(run("G1 F100\nG38.2 Z-1\n#<a> = #<_motion_mode>\nG38.3 Z-2\n#<b> = #<_motion_mode>\nG38.4 Z-3\n#<c> = #<_motion_mode>\n"
                        "G38.5 Z-4\n#<d> = #<_motion_mode>\nZ-5\n#<e> = #<_motion_mode>\nG0 Z0\n#<f> = #<_motion_mode>\n",
                        sink));
    zassert_within(named("a"), 382.0, 1e-9);
    zassert_within(named("b"), 383.0, 1e-9);
    zassert_within(named("c"), 384.0, 1e-9);
    zassert_within(named("d"), 385.0, 1e-9);
    zassert_within(named("e"), 385.0, 1e-9);
    zassert_within(named("f"), 0.0, 1e-9);
    zassert_equal(sink.count, 6);
    zassert_equal(sink.steps[0].probe, 0);
    zassert_equal(sink.steps[1].probe, PROBE_NO_ERROR);
    zassert_equal(sink.steps[2].probe, PROBE_AWAY);
    zassert_equal(sink.steps[3].probe, PROBE_AWAY | PROBE_NO_ERROR);
    zassert_equal(sink.steps[4].kind, StepKind::Probe);
    zassert_equal(sink.steps[4].probe, PROBE_AWAY | PROBE_NO_ERROR);
    zassert_equal(sink.steps[4].zDu, -5 * DU_PER_MM);
    zassert_equal(sink.steps[5].kind, StepKind::Rapid);
    zassert_not_null(run("G1 F100\nG38.2 Z-1\nX1 Z1\n", sink));
    zassert_not_null(run("G1 F100\nG38.2 Z-1\nG53 Z0\n", sink));
}

ZTEST(gcode_codes, test_ignored_codes_warn_with_their_line)
{
    Collect sink;
    Warnings warnings;
    Options options;
    options.warnings = &warnings;
    zassert_is_null(run("M3 S100 M7 T1\nM5 M9\nG17 G40 G49 G64 P1 Q1 G97\nM4 M8\n", sink, options));
    zassert_equal(sink.count, 0);
    const char *expected[] = {"line 1: M3 ignored", "line 1: M7 ignored", "line 1: S ignored", "line 1: T ignored", "line 2: M5 ignored",
                              "line 3: G17 ignored", "line 3: G40 ignored", "line 3: G49 ignored", "line 3: G64 ignored", "line 3: G97 ignored",
                              "line 4: M4 ignored", "line 4: M8 ignored"};
    zassert_equal(warnings.count, sizeof(expected) / sizeof(expected[0]));
    for (size_t i = 0; i < warnings.count; i++) {
        zassert_str_equal(warnings.text[i], expected[i]);
    }
}

ZTEST(gcode_codes, test_a_dry_run_is_silent)
{
    Collect sink;
    Warnings warnings;
    Options options;
    options.warnings = &warnings;
    options.dryRun = true;
    zassert_is_null(run("M3 S100\nG17 G64 P1\n", sink, options));
    zassert_equal(warnings.count, 0);
}

ZTEST(gcode_codes, test_an_ignored_code_warns_once_for_each_run)
{
    Collect sink;
    Warnings warnings;
    Options options;
    options.warnings = &warnings;
    zassert_is_null(run("#1 = 0\no1 while [#1 LT 3]\nM3\n#1 = [#1 + 1]\no1 endwhile\nM3 M7\nM7\n", sink, options));
    zassert_equal(warnings.count, 2);
    zassert_str_equal(warnings.text[0], "line 3: M3 ignored");
    zassert_str_equal(warnings.text[1], "line 6: M7 ignored");
    zassert_is_null(run("M3\n", sink, options));
    zassert_equal(warnings.count, 3);
}

ZTEST(gcode_codes, test_a_refused_line_gives_no_steps_after_the_error)
{
    Collect sink;
    Warnings warnings;
    Options options;
    options.warnings = &warnings;
    zassert_not_null(run("G96 S100\n", sink, options));
    zassert_equal(sink.count, 0);
    zassert_equal(warnings.count, 0);
}

ZTEST(gcode_codes, test_words_that_no_code_uses_are_refused)
{
    for (const char *text : {"S-1", "G1 F10 X1 P1", "G1 F10 X1 Q1", "G1 F10 X1 L20", "G1 F10 X1 K1", "G17 P1", "M3 P1", "G64 L1", "G64 K1", "G33 Z-1 K1 F10",
                             "G33 Z-1", "G33 K1", "S1 S2", "G96 S100", "G7", "G10 L20 P1 Z0 K1", "G1 F10 X1 R1", "G2 X1 I1", "T1 T2", "T-1", "T1.5", "T1.001"}) {
        Collect sink;
        zassert_not_null(run(text, sink), "%s", text);
    }
    for (const char *text : {"S0", "S100", "G64 P-1 Q-1", "G64", "G64 P0.05", "G10 L20 P1 Z0 Q1", "G1 F10 X1 T3", "G33 Z-1 K1", "T0", "T1.00005", "T2.99995"}) {
        Collect sink;
        zassert_is_null(run(text, sink), "%s", text);
    }
}

ZTEST(gcode_codes, test_m2_does_the_linuxcnc_actions)
{
    Options options;
    options.wcs.offsetDu[1][0] = 2 * DU_PER_MM;
    options.wcs.offsetDu[1][1] = 1 * DU_PER_MM;
    Collect sink;
    zassert_is_null(run("G55 G0 Z1\n#5220 = 3\nM2\nG0 Z5\n", sink, options));
    zassert_equal(sink.count, 4);
    zassert_equal(sink.steps[0].kind, StepKind::SelectWcs);
    zassert_equal(sink.steps[0].zDu, -2 * DU_PER_MM);
    zassert_equal(sink.steps[0].xDu, -1 * DU_PER_MM);
    zassert_equal(sink.steps[1].kind, StepKind::Rapid);
    zassert_equal(sink.steps[1].zDu, 1 * DU_PER_MM);
    zassert_equal(sink.steps[2].kind, StepKind::ResetWcs);
    zassert_equal(sink.steps[2].wcs, 0);
    zassert_equal(sink.steps[2].zDu, 3 * DU_PER_MM);
    zassert_equal(sink.steps[2].xDu, 0);
    zassert_equal(sink.steps[3].kind, StepKind::End);
    zassert_within(cell(5220), 1.0, 1e-9);
}

ZTEST(gcode_codes, test_m2_sets_5220_when_no_system_changes)
{
    Collect sink;
    zassert_is_null(run("#5220 = 3\nM30\n", sink));
    zassert_equal(sink.count, 1);
    zassert_equal(sink.steps[0].kind, StepKind::End);
    zassert_within(cell(5220), 1.0, 1e-9);
}

ZTEST(gcode_codes, test_m2_loads_a_changed_offset_of_g54)
{
    Collect sink;
    zassert_is_null(run("#5223 = 2\nG0 Z1\nM2\n", sink));
    zassert_equal(sink.count, 4);
    zassert_equal(sink.steps[0].kind, StepKind::SetOffset);
    zassert_equal(sink.steps[2].kind, StepKind::ResetWcs);
    zassert_equal(sink.steps[2].zDu, -1 * DU_PER_MM);
}

ZTEST(gcode_codes, test_m2_resets_the_modal_state)
{
    Warnings warnings;
    Mdi mdi = session(&warnings);
    Collect sink;
    zassert_is_null(mdi.line("G91 G18 G20 G55 G0", false, 8, sink));
    zassert_is_null(mdi.line("M2", false, 8, sink));
    zassert_is_null(mdi.line("#<a> = #<_absolute> #<b> = #<_plane> #<c> = #<_motion_mode> #<d> = #<_coord_system> #<e> = #<_imperial>", false, 8, sink));
    zassert_within(named("a"), 1.0, 1e-9);
    zassert_within(named("b"), 170.0, 1e-9);
    zassert_within(named("c"), 10.0, 1e-9);
    zassert_within(named("d"), 540.0, 1e-9);
    zassert_within(named("e"), 1.0, 1e-9);
    zassert_within(cell(5220), 1.0, 1e-9);
    zassert_equal(sink.count, 2);
    zassert_equal(sink.steps[0].kind, StepKind::SelectWcs);
    zassert_equal(sink.steps[1].kind, StepKind::ResetWcs);
    zassert_equal(mdi.wcsActive(), 0);
}

ZTEST(gcode_codes, test_mdi_warns_about_ignored_codes)
{
    Warnings warnings;
    Mdi mdi = session(&warnings);
    Collect sink;
    zassert_is_null(mdi.line("M3 S100", false, 8, sink));
    zassert_equal(warnings.count, 2);
    zassert_str_equal(warnings.text[0], "M3 ignored");
    zassert_str_equal(warnings.text[1], "S ignored");
    zassert_not_null(mdi.line("G96 S100", false, 8, sink));
    zassert_equal(warnings.count, 2);
}

ZTEST(gcode_codes, test_a_program_starts_without_a_motion_mode)
{
    Collect sink;
    zassert_not_null(run("X1\n", sink));
    Mdi mdi = session();
    zassert_not_null(mdi.line("X1", false, 8, sink));
}

ZTEST(gcode_codes, test_lathecode_end_of_file_does_the_m2_actions)
{
    Options options;
    options.dialect = "lathecode";
    options.wcs.offsetDu[1][0] = 2 * DU_PER_MM;
    Collect sink;
    zassert_is_null(run("G55\nG1 Z1 F10\n#5220 = 4\n", sink, options));
    zassert_equal(sink.count, 4);
    zassert_equal(sink.steps[1].kind, StepKind::Feed);
    zassert_equal(sink.steps[2].kind, StepKind::ResetWcs);
    zassert_equal(sink.steps[2].zDu, 3 * DU_PER_MM);
    zassert_equal(sink.steps[3].kind, StepKind::End);
    zassert_equal(sink.steps[3].line, 3);
    zassert_within(cell(5220), 1.0, 1e-9);

    Collect once;
    zassert_is_null(run("G1 Z1 F10\nM30\n", once, options));
    zassert_equal(once.count, 2);
    zassert_equal(once.steps[1].kind, StepKind::End);
}

ZTEST(gcode_codes, test_other_dialects_and_routines_get_no_end_actions)
{
    Options routine;
    routine.dialect = "ngc";
    Collect sink;
    zassert_is_null(run("G0 X1\n", sink, routine));
    zassert_equal(sink.count, 1);
    Collect program;
    zassert_is_null(run("G0 X1\n", program));
    zassert_equal(program.count, 1);
}

ZTEST(gcode_codes, test_the_start_unit_applies_to_programs_and_mdi)
{
    Options options;
    options.unitScaleDu = DU_PER_INCH;
    Collect sink;
    zassert_is_null(run("G1 F1 X1\nG21 X2\n#<a> = #<_imperial>\n", sink, options));
    zassert_equal(sink.steps[0].xDu, DU_PER_INCH);
    zassert_equal(sink.steps[0].feed, DU_PER_INCH);
    zassert_equal(sink.steps[1].xDu, 2 * DU_PER_MM);
    zassert_within(named("a"), 0.0, 1e-9);

    options.dialect = "lathecode";
    Collect lathe;
    zassert_is_null(run("X1 F1\n", lathe, options));
    zassert_equal(lathe.steps[0].xDu, DU_PER_INCH);

    Mdi mdi = session(nullptr, DU_PER_INCH);
    Collect mdiSteps;
    zassert_is_null(mdi.line("G1 F1 X1", false, 8, mdiSteps));
    zassert_equal(mdiSteps.steps[0].xDu, DU_PER_INCH);
    zassert_is_null(mdi.line("G0 X2", true, 8, mdiSteps));
    zassert_equal(mdiSteps.steps[1].xDu, 2 * DU_PER_INCH);
    mdi.setStartUnit(DU_PER_MM);
    zassert_is_null(mdi.line("G0 X3", true, 8, mdiSteps));
    zassert_equal(mdiSteps.steps[2].xDu, 3 * DU_PER_MM);
}

ZTEST(gcode_codes, test_m2_clears_the_feed)
{
    Mdi mdi = session();
    Collect sink;
    zassert_is_null(mdi.line("G1 F10 X1", false, 8, sink));
    zassert_is_null(mdi.line("#<a> = #<_feed>", false, 8, sink));
    zassert_within(named("a"), 10.0, 1e-9);
    zassert_is_null(mdi.line("M2", false, 8, sink));
    zassert_is_null(mdi.line("#<a> = #<_feed>", false, 8, sink));
    zassert_within(named("a"), 0.0, 1e-9);
    zassert_not_null(mdi.line("G1 X2", false, 8, sink));
}

ZTEST(gcode_codes, test_a_line_that_does_not_fit_does_not_warn)
{
    Warnings warnings;
    Mdi mdi = session(&warnings);
    Collect sink;
    zassert_str_equal(mdi.line("M3 G0 Z1", false, 0, sink), "queue full");
    zassert_equal(warnings.count, 0);
    zassert_is_null(mdi.line("M3 G0 Z1", false, 4, sink));
    zassert_equal(warnings.count, 1);
}

ZTEST(gcode_codes, test_the_mdi_unit_follows_the_setting_until_g20_or_g21)
{
    Mdi mdi = session(nullptr, DU_PER_INCH);
    Collect sink;
    zassert_is_null(mdi.line("G1 F1 X1", false, 8, sink));
    zassert_equal(sink.steps[0].xDu, DU_PER_INCH);
    mdi.setStartUnit(DU_PER_MM);
    zassert_is_null(mdi.line("X2", false, 8, sink));
    zassert_equal(sink.steps[1].xDu, 2 * DU_PER_MM);
    zassert_is_null(mdi.line("G20", false, 8, sink));
    mdi.setStartUnit(DU_PER_MM);
    zassert_is_null(mdi.line("M2", false, 8, sink));
    zassert_is_null(mdi.line("G1 F1 X3", false, 8, sink));
    zassert_equal(sink.steps[2].xDu, 3 * DU_PER_INCH);
}

ZTEST(gcode_codes, test_mdi_warns_each_time)
{
    Warnings warnings;
    Mdi mdi = session(&warnings);
    Collect sink;
    zassert_is_null(mdi.line("M3", false, 8, sink));
    zassert_is_null(mdi.line("M3", false, 8, sink));
    zassert_equal(warnings.count, 2);
}

ZTEST(gcode_codes, test_f_is_in_the_unit_before_the_line)
{
    Collect sink;
    zassert_is_null(run("G21\nG1 F10 X1\nG20 F10 X2\n", sink));
    zassert_equal(sink.steps[0].feed, 10 * DU_PER_MM);
    zassert_equal(sink.steps[1].feed, 10 * DU_PER_MM);
    zassert_equal(sink.steps[1].xDu, 2 * DU_PER_INCH);
    zassert_is_null(run("G21\nG33 Z-1 K1\nG20 G33 Z-2 K1\n", sink));
    zassert_equal(sink.steps[3].feed, DU_PER_INCH);
}

ZTEST(gcode_codes, test_m7_and_m9_give_steps_with_a_mist_output)
{
    Collect sink;
    Warnings warnings;
    MistSource mist;
    Options options;
    options.mist = &mist;
    options.warnings = &warnings;
    zassert_is_null(run("M7\nG0 X1\nM9\nM8\n", sink, options));
    zassert_equal(sink.count, 3);
    zassert_equal(sink.steps[0].kind, StepKind::MistOn);
    zassert_equal(sink.steps[1].kind, StepKind::Rapid);
    zassert_equal(sink.steps[2].kind, StepKind::MistOff);
    zassert_equal(warnings.count, 1);
    zassert_str_equal(warnings.text[0], "line 4: M8 ignored");
}

ZTEST(gcode_codes, test_mist_comes_before_the_move_and_after_f)
{
    Collect sink;
    MistSource mist;
    Options options;
    options.mist = &mist;
    zassert_is_null(run("G55 G1 X1 F10 M7\n", sink, options));
    zassert_equal(sink.count, 3);
    zassert_equal(sink.steps[0].kind, StepKind::MistOn);
    zassert_equal(sink.steps[1].kind, StepKind::SelectWcs);
    zassert_equal(sink.steps[2].kind, StepKind::Feed);
    sink.count = 0;
    zassert_is_null(run("G1 X1 F10 M9\n", sink, options));
    zassert_equal(sink.steps[0].kind, StepKind::MistOff);
    zassert_equal(sink.steps[1].kind, StepKind::Feed);
}

ZTEST(gcode_codes, test_m2_and_m30_turn_mist_off_and_a_percent_end_does_not)
{
    for (const char *end : {"M2", "M30"}) {
        Collect sink;
        MistSource mist;
        Options options;
        options.mist = &mist;
        char text[32];
        snprintf(text, sizeof(text), "M7\n%s\n", end);
        zassert_is_null(run(text, sink, options));
        zassert_equal(sink.count, 3, "%s", end);
        zassert_equal(sink.steps[1].kind, StepKind::MistOff, "%s", end);
        zassert_equal(sink.steps[2].kind, StepKind::End, "%s", end);
        zassert_false(mist.on);
    }
    Collect sink;
    MistSource mist;
    Options options;
    options.mist = &mist;
    zassert_is_null(run("G55\nM2\n", sink, options));
    zassert_equal(sink.steps[1].kind, StepKind::ResetWcs);
    zassert_equal(sink.steps[2].kind, StepKind::MistOff);
    sink.count = 0;
    zassert_is_null(run("%\nM7\n%\n", sink, options));
    zassert_true(mist.on);
    zassert_equal(sink.count, 1);
}

ZTEST(gcode_codes, test_the_end_of_a_lathecode_file_turns_mist_off)
{
    Collect sink;
    MistSource mist;
    Options options;
    options.mist = &mist;
    options.dialect = "lathecode";
    zassert_is_null(run("G1 X1 F10\n", sink, options));
    zassert_equal(sink.count, 3);
    zassert_equal(sink.steps[1].kind, StepKind::MistOff);
    zassert_equal(sink.steps[2].kind, StepKind::End);
}

ZTEST(gcode_codes, test_without_a_mist_output_m7_warns_and_m9_does_not)
{
    Collect sink;
    Warnings warnings;
    Options options;
    options.warnings = &warnings;
    zassert_is_null(run("M7\nM7\nM9\nM2\n", sink, options));
    zassert_equal(sink.count, 1);
    zassert_equal(sink.steps[0].kind, StepKind::End);
    zassert_equal(warnings.count, 1);
    zassert_str_equal(warnings.text[0], "line 1: M7 ignored");
}

ZTEST(gcode_codes, test_with_a_mist_output_nothing_warns)
{
    Collect sink;
    Warnings warnings;
    MistSource mist;
    Options options;
    options.mist = &mist;
    options.warnings = &warnings;
    zassert_is_null(run("M7\nM9\n", sink, options));
    zassert_equal(warnings.count, 0);
}

ZTEST(gcode_codes, test_mist_codes_of_one_group_are_refused)
{
    Collect sink;
    MistSource mist;
    Options options;
    options.mist = &mist;
    zassert_str_equal(run("M7 M9\n", sink, options), "two M codes of one group");
    zassert_str_equal(run("M7 M8\n", sink, options), "two M codes of one group");
    zassert_str_equal(run("M7 M9\n", sink), "two M codes of one group");
}

ZTEST(gcode_codes, test_mist_reads_the_state_after_the_steps_before_it)
{
    Collect sink;
    MistSource mist;
    Options options;
    options.mist = &mist;
    zassert_is_null(run("M7\n#<a> = #<_mist>\nM9\n#<b> = #<_mist>\n", sink, options));
    zassert_within(named("a"), 1.0, 1e-9);
    zassert_within(named("b"), 0.0, 1e-9);
    mist.on = true;
    zassert_is_null(run("#<a> = #<_mist>\n", sink, options));
    zassert_within(named("a"), 1.0, 1e-9);
    zassert_str_equal(run("#<_mist> = 1\n", sink, options), "read-only parameter");
}

ZTEST(gcode_codes, test_mist_is_zero_without_a_mist_output)
{
    Collect sink;
    zassert_is_null(run("M7\n#<a> = #<_mist>\n", sink));
    zassert_within(named("a"), 0.0, 1e-9);
}

ZTEST(gcode_codes, test_mist_is_unknown_in_a_dry_run)
{
    Collect sink;
    MistSource mist;
    bool unknown = false;
    Options options;
    options.mist = &mist;
    options.dryRun = true;
    options.unknown = &unknown;
    zassert_is_null(run("#<a> = #<_mist>\nG0 X1\n", sink, options));
    zassert_true(unknown);
    options.dryRun = false;
    zassert_is_null(run("#<a> = #<_mist>\nG0 X1\n", sink, options));
    zassert_false(unknown);
}
