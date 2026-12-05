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
#include "MistLatch.hpp"

ZTEST_SUITE(mist_latch, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(mist_latch, test_starts_off_and_in_estop)
{
    MistLatch mist;
    zassert_false(mist.on());
    zassert_false(mist.set(true));
    zassert_false(mist.toggle());
    zassert_false(mist.on());
}

ZTEST(mist_latch, test_toggles_when_not_in_estop)
{
    MistLatch mist;
    mist.setEstop(false);
    zassert_true(mist.toggle());
    zassert_true(mist.on());
    zassert_true(mist.toggle());
    zassert_false(mist.on());
    zassert_true(mist.set(true));
    zassert_true(mist.set(false));
    zassert_false(mist.on());
}

ZTEST(mist_latch, test_estop_turns_off_and_refuses_on_but_not_off)
{
    MistLatch mist;
    mist.setEstop(false);
    mist.set(true);
    mist.setEstop(true);
    zassert_false(mist.on());
    zassert_false(mist.set(true));
    zassert_false(mist.toggle());
    zassert_false(mist.on());
    zassert_true(mist.set(false));
    mist.setEstop(false);
    zassert_false(mist.on());
    zassert_true(mist.toggle());
    zassert_true(mist.on());
}
