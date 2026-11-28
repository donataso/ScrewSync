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
#include "QuadDecoder.hpp"

namespace
{
    // State = A << 1 | B, A leading.
    constexpr uint8_t FORWARD[] = {0b00, 0b10, 0b11, 0b01, 0b00};

    int run(const uint8_t *states, size_t len)
    {
        int total = 0;
        for (size_t i = 1; i < len; i++) {
            total += QuadDecoder::step(states[i - 1], states[i]);
        }
        return total;
    }
}

ZTEST(quad_decoder, test_forward_cycle_counts_four)
{
    zassert_equal(run(FORWARD, sizeof(FORWARD)), 4);
}

ZTEST(quad_decoder, test_reverse_cycle_counts_minus_four)
{
    const uint8_t reverse[] = {0b00, 0b01, 0b11, 0b10, 0b00};
    zassert_equal(run(reverse, sizeof(reverse)), -4);
}

ZTEST(quad_decoder, test_bounce_on_one_line_cancels)
{
    const uint8_t bounce[] = {0b00, 0b10, 0b00, 0b10, 0b00};
    zassert_equal(run(bounce, sizeof(bounce)), 0);
}

ZTEST(quad_decoder, test_no_change_and_missed_edge_count_nothing)
{
    for (uint8_t s = 0; s < 4; s++) {
        zassert_equal(QuadDecoder::step(s, s), 0);
        zassert_equal(QuadDecoder::step(s, s ^ 0b11), 0);
    }
}

ZTEST_SUITE(quad_decoder, nullptr, nullptr, nullptr, nullptr, nullptr);
