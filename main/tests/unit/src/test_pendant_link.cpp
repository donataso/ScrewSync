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

using namespace PendantLink;
using Event = FrameParser::Event;

namespace
{
    Layout pocLayout()
    {
        Layout layout;
        layout.groups[0] = {Channel::Encoder, 3};
        layout.groups[1] = {Channel::Button, 3};
        layout.groups[2] = {Channel::Led, 2};
        layout.groupCount = 3;
        return layout;
    }

    Event feedAll(FrameParser &parser, const uint8_t *bytes, size_t len)
    {
        Event last = Event::None;
        for (size_t i = 0; i < len; i++) {
            last = parser.feed(bytes[i]);
            if (i + 1 < len) {
                zassert_equal(last, Event::None, "event at byte %zu", i);
            }
        }
        return last;
    }
}

ZTEST(pendant_link, test_who_are_you_round_trip)
{
    uint8_t wire[MAX_WIRE];
    size_t n = encodeWhoAreYou(wire, sizeof(wire));
    zassert_true(n > 0);
    zassert_equal(wire[n - 1], 0);
    for (size_t i = 0; i + 1 < n; i++) {
        zassert_not_equal(wire[i], 0, "zero inside frame at %zu", i);
    }
    FrameParser parser;
    zassert_equal(feedAll(parser, wire, n), Event::Frame);
    zassert_equal(parser.msg, Msg::WhoAreYou);
    zassert_equal(parser.payloadLen, 0);
}

ZTEST(pendant_link, test_hello_round_trip)
{
    Hello hello;
    hello.typeId = 0x1234;
    hello.capabilities = CAP_OTA;
    hello.layout = pocLayout();
    hello.inputs.encoders[0] = 0;
    hello.inputs.encoders[1] = 0xFF00;
    hello.inputs.encoders[2] = 0x00FF;
    hello.inputs.buttons[0] = 0;
    hello.inputs.buttons[1] = 15;
    hello.inputs.buttons[2] = 7;

    uint8_t wire[MAX_WIRE];
    size_t n = encodeHello(hello, wire, sizeof(wire));
    FrameParser parser;
    zassert_equal(feedAll(parser, wire, n), Event::Frame);
    zassert_equal(parser.msg, Msg::Hello);

    Hello got;
    zassert_true(decodeHello(parser.payload, parser.payloadLen, got));
    zassert_equal(got.version, VERSION);
    zassert_equal(got.typeId, 0x1234);
    zassert_equal(got.capabilities, CAP_OTA);
    zassert_equal(got.layout.groupCount, 3);
    zassert_equal(got.layout.total(Channel::Encoder), 3);
    zassert_equal(got.layout.total(Channel::Button), 3);
    zassert_equal(got.layout.total(Channel::Led), 2);
    zassert_equal(got.inputs.encoders[1], 0xFF00);
    zassert_equal(got.inputs.encoders[2], 0x00FF);
    zassert_equal(got.inputs.buttons[1], 15);
    zassert_equal(got.inputs.buttons[2], 7);
}

ZTEST(pendant_link, test_inputs_round_trip)
{
    Layout layout = pocLayout();
    Inputs inputs;
    inputs.encoders[0] = 0x0000;
    inputs.encoders[1] = 0x8001;
    inputs.encoders[2] = 0xFFFF;
    inputs.buttons[0] = 1;
    inputs.buttons[1] = 2;
    inputs.buttons[2] = 14;

    uint8_t wire[MAX_WIRE];
    size_t n = encodeInputs(layout, inputs, wire, sizeof(wire));
    FrameParser parser;
    zassert_equal(feedAll(parser, wire, n), Event::Frame);
    zassert_equal(parser.msg, Msg::Inputs);
    zassert_equal(parser.payloadLen, layout.inputBytes());

    Inputs got;
    zassert_true(decodeInputs(layout, parser.payload, parser.payloadLen, got));
    zassert_mem_equal(got.encoders, inputs.encoders, sizeof(uint16_t) * 3);
    zassert_mem_equal(got.buttons, inputs.buttons, 3);
}

ZTEST(pendant_link, test_outputs_round_trip)
{
    Layout layout = pocLayout();
    layout.groups[3] = {Channel::RgbChain, 2};
    layout.groupCount = 4;
    Outputs outputs;
    outputs.leds[1] = true;
    outputs.rgb[0][0] = 0x00;
    outputs.rgb[0][1] = 0x80;
    outputs.rgb[0][2] = 0xFF;
    outputs.rgb[1][2] = 0x01;

    uint8_t wire[MAX_WIRE];
    size_t n = encodeOutputs(layout, outputs, wire, sizeof(wire));
    FrameParser parser;
    zassert_equal(feedAll(parser, wire, n), Event::Frame);
    zassert_equal(parser.msg, Msg::Outputs);

    Outputs got;
    zassert_true(decodeOutputs(layout, parser.payload, parser.payloadLen, got));
    zassert_false(got.leds[0]);
    zassert_true(got.leds[1]);
    zassert_mem_equal(got.rgb, outputs.rgb, 6);
}

ZTEST(pendant_link, test_enter_ota_round_trip)
{
    uint8_t wire[MAX_WIRE];
    size_t n = encodeEnterOta(wire, sizeof(wire));
    zassert_true(n > 0);
    FrameParser parser;
    zassert_equal(feedAll(parser, wire, n), Event::Frame);
    zassert_equal(parser.msg, Msg::EnterOta);
    zassert_true(decodeEnterOta(parser.payload, parser.payloadLen));
}

ZTEST(pendant_link, test_enter_ota_rejects_payload)
{
    const uint8_t payload[] = {1};
    zassert_false(decodeEnterOta(payload, sizeof(payload)));
}

ZTEST(pendant_link, test_garbage_before_frame)
{
    uint8_t wire[MAX_WIRE];
    size_t n = encodeWhoAreYou(wire, sizeof(wire));
    FrameParser parser;
    const uint8_t garbage[] = {'b', 'o', 'o', 't', 0};
    zassert_equal(feedAll(parser, garbage, sizeof(garbage)), Event::Bad);
    zassert_equal(feedAll(parser, wire, n), Event::Frame);
}

ZTEST(pendant_link, test_empty_frames_ignored)
{
    FrameParser parser;
    zassert_equal(parser.feed(0), Event::None);
    zassert_equal(parser.feed(0), Event::None);
}

ZTEST(pendant_link, test_corrupt_crc)
{
    Inputs inputs;
    inputs.encoders[0] = 42;
    uint8_t wire[MAX_WIRE];
    size_t n = encodeInputs(pocLayout(), inputs, wire, sizeof(wire));
    wire[2] ^= 0x01;
    if (wire[2] == 0) {
        wire[2] = 0x02;
    }
    FrameParser parser;
    zassert_equal(feedAll(parser, wire, n), Event::Bad);
}

ZTEST(pendant_link, test_oversized_frame)
{
    FrameParser parser;
    for (size_t i = 0; i < MAX_WIRE + 10; i++) {
        zassert_equal(parser.feed(0x55), Event::None);
    }
    zassert_equal(parser.feed(0), Event::Bad);

    uint8_t wire[MAX_WIRE];
    size_t n = encodeWhoAreYou(wire, sizeof(wire));
    zassert_equal(feedAll(parser, wire, n), Event::Frame);
}

ZTEST(pendant_link, test_out_too_small)
{
    uint8_t wire[4];
    zassert_equal(encodeWhoAreYou(wire, sizeof(wire)), 0);
}

ZTEST(pendant_link, test_invalid_layout)
{
    Layout layout;
    layout.groups[0] = {Channel::Encoder, (uint8_t)(MAX_ENCODERS + 1)};
    layout.groupCount = 1;
    zassert_false(layout.valid());

    layout.groups[0] = {(Channel)99, 1};
    zassert_false(layout.valid());

    layout.groups[0] = {Channel::Button, 0};
    zassert_false(layout.valid());

    uint8_t wire[MAX_WIRE];
    zassert_equal(encodeInputs(layout, Inputs{}, wire, sizeof(wire)), 0);
}

ZTEST(pendant_link, test_wrong_payload_length)
{
    Layout layout = pocLayout();
    uint8_t payload[MAX_PAYLOAD] = {};
    Inputs inputs;
    zassert_false(decodeInputs(layout, payload, layout.inputBytes() - 1, inputs));
    Outputs outputs;
    zassert_false(decodeOutputs(layout, payload, layout.outputBytes() + 1, outputs));
    Hello hello;
    zassert_false(decodeHello(payload, 3, hello));
}

ZTEST(pendant_link, test_encoder_delta_wraps)
{
    zassert_equal(encoderDelta(5, 3), 2);
    zassert_equal(encoderDelta(3, 5), -2);
    zassert_equal(encoderDelta(1, 0xFFFF), 2);
    zassert_equal(encoderDelta(0xFFFF, 1), -2);
}

ZTEST(pendant_link, test_button_edges_wrap)
{
    zassert_equal(buttonEdges(3, 1), 2);
    zassert_equal(buttonEdges(1, 15), 2);
    zassert_true(buttonHeld(1));
    zassert_false(buttonHeld(2));
}

ZTEST_SUITE(pendant_link, nullptr, nullptr, nullptr, nullptr, nullptr);
