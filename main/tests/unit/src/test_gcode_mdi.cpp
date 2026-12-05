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

    GcodeTest::LiveParams g_params;

    struct Printed : PrintSink
    {
        char text[4][64];
        PrintKind kind[4];
        size_t count = 0;
        void print(PrintKind printKind, const char *line) override
        {
            if (count < 4) {
                kind[count] = printKind;
                strncpy(text[count], line, sizeof(text[count]) - 1);
                text[count][sizeof(text[count]) - 1] = '\0';
                count++;
            }
        }
    };

    Mdi session(PrintSink *printer = nullptr)
    {
        g_params.clear();
        memset(g_params.storage, 0, sizeof(g_params.storage));
        Mdi mdi;
        mdi.begin(*find("linuxcnc"), 0, 0, g_params, nullptr, printer);
        return mdi;
    }

    const char *interpretLine(Interpreter &interp, const char *text, StepSink &sink)
    {
        static LineValues values;
        Context ctx{&g_params, nullptr, DU_PER_MM};
        const char *err = GcodeTest::evalText(text, ctx, values);
        return err ? err : interp.line(values.words, 1, sink);
    }
}

ZTEST_SUITE(gcode_mdi, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(gcode_mdi, test_detection)
{
    for (const char *line : {"G0 Z1", "g91", "M110", "T1", "F100", "X-1", "Z.5", "z+1", "#1 = 2", "#<depth> = 0.5", "(PRINT, hi)"}) {
        zassert_true(isMdiLine(line), "%s", line);
    }
    for (const char *line : {"", "G", "move z to 0", "zero z", "mode turn", "gear", "x", "ping", "@G0 Z1", " G0"}) {
        zassert_false(isMdiLine(line), "%s", line);
    }
}

ZTEST(gcode_mdi, test_print_comment_prints_with_parameters)
{
    Printed printed;
    Mdi mdi = session(&printed);
    Collect sink;
    zassert_is_null(mdi.line("#<d> = 0.5", false, 4, sink));
    zassert_equal(printed.count, 0);
    zassert_is_null(mdi.line("(PRINT, d #<d>)", false, 4, sink));
    zassert_equal(printed.count, 1);
    zassert_true(strncmp(printed.text[0], "d 0.5", 5) == 0, "%s", printed.text[0]);
}

ZTEST(gcode_mdi, test_print_not_repeated_for_refused_line)
{
    Printed printed;
    Mdi mdi = session(&printed);
    Collect sink;
    zassert_equal_ptr(mdi.line("G0 Z1 (PRINT, go)", false, 0, sink), "queue full");
    zassert_equal(printed.count, 0);
    zassert_is_null(mdi.line("G0 Z1 (PRINT, go)", false, 4, sink));
    zassert_equal(printed.count, 1);
}

ZTEST(gcode_mdi, test_print_takes_one_queue_slot)
{
    Printed printed;
    Mdi mdi = session(&printed);
    Collect sink;
    zassert_equal_ptr(mdi.line("(PRINT, x)", false, 0, sink), "queue full");
    zassert_is_null(mdi.line("(PRINT, x)", false, 1, sink));
    zassert_equal(sink.count, 1);
    zassert_equal(sink.steps[0].kind, StepKind::Print);
    zassert_equal_ptr(mdi.line("G0 Z1 (PRINT, y)", false, 1, sink), "queue full");
    zassert_is_null(mdi.line("G0 Z1 (PRINT, y)", false, 2, sink));
    zassert_equal(sink.count, 3);
    zassert_equal(sink.steps[1].kind, StepKind::Print);
    zassert_equal(sink.steps[2].kind, StepKind::Rapid);
}

ZTEST(gcode_mdi, test_print_unreadable_parameter_prints_hashes)
{
    Printed printed;
    Mdi mdi = session(&printed);
    Collect sink;
    zassert_is_null(mdi.line("G0 Z1 (PRINT, x #5602 #<nope> #0)", false, 4, sink));
    zassert_str_equal(printed.text[0], "x ###### ###### 0.000000");
    zassert_equal(sink.count, 2);
}

ZTEST(gcode_mdi, test_print_supported_parameters_format)
{
    Printed printed;
    Mdi mdi = session(&printed);
    Collect sink;
    zassert_is_null(mdi.line("#1 = 3", false, 4, sink));
    zassert_is_null(mdi.line("(PRINT, a #1)", false, 4, sink));
    zassert_true(strncmp(printed.text[0], "a 3", 3) == 0, "%s", printed.text[0]);
}

ZTEST(gcode_mdi, test_other_comments_do_not_print)
{
    Printed printed;
    Mdi mdi = session(&printed);
    Collect sink;
    zassert_is_null(mdi.line("G0 Z1 (MSG, hello)", false, 4, sink));
    zassert_is_null(mdi.line("(just a note)", false, 4, sink));
    zassert_equal(printed.count, 0);
}

ZTEST(gcode_mdi, test_assignments_are_stored_before_the_comment_runs)
{
    Printed printed;
    Mdi mdi = session(&printed);
    Collect sink;
    zassert_is_null(mdi.line("#1 = 5 (PRINT, v #1)", false, 4, sink));
    zassert_equal(printed.count, 1);
    zassert_str_equal(printed.text[0], "v 5.000000");
    zassert_is_null(mdi.line("#5599 = 1 (DEBUG, on)", false, 4, sink));
    zassert_equal(printed.count, 2);
    zassert_equal(printed.kind[1], PrintKind::Debug);
}

ZTEST(gcode_mdi, test_comment_kinds)
{
    Printed printed;
    Mdi mdi = session(&printed);
    Collect sink;
    zassert_is_null(mdi.line("(PRINT, a)", false, 4, sink));
    zassert_is_null(mdi.line("(LOG, b %d#1)", false, 4, sink));
    zassert_is_null(mdi.line("(DEBUG, c)", false, 4, sink));
    zassert_equal(printed.count, 2);
    zassert_equal(printed.kind[0], PrintKind::Print);
    zassert_equal(printed.kind[1], PrintKind::Log);
    zassert_str_equal(printed.text[1], "b 0");
    zassert_equal(sink.count, 2);
    zassert_is_null(mdi.line("(LOGOPEN, x) (PRINT, d) (msg, e)", false, 4, sink));
    zassert_equal(printed.count, 2);
}

ZTEST(gcode_mdi, test_block_delete_line_is_refused)
{
    Printed printed;
    Mdi mdi = session(&printed);
    Collect sink;
    for (const char *text : {"/G0 Z1 (PRINT, a)", "  /G0 Z1", "/", "/(c)", "N10 /G0 Z2"}) {
        zassert_not_null(mdi.line(text, false, 4, sink), "%s", text);
    }
    zassert_str_equal(mdi.line("/G0 Z1", false, 4, sink), "block delete not in MDI");
    zassert_equal(sink.count, 0);
    zassert_equal(printed.count, 0);
    zassert_equal(mdi.zDu(), 0);
}

ZTEST(gcode_mdi, test_line_length_as_in_linuxcnc)
{
    constexpr char MOVE[] = "G0 Z1";
    Mdi mdi = session();
    Collect sink;
    static char text[MAX_LINE_LEN + 4];
    memset(text, ' ', sizeof(text));
    memcpy(text, MOVE, sizeof(MOVE) - 1);
    text[254] = '\0';
    zassert_is_null(mdi.line(text, false, 4, sink));
    text[254] = ' ';
    text[255] = '\0';
    zassert_str_equal(mdi.line(text, false, 4, sink), "line too long");
}

ZTEST(gcode_mdi, test_modal_state_kept)
{
    Mdi mdi = session();
    Collect sink;
    zassert_is_null(mdi.line("G91 G1 F100", false, 4, sink));
    zassert_is_null(mdi.line("Z1", false, 4, sink));
    zassert_is_null(mdi.line("Z1", false, 4, sink));
    zassert_equal(sink.count, 2);
    zassert_equal(sink.steps[1].kind, StepKind::Feed);
    zassert_equal(sink.steps[1].zDu, 2 * DU_PER_MM);
    zassert_equal(sink.steps[1].feed, 100 * DU_PER_MM);
}

ZTEST(gcode_mdi, test_ui_line_keeps_modals)
{
    Mdi mdi = session();
    Collect sink;
    zassert_is_null(mdi.line("G91 G1 F100", false, 4, sink));
    zassert_is_null(mdi.line("G90 G0 Z5", true, 4, sink));
    zassert_is_null(mdi.line("Z1", false, 4, sink));
    zassert_equal(sink.count, 2);
    zassert_equal(sink.steps[0].kind, StepKind::Rapid);
    zassert_equal(sink.steps[1].kind, StepKind::Feed);
    zassert_equal(sink.steps[1].zDu, 6 * DU_PER_MM);
}

ZTEST(gcode_mdi, test_diameter_follows_the_setting_until_g7_or_g8)
{
    Mdi mdi = session();
    Collect sink;
    mdi.setStartDiameter(true);
    zassert_is_null(mdi.line("G0 X10", false, 4, sink));
    zassert_equal(sink.steps[0].xDu, 5 * DU_PER_MM);
    zassert_is_null(mdi.line("G8 X10", false, 4, sink));
    zassert_equal(sink.steps[1].xDu, 10 * DU_PER_MM);
    zassert_is_null(mdi.line("X4", false, 4, sink));
    zassert_equal(sink.steps[2].xDu, 4 * DU_PER_MM);
    zassert_is_null(mdi.line("G0 X6", true, 4, sink));
    zassert_equal(sink.steps[3].xDu, 3 * DU_PER_MM);
}

ZTEST(gcode_mdi, test_ui_line_starts_fresh)
{
    Mdi mdi = session();
    Collect sink;
    zassert_is_null(mdi.line("G1 F100", false, 4, sink));
    zassert_not_null(mdi.line("Z1", true, 4, sink));
}

ZTEST(gcode_mdi, test_set_position)
{
    Mdi mdi = session();
    Collect sink;
    mdi.setPosition(3 * DU_PER_MM, DU_PER_MM);
    zassert_is_null(mdi.line("G91 G0 Z1", false, 4, sink));
    zassert_equal(sink.steps[0].zDu, 4 * DU_PER_MM);
    zassert_equal(sink.steps[0].xDu, DU_PER_MM);
}

ZTEST(gcode_mdi, test_rejected_line_changes_nothing)
{
    Mdi mdi = session();
    Collect sink;
    zassert_is_null(mdi.line("G0 Z1", false, 4, sink));
    zassert_not_null(mdi.line("G91 G1 Z1", false, 4, sink));
    zassert_not_null(mdi.line("G91 Z1", false, 0, sink));
    zassert_is_null(mdi.line("Z2", false, 4, sink));
    zassert_equal(sink.count, 2);
    zassert_equal(sink.steps[1].kind, StepKind::Rapid);
    zassert_equal(sink.steps[1].zDu, 2 * DU_PER_MM);
}

ZTEST(gcode_mdi, test_program_codes_do_nothing)
{
    Mdi mdi = session();
    Collect sink;
    zassert_is_null(mdi.line("M0", false, 0, sink));
    zassert_is_null(mdi.line("M2", false, 0, sink));
    zassert_equal(sink.count, 0);
}

ZTEST(gcode_mdi, test_spindle_angle_words_refused)
{
    Mdi mdi = session();
    Collect sink;
    zassert_not_null(mdi.line("M110", false, 4, sink));
    zassert_not_null(mdi.line("M110 R90.5", false, 4, sink));
    zassert_not_null(mdi.line("G0 Z1 R5", false, 4, sink));
    zassert_equal(sink.count, 0);
}

ZTEST(gcode_mdi, test_set_position_moves_session)
{
    Mdi mdi = session();
    Collect sink;
    mdi.setPosition(5 * DU_PER_MM, 0);
    zassert_is_null(mdi.line("G10 L20 P1 Z0", false, 4, sink));
    zassert_is_null(mdi.line("G91 G0 Z1", false, 4, sink));
    zassert_equal(sink.count, 2);
    zassert_equal(sink.steps[0].kind, StepKind::SetPosition);
    zassert_equal(sink.steps[0].axes, AXIS_Z);
    zassert_equal(sink.steps[1].zDu, DU_PER_MM);
}

ZTEST(gcode_mdi, test_wcs_kept_by_ui_line)
{
    Mdi mdi = session();
    Collect sink;
    WcsState wcs = {};
    wcs.offsetDu[1][0] = 2 * DU_PER_MM;
    mdi.setPosition(5 * DU_PER_MM, 0);
    mdi.setWcs(wcs);
    zassert_is_null(mdi.line("G55", true, 4, sink));
    zassert_equal(mdi.wcsActive(), 1);
    zassert_equal(mdi.zDu(), 3 * DU_PER_MM);
    zassert_is_null(mdi.line("G53 G0 Z0", false, 4, sink));
    zassert_equal(sink.steps[1].zDu, -2 * DU_PER_MM);
}

ZTEST(gcode_mdi, test_program_rejects_mdi_codes)
{
    Interpreter interp;
    find("linuxcnc")->begin(interp, 0, 0, DU_PER_MM, false);
    Collect sink;
    zassert_not_null(interpretLine(interp, "M110", sink));
}

ZTEST(gcode_mdi, test_probe)
{
    Mdi mdi = session();
    Collect sink;
    zassert_is_null(mdi.line("G91 G38.2 Z-5 F100", false, 4, sink));
    zassert_is_null(mdi.line("G38.5 X1", false, 4, sink));
    zassert_equal(sink.count, 2);
    zassert_equal(sink.steps[0].kind, StepKind::Probe);
    zassert_equal(sink.steps[0].zDu, -5 * DU_PER_MM);
    zassert_equal(sink.steps[0].feed, 100 * DU_PER_MM);
    zassert_equal(sink.steps[0].probe, 0);
    zassert_equal(sink.steps[1].probe, PROBE_AWAY | PROBE_NO_ERROR);
    zassert_equal(sink.steps[1].xDu, DU_PER_MM);
    sink.count = 0;
    zassert_is_null(mdi.line("Z-1", false, 4, sink));
    zassert_equal(sink.count, 1);
    zassert_equal(sink.steps[0].kind, StepKind::Probe);
    zassert_equal(sink.steps[0].probe, PROBE_AWAY | PROBE_NO_ERROR);
    zassert_not_null(mdi.line("G38.2 Z-1 X1", false, 4, sink));
    zassert_not_null(mdi.line("G38.2", false, 4, sink));
    zassert_not_null(mdi.line("G38.2 Z0", false, 4, sink));
    zassert_not_null(mdi.line("G0 G38.2 Z-1", false, 4, sink));
    zassert_not_null(mdi.line("G38.1 Z-1", false, 4, sink));
    zassert_not_null(mdi.line("G38.2 Z-1", true, 4, sink));
}

ZTEST(gcode_mdi, test_parameters)
{
    Mdi mdi = session();
    Collect sink;
    zassert_is_null(mdi.line("#<_d> = 2", false, 4, sink));
    zassert_is_null(mdi.line("G0 Z[#<_d> * 2]", false, 4, sink));
    zassert_equal(sink.count, 1);
    zassert_equal(sink.steps[0].zDu, 4 * DU_PER_MM);
    zassert_not_null(mdi.line("o<x> call", false, 4, sink));
    mdi.probeDone(-3 * DU_PER_MM, DU_PER_MM, true, -2 * DU_PER_MM);
    zassert_is_null(mdi.line("G0 Z#5063 X#5061", false, 4, sink));
    zassert_equal(sink.steps[1].zDu, -3 * DU_PER_MM);
    zassert_equal(sink.steps[1].xDu, DU_PER_MM);
    zassert_is_null(mdi.line("G0 Z#<_probe_motor>", false, 4, sink));
    zassert_equal(sink.steps[2].zDu, -2 * DU_PER_MM);
}

ZTEST(gcode_mdi, test_state_values_and_numbers_between_lines)
{
    Printed printed;
    Mdi mdi = session(&printed);
    Collect sink;
    zassert_is_null(mdi.line("G0 X3 Z-4", false, 4, sink));
    zassert_is_null(mdi.line("(PRINT, #<_x> #<_z> #<_motion_mode> #<_line>)", false, 4, sink));
    zassert_true(strncmp(printed.text[0], "3.000000 -4.000000 0.000000 2.000000", 36) == 0, "%s", printed.text[0]);
    zassert_is_null(mdi.line("#100 = 5", false, 4, sink));
    zassert_is_null(mdi.line("(PRINT, #100)", false, 4, sink));
    zassert_true(strncmp(printed.text[1], "5.000000", 8) == 0, "%s", printed.text[1]);
    zassert_str_equal(mdi.line("#<_x> = 1", false, 4, sink), "read-only parameter");
    zassert_str_equal(mdi.line("#5021 = 1", false, 4, sink), "read-only parameter");
}

ZTEST(gcode_mdi, test_selecting_a_system_sets_5220)
{
    Printed printed;
    Mdi mdi = session(&printed);
    Collect sink;
    zassert_is_null(mdi.line("G55", false, 4, sink));
    zassert_is_null(mdi.line("(PRINT, #5220)", false, 4, sink));
    zassert_true(strncmp(printed.text[0], "2.000000", 8) == 0, "%s", printed.text[0]);
}

ZTEST(gcode_mdi, test_g10_then_select_while_both_are_queued)
{
    Mdi mdi = session();
    Collect sink;
    mdi.setPosition(0, 5 * DU_PER_MM);
    zassert_is_null(mdi.line("G10 L20 P2 X0", false, LINE_STEPS_MAX, sink));
    zassert_is_null(mdi.line("G55", false, LINE_STEPS_MAX, sink));
    zassert_equal(mdi.xDu(), 0);
    zassert_equal(sink.steps[1].kind, StepKind::SelectWcs);
    zassert_equal(sink.steps[1].xDu, 0);
}

ZTEST(gcode_mdi, test_offset_write_after_a_queued_select)
{
    Mdi mdi = session();
    Collect sink;
    mdi.setPosition(0, 4 * DU_PER_MM);
    zassert_is_null(mdi.line("G55", false, LINE_STEPS_MAX, sink));
    zassert_is_null(mdi.line("#5241 = 7", false, LINE_STEPS_MAX, sink));
    zassert_equal(mdi.xDu(), 4 * DU_PER_MM);
    zassert_equal(sink.steps[1].kind, StepKind::SetOffset);
    zassert_equal(sink.steps[1].wcs, 1);
    zassert_equal(sink.steps[1].xDu, 7 * DU_PER_MM);
    zassert_is_null(mdi.line("G54", false, LINE_STEPS_MAX, sink));
    zassert_is_null(mdi.line("G55", false, LINE_STEPS_MAX, sink));
    zassert_equal(mdi.xDu(), 4 * DU_PER_MM - 7 * DU_PER_MM);
}

ZTEST(gcode_mdi, test_offset_write_and_select_on_one_line)
{
    Mdi mdi = session();
    Collect sink;
    mdi.setPosition(0, 4 * DU_PER_MM);
    zassert_is_null(mdi.line("G55 #5241 = 7", false, LINE_STEPS_MAX, sink));
    zassert_equal(sink.steps[0].kind, StepKind::SetOffset);
    zassert_equal(sink.steps[1].kind, StepKind::SelectWcs);
    zassert_equal(sink.steps[1].xDu, -3 * DU_PER_MM);
    zassert_equal(mdi.xDu(), -3 * DU_PER_MM);
}

ZTEST(gcode_mdi, test_refused_line_changes_nothing)
{
    Mdi mdi = session();
    Collect sink;
    mdi.setPosition(0, 4 * DU_PER_MM);
    zassert_str_equal(mdi.line("#100 = 5 #5241 = 7 G55", false, 1, sink), "queue full");
    zassert_equal(sink.count, 0);
    zassert_equal(mdi.wcsActive(), 0);
    zassert_is_null(mdi.line("(PRINT, #100 #5241)", false, 4, sink));
    Printed printed;
    Mdi again = session(&printed);
    zassert_str_equal(again.line("#100 = 5 #5241 = 7 G55 G1 F1 X1 Z1 (PRINT, x)", false, 1, sink), "queue full");
    zassert_is_null(again.line("(PRINT, #100 #5241)", false, 4, sink));
    zassert_true(strncmp(printed.text[0], "0.000000 0.000000", 17) == 0, "%s", printed.text[0]);
    zassert_str_equal(again.line("#100 = 5 #5241 = 7 G55 G42", false, 4, sink), "unsupported command");
    zassert_is_null(again.line("(PRINT, #100 #5241)", false, 4, sink));
    zassert_true(strncmp(printed.text[1], "0.000000 0.000000", 17) == 0, "%s", printed.text[1]);
}

ZTEST(gcode_mdi, test_a_line_with_the_most_assignments_and_words_fits)
{
    Printed printed;
    Mdi mdi = session(&printed);
    Collect sink;
    mdi.setMistOutput(true);
    zassert_is_null(mdi.line("#5221 = 1 #5241 = 1 #5261 = 1 #5281 = 1 #5301 = 1 #5321 = 1 #5223 = 1 #5243 = 1 G55 G0 X1 M7 M2 (PRINT, x)",
                             false, Mdi::MAX_LINE_STEPS, sink));
    zassert_equal(sink.count, LINE_STEPS_MAX);
}

ZTEST(gcode_mdi, test_mist_steps_follow_the_mist_output)
{
    struct Warned : WarnSink
    {
        size_t count = 0;
        void warn(uint8_t, const char *) override
        {
            count++;
        }
    } warned;
    g_params.clear();
    Mdi mdi;
    mdi.begin(*find("linuxcnc"), 0, 0, g_params, nullptr, nullptr, &warned);
    Collect sink;
    zassert_is_null(mdi.line("M7", false, 4, sink));
    zassert_is_null(mdi.line("M7", false, 4, sink));
    zassert_is_null(mdi.line("M9", false, 4, sink));
    zassert_is_null(mdi.line("M2", false, 4, sink));
    zassert_equal(sink.count, 0);
    zassert_equal(warned.count, 2);

    mdi.setMistOutput(true);
    zassert_is_null(mdi.line("M7", false, 4, sink));
    zassert_is_null(mdi.line("M9", false, 4, sink));
    zassert_is_null(mdi.line("M2", false, 4, sink));
    zassert_equal(sink.count, 3);
    zassert_equal(sink.steps[0].kind, StepKind::MistOn);
    zassert_equal(sink.steps[1].kind, StepKind::MistOff);
    zassert_equal(sink.steps[2].kind, StepKind::MistOff);
    zassert_equal(warned.count, 2);
    zassert_str_equal(mdi.line("M7 M9", false, 4, sink), "two M codes of one group");
}
