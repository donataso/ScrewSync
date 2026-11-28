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
#include <string.h>
#include "PendantLink.hpp"
#include "PendantSession.hpp"

using namespace PendantSession;
using PendantLink::Channel;

namespace
{
    const PendantLink::Layout LAYOUT = {{{Channel::Encoder, 3}, {Channel::Button, 3}, {Channel::Led, 2}}, 3};

    struct Frame
    {
        uint8_t payload[PendantLink::MAX_FRAME];
        size_t len;
    };

    Frame parse(const uint8_t *wire, size_t len)
    {
        PendantLink::FrameParser parser;
        Frame f = {};
        for (size_t i = 0; i < len; i++) {
            if (parser.feed(wire[i]) == PendantLink::FrameParser::Event::Frame) {
                memcpy(f.payload, parser.payload, parser.payloadLen);
                f.len = parser.payloadLen;
            }
        }
        return f;
    }

    Frame helloFrame(uint16_t z, uint8_t version = PendantLink::VERSION)
    {
        PendantLink::Hello h;
        h.version = version;
        h.typeId = 7;
        h.layout = LAYOUT;
        h.inputs.encoders[0] = z;
        uint8_t wire[PendantLink::MAX_WIRE];
        return parse(wire, PendantLink::encodeHello(h, wire, sizeof(wire)));
    }

    Frame inputsFrame(uint16_t z, uint16_t x, uint16_t step)
    {
        PendantLink::Inputs in;
        in.encoders[0] = z;
        in.encoders[1] = x;
        in.encoders[2] = step;
        uint8_t wire[PendantLink::MAX_WIRE];
        return parse(wire, PendantLink::encodeInputs(LAYOUT, in, wire, sizeof(wire)));
    }

    bool feedInputs(Session &s, uint16_t z, uint16_t x, uint16_t step, int64_t nowMs, Deltas &d)
    {
        Frame f = inputsFrame(z, x, step);
        return s.inputs(f.payload, f.len, nowMs, d);
    }

    void connect(Session &s, uint16_t z, int64_t nowMs)
    {
        Frame f = helloFrame(z);
        zassert_equal(s.hello(f.payload, f.len, nowMs), HelloResult::Accepted);
    }
}

ZTEST_SUITE(pendant_session, nullptr, nullptr, nullptr, nullptr, nullptr);

ZTEST(pendant_session, test_who_are_you_until_hello)
{
    Session s;
    zassert_true(s.whoAreYouDue(0));
    zassert_false(s.whoAreYouDue(WHO_ARE_YOU_PERIOD_MS - 1));
    zassert_true(s.whoAreYouDue(WHO_ARE_YOU_PERIOD_MS));
    connect(s, 0, WHO_ARE_YOU_PERIOD_MS + 1);
    zassert_true(s.known());
    zassert_equal(s.typeId(), 7);
    zassert_false(s.whoAreYouDue(10 * WHO_ARE_YOU_PERIOD_MS));
}

ZTEST(pendant_session, test_other_version_ignored)
{
    Session s;
    Frame f = helloFrame(0, PendantLink::VERSION + 1);
    zassert_equal(s.hello(f.payload, f.len, 0), HelloResult::OtherVersion);
    zassert_false(s.known());
    zassert_equal(s.hello(f.payload, 0, 0), HelloResult::Bad);
}

ZTEST(pendant_session, test_deltas_from_baseline)
{
    Session s;
    Deltas d;
    zassert_false(feedInputs(s, 5, 0, 0, 0, d));
    connect(s, 65530, 0);
    zassert_true(feedInputs(s, 4, 3, 65535, 10, d));
    zassert_equal(d.encoderCount, 3);
    zassert_equal(d.encoders[0], 10);
    zassert_equal(d.encoders[1], 3);
    zassert_equal(d.encoders[2], -1);
    zassert_true(feedInputs(s, 4, 3, 65535, 20, d));
    zassert_equal(d.encoders[0], 0);
    zassert_equal(d.encoders[2], 0);
}

ZTEST(pendant_session, test_bad_inputs_rejected)
{
    Session s;
    Deltas d;
    connect(s, 0, 0);
    Frame f = inputsFrame(1, 2, 3);
    zassert_false(s.inputs(f.payload, f.len - 1, 0, d));
}

ZTEST(pendant_session, test_heartbeat_loss_forgets_baseline)
{
    Session s;
    Deltas d;
    zassert_true(s.whoAreYouDue(0));
    connect(s, 100, 0);
    zassert_true(feedInputs(s, 110, 0, 0, 50, d));
    zassert_false(s.lost(50 + INPUTS_TIMEOUT_MS));
    zassert_true(s.lost(51 + INPUTS_TIMEOUT_MS));
    zassert_false(s.known());
    zassert_false(s.lost(1000));
    zassert_false(feedInputs(s, 200, 0, 0, 1000, d));
    zassert_true(s.whoAreYouDue(1000));
    connect(s, 200, 1010);
    zassert_true(feedInputs(s, 205, 0, 0, 1020, d));
    zassert_equal(d.encoders[0], 5);
}

ZTEST(pendant_session, test_outputs_on_change_and_heartbeat)
{
    Session s;
    PendantLink::Outputs out;
    zassert_false(s.outputsDue(out, 0));
    connect(s, 0, 0);
    zassert_true(s.outputsDue(out, 0));
    zassert_false(s.outputsDue(out, OUTPUTS_PERIOD_MS - 1));
    out.leds[1] = true;
    zassert_true(s.outputsDue(out, OUTPUTS_PERIOD_MS - 1));
    zassert_false(s.outputsDue(out, OUTPUTS_PERIOD_MS));
    zassert_true(s.outputsDue(out, 2 * OUTPUTS_PERIOD_MS - 1));
    connect(s, 0, 2 * OUTPUTS_PERIOD_MS);
    zassert_true(s.outputsDue(out, 2 * OUTPUTS_PERIOD_MS));
}

ZTEST(pendant_session, test_button_edges_and_held)
{
    Session s;
    Deltas d;
    PendantLink::Hello h;
    h.typeId = 7;
    h.layout = LAYOUT;
    h.inputs.buttons[0] = 1;
    h.inputs.buttons[2] = 15;
    uint8_t wire[PendantLink::MAX_WIRE];
    Frame f = parse(wire, PendantLink::encodeHello(h, wire, sizeof(wire)));
    zassert_equal(s.hello(f.payload, f.len, 0), HelloResult::Accepted);
    zassert_true(s.buttonHeld(0));
    zassert_false(s.buttonHeld(1));

    PendantLink::Inputs in;
    in.buttons[0] = 2;
    in.buttons[1] = 2;
    in.buttons[2] = 0;
    f = parse(wire, PendantLink::encodeInputs(LAYOUT, in, wire, sizeof(wire)));
    zassert_true(s.inputs(f.payload, f.len, 10, d));
    zassert_equal(d.buttonCount, 3);
    zassert_equal(d.buttonEdges[0], 1);
    zassert_equal(d.buttonEdges[1], 2);
    zassert_equal(d.buttonEdges[2], 1);
    zassert_false(s.buttonHeld(0));
    zassert_false(s.buttonHeld(1));
    zassert_false(s.buttonHeld(2));
}
