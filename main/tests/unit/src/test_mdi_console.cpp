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
#include "MdiConsole.hpp"

using Display::Detail::MdiConsole;
using State = MdiConsole::State;

namespace
{
    const char *resultOf(const MdiConsole &c, size_t index)
    {
        static char out[MdiConsole::RESULT_MAX];
        c.result(index, out, sizeof(out));
        return out;
    }
}

ZTEST_SUITE(mdi_console, NULL, NULL, NULL, NULL, NULL);

ZTEST(mdi_console, test_refused_line_fails)
{
    MdiConsole c;
    c.sent("G1 X5", "err not homed");
    zassert_equal(c.count(), 1);
    zassert_equal(c.row(0).state, State::Failed);
    zassert_str_equal(resultOf(c, 0), "err");
}

ZTEST(mdi_console, test_line_without_steps_is_done)
{
    MdiConsole c;
    c.sent("G21", "ok free=100 steps=0 done=7");
    zassert_equal(c.row(0).state, State::Done);
}

ZTEST(mdi_console, test_progress_then_done)
{
    MdiConsole c;
    c.sent("G91 G0 Z1 X1 Z2", "ok free=97 steps=3 done=10");
    c.update(10, true, "");
    zassert_str_equal(resultOf(c, 0), "1/3");
    c.update(11, true, "");
    zassert_str_equal(resultOf(c, 0), "2/3");
    c.update(13, false, "");
    zassert_equal(c.row(0).state, State::Done);
    zassert_str_equal(resultOf(c, 0), "ok");
}

ZTEST(mdi_console, test_single_step_runs)
{
    MdiConsole c;
    c.sent("G1 Z5", "ok free=99 steps=1 done=0");
    c.update(0, true, "");
    zassert_str_equal(resultOf(c, 0), "run");
}

ZTEST(mdi_console, test_stop_and_failure_end_the_row)
{
    MdiConsole c;
    c.sent("G1 Z5", "ok free=99 steps=1 done=0");
    c.update(0, false, "");
    zassert_equal(c.row(0).state, State::Stopped);
    c.sent("G1 Z6", "ok free=99 steps=1 done=0");
    c.update(0, false, "axis disabled");
    zassert_equal(c.row(1).state, State::Failed);
}

ZTEST(mdi_console, test_log_keeps_the_newest_rows)
{
    MdiConsole c;
    char line[16];
    for (size_t i = 0; i < MdiConsole::ROWS + 2; i++) {
        snprintf(line, sizeof(line), "G4 P%u", (unsigned)i);
        c.sent(line, "ok free=100 steps=0 done=0");
    }
    zassert_equal(c.count(), MdiConsole::ROWS);
    zassert_str_equal(c.row(0).line, "G4 P2");
    zassert_str_equal(c.row(MdiConsole::ROWS - 1).line, "G4 P9");
}

ZTEST(mdi_console, test_history_steps_and_keeps_the_draft)
{
    MdiConsole c;
    c.sent("G1 Z1", "ok free=100 steps=0 done=0");
    c.sent("G1 Z2", "ok free=100 steps=0 done=0");
    zassert_str_equal(c.older("G1 Z"), "G1 Z2");
    zassert_str_equal(c.older("ignored"), "G1 Z1");
    zassert_str_equal(c.older("ignored"), "G1 Z1");
    zassert_str_equal(c.newer("ignored"), "G1 Z2");
    zassert_str_equal(c.newer("ignored"), "G1 Z");
}

ZTEST(mdi_console, test_history_skips_repeats_and_blanks)
{
    MdiConsole c;
    c.sent("G1 Z1", "ok free=100 steps=0 done=0");
    c.sent("  G1 Z1 ", "ok free=100 steps=0 done=0");
    c.sent("   ", "ok free=100 steps=0 done=0");
    zassert_equal(c.count(), 2);
    zassert_str_equal(c.older(""), "G1 Z1");
    zassert_str_equal(c.older(""), "G1 Z1");
}
