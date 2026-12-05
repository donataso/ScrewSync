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
#include "PendantLink.hpp"
#include <string.h>

namespace PendantLink
{
    namespace
    {
        constexpr uint16_t CRC_SEED = 0xFFFF;
        constexpr uint16_t CRC_POLY = 0x1021;
        constexpr size_t HELLO_HEADER = 5; // version, typeId, capabilities, groupCount

        // CRC-16/CCITT-FALSE, here so the link has no Kconfig needs.
        uint16_t crc(const uint8_t *data, size_t len)
        {
            uint16_t c = CRC_SEED;
            for (size_t i = 0; i < len; i++) {
                c ^= (uint16_t)(data[i] << 8);
                for (int bit = 0; bit < 8; bit++) {
                    c = (c & 0x8000) ? (uint16_t)((c << 1) ^ CRC_POLY) : (uint16_t)(c << 1);
                }
            }
            return c;
        }

        void putU16(uint8_t *p, uint16_t v)
        {
            p[0] = (uint8_t)v;
            p[1] = (uint8_t)(v >> 8);
        }

        uint16_t getU16(const uint8_t *p)
        {
            return (uint16_t)(p[0] | (p[1] << 8));
        }

        // Frames fit in one COBS block, so the encoding has one overhead byte.
        size_t cobsEncode(const uint8_t *in, size_t len, uint8_t *out)
        {
            size_t codeAt = 0;
            size_t o = 1;
            uint8_t code = 1;
            for (size_t i = 0; i < len; i++) {
                if (in[i] == 0) {
                    out[codeAt] = code;
                    codeAt = o++;
                    code = 1;
                } else {
                    out[o++] = in[i];
                    code++;
                }
            }
            out[codeAt] = code;
            return o;
        }

        size_t cobsDecode(const uint8_t *in, size_t len, uint8_t *out, size_t outMax)
        {
            size_t i = 0;
            size_t o = 0;
            while (i < len) {
                uint8_t code = in[i++];
                if (code == 0 || i + code - 1 > len) {
                    return 0;
                }
                for (uint8_t k = 1; k < code; k++) {
                    if (o >= outMax) {
                        return 0;
                    }
                    out[o++] = in[i++];
                }
                if (code < 0xFF && i < len) {
                    if (o >= outMax) {
                        return 0;
                    }
                    out[o++] = 0;
                }
            }
            return o;
        }

        size_t finish(Msg msg, const uint8_t *payload, size_t payloadLen, uint8_t *out, size_t outMax)
        {
            uint8_t frame[MAX_FRAME];
            if (payloadLen > MAX_PAYLOAD || outMax < payloadLen + 5) {
                return 0;
            }
            frame[0] = (uint8_t)msg;
            memcpy(frame + 1, payload, payloadLen);
            putU16(frame + 1 + payloadLen, crc(frame, 1 + payloadLen));
            size_t n = cobsEncode(frame, payloadLen + 3, out);
            out[n++] = 0;
            return n;
        }

        size_t putInputs(const Layout &layout, const Inputs &inputs, uint8_t *p)
        {
            size_t encoders = layout.total(Channel::Encoder);
            size_t buttons = layout.total(Channel::Button);
            for (size_t i = 0; i < encoders; i++) {
                putU16(p + 2 * i, inputs.encoders[i]);
            }
            uint8_t *b = p + 2 * encoders;
            memset(b, 0, (buttons + 1) / 2);
            for (size_t i = 0; i < buttons; i++) {
                b[i / 2] |= (uint8_t)((inputs.buttons[i] & 0x0F) << (4 * (i % 2)));
            }
            return layout.inputBytes();
        }

        void getInputs(const Layout &layout, const uint8_t *p, Inputs &inputs)
        {
            size_t encoders = layout.total(Channel::Encoder);
            size_t buttons = layout.total(Channel::Button);
            for (size_t i = 0; i < encoders; i++) {
                inputs.encoders[i] = getU16(p + 2 * i);
            }
            const uint8_t *b = p + 2 * encoders;
            for (size_t i = 0; i < buttons; i++) {
                inputs.buttons[i] = (uint8_t)((b[i / 2] >> (4 * (i % 2))) & 0x0F);
            }
        }
    }

    size_t Layout::total(Channel type) const
    {
        size_t n = 0;
        for (size_t i = 0; i < groupCount && i < MAX_GROUPS; i++) {
            if (groups[i].type == type) {
                n += groups[i].count;
            }
        }
        return n;
    }

    size_t Layout::inputBytes() const
    {
        return 2 * total(Channel::Encoder) + (total(Channel::Button) + 1) / 2;
    }

    size_t Layout::outputBytes() const
    {
        return (total(Channel::Led) + 7) / 8 + 3 * total(Channel::RgbChain);
    }

    bool Layout::valid() const
    {
        if (groupCount > MAX_GROUPS) {
            return false;
        }
        for (size_t i = 0; i < groupCount; i++) {
            switch (groups[i].type) {
            case Channel::Encoder:
            case Channel::Button:
            case Channel::Led:
            case Channel::RgbChain:
                break;
            default:
                return false;
            }
            if (groups[i].count == 0) {
                return false;
            }
        }
        return total(Channel::Encoder) <= MAX_ENCODERS && total(Channel::Button) <= MAX_BUTTONS &&
               total(Channel::Led) <= MAX_LEDS && total(Channel::RgbChain) <= MAX_RGB &&
               HELLO_HEADER + 2 * (size_t)groupCount + inputBytes() <= MAX_PAYLOAD && outputBytes() <= MAX_PAYLOAD;
    }

    size_t encodeWhoAreYou(uint8_t *out, size_t outMax)
    {
        return finish(Msg::WhoAreYou, nullptr, 0, out, outMax);
    }

    size_t encodeHello(const Hello &hello, uint8_t *out, size_t outMax)
    {
        if (!hello.layout.valid()) {
            return 0;
        }
        uint8_t payload[MAX_PAYLOAD];
        payload[0] = hello.version;
        putU16(payload + 1, hello.typeId);
        payload[3] = hello.capabilities;
        payload[4] = hello.layout.groupCount;
        size_t n = HELLO_HEADER;
        for (size_t i = 0; i < hello.layout.groupCount; i++) {
            payload[n++] = (uint8_t)hello.layout.groups[i].type;
            payload[n++] = hello.layout.groups[i].count;
        }
        n += putInputs(hello.layout, hello.inputs, payload + n);
        return finish(Msg::Hello, payload, n, out, outMax);
    }

    size_t encodeInputs(const Layout &layout, const Inputs &inputs, uint8_t *out, size_t outMax)
    {
        if (!layout.valid()) {
            return 0;
        }
        uint8_t payload[MAX_PAYLOAD];
        size_t n = putInputs(layout, inputs, payload);
        return finish(Msg::Inputs, payload, n, out, outMax);
    }

    size_t encodeOutputs(const Layout &layout, const Outputs &outputs, uint8_t *out, size_t outMax)
    {
        if (!layout.valid()) {
            return 0;
        }
        uint8_t payload[MAX_PAYLOAD];
        size_t leds = layout.total(Channel::Led);
        size_t ledBytes = (leds + 7) / 8;
        memset(payload, 0, ledBytes);
        for (size_t i = 0; i < leds; i++) {
            if (outputs.leds[i]) {
                payload[i / 8] |= (uint8_t)(1 << (i % 8));
            }
        }
        size_t rgb = layout.total(Channel::RgbChain);
        for (size_t i = 0; i < rgb; i++) {
            memcpy(payload + ledBytes + 3 * i, outputs.rgb[i], 3);
        }
        return finish(Msg::Outputs, payload, layout.outputBytes(), out, outMax);
    }

    size_t encodeEnterOta(uint8_t *out, size_t outMax)
    {
        return finish(Msg::EnterOta, nullptr, 0, out, outMax);
    }

    bool decodeHello(const uint8_t *payload, size_t len, Hello &hello)
    {
        if (len < HELLO_HEADER) {
            return false;
        }
        hello.version = payload[0];
        hello.typeId = getU16(payload + 1);
        hello.capabilities = payload[3];
        hello.layout.groupCount = payload[4];
        if (hello.layout.groupCount > MAX_GROUPS || len < HELLO_HEADER + 2 * (size_t)hello.layout.groupCount) {
            return false;
        }
        size_t n = HELLO_HEADER;
        for (size_t i = 0; i < hello.layout.groupCount; i++) {
            hello.layout.groups[i].type = (Channel)payload[n++];
            hello.layout.groups[i].count = payload[n++];
        }
        if (!hello.layout.valid() || len != n + hello.layout.inputBytes()) {
            return false;
        }
        getInputs(hello.layout, payload + n, hello.inputs);
        return true;
    }

    bool decodeInputs(const Layout &layout, const uint8_t *payload, size_t len, Inputs &inputs)
    {
        if (len != layout.inputBytes()) {
            return false;
        }
        getInputs(layout, payload, inputs);
        return true;
    }

    bool decodeOutputs(const Layout &layout, const uint8_t *payload, size_t len, Outputs &outputs)
    {
        if (len != layout.outputBytes()) {
            return false;
        }
        size_t leds = layout.total(Channel::Led);
        size_t ledBytes = (leds + 7) / 8;
        for (size_t i = 0; i < leds; i++) {
            outputs.leds[i] = (payload[i / 8] >> (i % 8)) & 1;
        }
        size_t rgb = layout.total(Channel::RgbChain);
        for (size_t i = 0; i < rgb; i++) {
            memcpy(outputs.rgb[i], payload + ledBytes + 3 * i, 3);
        }
        return true;
    }

    bool decodeEnterOta(const uint8_t *, size_t len)
    {
        return len == 0;
    }

    int16_t encoderDelta(uint16_t now, uint16_t last)
    {
        return (int16_t)(uint16_t)(now - last);
    }

    uint8_t buttonEdges(uint8_t now, uint8_t last)
    {
        return (uint8_t)((now - last) & 0x0F);
    }

    void FrameParser::reset()
    {
        len = 0;
        overflow = false;
        payload = nullptr;
        payloadLen = 0;
    }

    FrameParser::Event FrameParser::feed(uint8_t b)
    {
        if (b != 0) {
            if (len < sizeof(wire)) {
                wire[len++] = b;
            } else {
                overflow = true;
            }
            return Event::None;
        }
        if (len == 0 && !overflow) {
            return Event::None;
        }
        bool bad = overflow;
        size_t wireLen = len;
        reset();
        if (bad) {
            return Event::Bad;
        }
        size_t n = cobsDecode(wire, wireLen, frame, sizeof(frame));
        if (n < 3 || getU16(frame + n - 2) != crc(frame, n - 2)) {
            return Event::Bad;
        }
        msg = (Msg)frame[0];
        payload = frame + 1;
        payloadLen = n - 3;
        return Event::Frame;
    }
}
