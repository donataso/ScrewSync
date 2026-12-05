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
#include "PendantLayers.hpp"

using namespace PendantLayers;

namespace
{
    void expectPost(const Post &p, bool due, uint8_t edges, bool held)
    {
        zassert_equal(p.due, due);
        zassert_equal(p.edges, edges);
        zassert_equal(p.held, held);
    }
}

ZTEST_SUITE(pendant_layers, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(pendant_layers, test_release_follows_press_layer)
{
    Router r;
    Post out[COUNT];
    r.route(0, 1, true, true, out);
    expectPost(out[0], false, 0, false);
    expectPost(out[1], true, 1, true);
    zassert_equal(r.layer(0), 1u);

    r.route(0, 1, false, false, out);
    expectPost(out[0], false, 0, false);
    expectPost(out[1], true, 1, false);
}

ZTEST(pendant_layers, test_press_takes_active_layer)
{
    Router r;
    Post out[COUNT];
    r.route(2, 1, true, false, out);
    expectPost(out[0], true, 1, true);
    r.route(2, 1, false, true, out);
    expectPost(out[0], true, 1, false);
    expectPost(out[1], false, 0, false);
    r.route(2, 1, true, true, out);
    expectPost(out[1], true, 1, true);
    zassert_equal(r.layer(2), 1u);
}

ZTEST(pendant_layers, test_frame_splits_release_and_press)
{
    Router r;
    Post out[COUNT];
    r.route(1, 1, true, true, out);
    r.route(1, 2, true, false, out);
    expectPost(out[1], true, 1, false);
    expectPost(out[0], true, 1, true);
    zassert_equal(r.layer(1), 0u);

    r.route(1, 3, false, true, out);
    expectPost(out[0], true, 1, false);
    expectPost(out[1], true, 2, false);
}

ZTEST(pendant_layers, test_no_edges_and_reset)
{
    Router r;
    Post out[COUNT];
    r.route(0, 0, true, true, out);
    expectPost(out[0], false, 0, false);
    expectPost(out[1], false, 0, false);
    r.route(0, 1, true, true, out);
    r.reset();
    zassert_equal(r.layer(0), 0u);
    r.route(PendantLink::MAX_BUTTONS, 1, true, true, out);
    expectPost(out[1], false, 0, false);
}
