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
#include "JogRatio.hpp"

using Jog::jogSteps;

// 800 motor steps/rev, 600 handwheel pulses (1200 counts)/rev, 40000 du screw pitch.

ZTEST_SUITE(jog_ratio, NULL, NULL, NULL, NULL, NULL);

ZTEST(jog_ratio, test_no_count_change_no_steps)
{
    double remainder = 0;
    zassert_equal(jogSteps(0, 800, 600.0f, 40000, 40000, remainder), 0);
    zassert_equal(remainder, 0.0);
}

ZTEST(jog_ratio, test_travel_equal_to_pitch_moves_one_motor_revolution)
{
    double remainder = 0;
    zassert_equal(jogSteps(1200, 800, 600.0f, 40000, 40000, remainder), 800);
}

ZTEST(jog_ratio, test_negative_turn_moves_back)
{
    double remainder = 0;
    zassert_equal(jogSteps(-1200, 800, 600.0f, 40000, 40000, remainder), -800);
}

ZTEST(jog_ratio, test_larger_travel_scales_up)
{
    double remainder = 0;
    zassert_equal(jogSteps(1200, 800, 600.0f, 400000, 40000, remainder), 8000);
}

ZTEST(jog_ratio, test_smaller_travel_scales_down)
{
    double remainder = 0;
    zassert_equal(jogSteps(1200, 800, 600.0f, 4000, 40000, remainder), 80);
}

ZTEST(jog_ratio, test_single_counts_with_small_travel_add_up)
{
    double remainder = 0;
    int64_t total = 0;
    for (int i = 0; i < 1200; i++) {
        total += jogSteps(1, 800, 600.0f, 4000, 40000, remainder);
    }
    zassert_within(total, 80, 1, "got %lld", (long long)total);
}

ZTEST(jog_ratio, test_there_and_back_returns_to_start)
{
    double remainder = 0;
    int64_t total = 0;
    for (int i = 0; i < 250; i++) {
        total += jogSteps(1, 800, 600.0f, 40000, 40000, remainder);
    }
    for (int i = 0; i < 250; i++) {
        total += jogSteps(-1, 800, 600.0f, 40000, 40000, remainder);
    }
    zassert_equal(total, 0, "got %lld", (long long)total);
}

ZTEST(jog_ratio, test_smoother_spreads_a_slow_move)
{
    Jog::Smoother s;
    s.add(100, 1000);
    zassert_equal(s.take(1000), 0);
    int64_t half = s.take(1075);
    zassert_within(half, 50, 1, "got %lld", (long long)half);
    zassert_equal(half + s.take(1150), 100);
    zassert_equal(s.pending(), 0);
}

ZTEST(jog_ratio, test_smoother_follows_a_fast_turn)
{
    Jog::Smoother s;
    s.add(10, 1000);
    s.add(10, 1002);
    zassert_equal(s.take(1004), 20);
}

ZTEST(jog_ratio, test_smoother_reverse_cancels_pending)
{
    Jog::Smoother s;
    s.add(100, 1000);
    int64_t moved = s.take(1030);
    s.add(-100, 1040);
    int64_t total = moved;
    for (uint32_t t = 1042; t <= 1200; t += 2) {
        total += s.take(t);
    }
    zassert_equal(total, 0, "got %lld", (long long)total);
}
