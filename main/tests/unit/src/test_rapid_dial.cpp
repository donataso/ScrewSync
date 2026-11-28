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
#include "RapidDial.hpp"

using namespace RapidDial;

namespace
{
    constexpr int32_t MAX_DU = 1000 * Gcode::DU_PER_MM;
}

ZTEST_SUITE(rapid_dial, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(rapid_dial, test_next_speed_from_max)
{
    zassert_equal(nextSpeed(0, -1, 1, MAX_DU), MAX_DU - STEP_DU_PER_MIN);
    zassert_equal(nextSpeed(0, 1, 1, MAX_DU), 0);
    zassert_equal(nextSpeed(MAX_DU - STEP_DU_PER_MIN, 1, 1, MAX_DU), 0);
    zassert_equal(nextSpeed(MAX_DU + 1, -1, 1, MAX_DU), MAX_DU - STEP_DU_PER_MIN);
}

ZTEST(rapid_dial, test_next_speed_clamps_to_min)
{
    zassert_equal(nextSpeed(0, -1, FAST_MULTIPLIER, MAX_DU), MIN_DU_PER_MIN);
    zassert_equal(nextSpeed(MIN_DU_PER_MIN, -1, 1, MAX_DU), MIN_DU_PER_MIN);
    zassert_equal(nextSpeed(MIN_DU_PER_MIN, 2, MEDIUM_MULTIPLIER, MAX_DU),
                  MIN_DU_PER_MIN + 2 * MEDIUM_MULTIPLIER * STEP_DU_PER_MIN);
    zassert_equal(nextSpeed(0, -1, 1, MIN_DU_PER_MIN / 2), MIN_DU_PER_MIN / 2);
}

ZTEST(rapid_dial, test_next_speed_rounds_read_back)
{
    constexpr int32_t SPEED = 500 * Gcode::DU_PER_MM;
    zassert_equal(nextSpeed(SPEED + ROUND_DU_PER_MIN / 3, 1, 1, MAX_DU), SPEED + STEP_DU_PER_MIN);
    zassert_equal(nextSpeed(SPEED - ROUND_DU_PER_MIN / 3, -1, 1, MAX_DU), SPEED - STEP_DU_PER_MIN);
}

ZTEST(rapid_dial, test_four_edges_per_detent)
{
    Dial d;
    zassert_equal(d.turn(-3, 0, 0, MAX_DU), 0);
    int32_t speed = d.turn(-1, 1000, 0, MAX_DU);
    zassert_equal(speed, MAX_DU - STEP_DU_PER_MIN);
    zassert_equal(d.turn(2, 2000, speed, MAX_DU), speed);
    zassert_equal(d.turn(2, 3000, speed, MAX_DU), 0);
}

ZTEST(rapid_dial, test_starts_from_given_speed)
{
    constexpr int32_t SPEED = 300 * Gcode::DU_PER_MM;
    Dial d;
    zassert_equal(d.turn(-4, 0, 0, MAX_DU), MAX_DU - STEP_DU_PER_MIN);
    zassert_equal(d.turn(4, 1000, SPEED, MAX_DU), SPEED + STEP_DU_PER_MIN);
}

ZTEST(rapid_dial, test_multiplier_from_rate)
{
    Dial d;
    zassert_equal(d.multiplier(1, 0), 1);
    d.turn(-4, 0, 0, MAX_DU);
    zassert_equal(d.multiplier(1, 300), 1);
    zassert_equal(d.multiplier(1, 150), MEDIUM_MULTIPLIER);
    zassert_equal(d.multiplier(1, 100), MEDIUM_MULTIPLIER);
    zassert_equal(d.multiplier(1, 60), FAST_MULTIPLIER);
}

ZTEST(rapid_dial, test_fast_turn_steps_by_hundred)
{
    constexpr int32_t FAST_MAX_DU = 5000 * Gcode::DU_PER_MM;
    Dial d;
    uint32_t ms = 0;
    int32_t speed = 0;
    for (int i = 0; i < 3; i++) {
        speed = d.turn(-4, ms, speed, FAST_MAX_DU);
        ms += 30;
    }
    zassert_equal(d.turn(-4, ms, speed, FAST_MAX_DU), speed - FAST_MULTIPLIER * STEP_DU_PER_MIN);
}
