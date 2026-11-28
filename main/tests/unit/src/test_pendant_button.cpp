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
#include "PendantButton.hpp"

using Step = PendantButton::Step;

ZTEST_SUITE(pendant_button, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(pendant_button, test_press_then_release)
{
    PendantButton b;
    zassert_equal(b.next(), Step::None);
    b.post(1, true);
    zassert_equal(b.next(), Step::Press);
    zassert_equal(b.next(), Step::None);
    b.post(1, false);
    zassert_equal(b.next(), Step::Release);
    zassert_equal(b.next(), Step::None);
}

ZTEST(pendant_button, test_tap_in_one_frame)
{
    PendantButton b;
    b.post(2, false);
    zassert_equal(b.next(), Step::Press);
    zassert_equal(b.next(), Step::Release);
    zassert_equal(b.next(), Step::None);
}

ZTEST(pendant_button, test_posts_add_up)
{
    PendantButton b;
    b.post(1, true);
    b.post(2, true);
    zassert_equal(b.next(), Step::Press);
    zassert_equal(b.next(), Step::Release);
    zassert_equal(b.next(), Step::Press);
    zassert_equal(b.next(), Step::None);
    zassert_true(b.level);
}

ZTEST(pendant_button, test_baseline_held_adopts)
{
    PendantButton b;
    b.post(0, true);
    zassert_equal(b.next(), Step::Adopt);
    zassert_true(b.level);
    b.post(1, false);
    zassert_equal(b.next(), Step::Release);
    zassert_equal(b.next(), Step::None);
}

ZTEST(pendant_button, test_baseline_then_release_before_taken)
{
    PendantButton b;
    b.post(0, true);
    b.post(1, false);
    zassert_equal(b.next(), Step::Adopt);
    zassert_true(b.level);
    zassert_equal(b.next(), Step::Release);
    zassert_equal(b.next(), Step::None);
}

ZTEST(pendant_button, test_lost_link_releases_without_edge)
{
    PendantButton b;
    b.post(1, true);
    b.post(0, false);
    zassert_equal(b.next(), Step::Press);
    zassert_equal(b.next(), Step::Adopt);
    zassert_false(b.level);
    zassert_equal(b.next(), Step::None);
}

ZTEST(pendant_button, test_capped_edges_end_at_held)
{
    PendantButton b;
    for (int i = 0; i < 3; i++) {
        b.post(15, false);
    }
    zassert_equal(b.pendingEdges, PendantButton::MAX_PENDING_EDGES);
    Step last = Step::None;
    for (Step s = b.next(); s != Step::None; s = b.next()) {
        last = s;
    }
    zassert_false(b.level);
    zassert_equal(last, Step::Release);
}
