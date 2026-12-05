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
#ifndef PendantLink_h
#define PendantLink_h

#include <stddef.h>
#include <stdint.h>

// Wire: COBS([msg][payload][crc16 LE]) 0x00. Multi-byte values are little endian.
namespace PendantLink
{
    // Bump on any wire change.
    constexpr uint8_t VERSION = 1;

    constexpr size_t MAX_GROUPS = 8;
    constexpr size_t MAX_ENCODERS = 8;
    constexpr size_t MAX_BUTTONS = 32;
    constexpr size_t MAX_LEDS = 32;
    constexpr size_t MAX_RGB = 32;
    constexpr size_t MAX_PAYLOAD = 120;
    constexpr size_t MAX_FRAME = 1 + MAX_PAYLOAD + 2;
    constexpr size_t MAX_WIRE = MAX_FRAME + 2;

    // Hello capability bits.
    constexpr uint8_t CAP_OTA = 0x01;

    enum class Msg : uint8_t
    {
        WhoAreYou = 1, // machine -> pendant
        Hello = 2,     // pendant -> machine
        Inputs = 3,    // pendant -> machine, also the heartbeat
        Outputs = 4,   // machine -> pendant
        EnterOta = 5,  // machine -> pendant
    };

    enum class Channel : uint8_t
    {
        Encoder = 1,  // 16-bit wrapping count
        Button = 2,   // 4-bit wrapping edge count, odd = held
        Led = 3,      // on/off
        RgbChain = 4, // count = chain length
    };

    struct Group
    {
        Channel type;
        uint8_t count;
    };

    struct Layout
    {
        Group groups[MAX_GROUPS];
        uint8_t groupCount = 0;

        size_t total(Channel type) const;
        size_t inputBytes() const;
        size_t outputBytes() const;
        bool valid() const;
    };

    struct Inputs
    {
        uint16_t encoders[MAX_ENCODERS] = {};
        uint8_t buttons[MAX_BUTTONS] = {};
    };

    struct Hello
    {
        uint8_t version = VERSION;
        uint16_t typeId = 0;
        uint8_t capabilities = 0;
        Layout layout;
        Inputs inputs; // baseline
    };

    struct Outputs
    {
        bool leds[MAX_LEDS] = {};
        uint8_t rgb[MAX_RGB][3] = {};
    };

    // Each returns the wire length, 0 if out is too small.
    size_t encodeWhoAreYou(uint8_t *out, size_t outMax);
    size_t encodeHello(const Hello &hello, uint8_t *out, size_t outMax);
    size_t encodeInputs(const Layout &layout, const Inputs &inputs, uint8_t *out, size_t outMax);
    size_t encodeOutputs(const Layout &layout, const Outputs &outputs, uint8_t *out, size_t outMax);
    size_t encodeEnterOta(uint8_t *out, size_t outMax);

    bool decodeHello(const uint8_t *payload, size_t len, Hello &hello);
    bool decodeInputs(const Layout &layout, const uint8_t *payload, size_t len, Inputs &inputs);
    bool decodeOutputs(const Layout &layout, const uint8_t *payload, size_t len, Outputs &outputs);
    bool decodeEnterOta(const uint8_t *payload, size_t len);

    int16_t encoderDelta(uint16_t now, uint16_t last);
    uint8_t buttonEdges(uint8_t now, uint8_t last);

    inline bool buttonHeld(uint8_t edges)
    {
        return (edges & 1) != 0;
    }

    // Garbage between delimiters ends as Bad, then the next frame parses.
    struct FrameParser
    {
        enum class Event : uint8_t
        {
            None,
            Frame, // msg, payload and payloadLen are valid
            Bad,
        };

        Msg msg = Msg::WhoAreYou;
        const uint8_t *payload = nullptr;
        size_t payloadLen = 0;

        Event feed(uint8_t b);
        void reset();

    private:
        uint8_t wire[MAX_WIRE];
        uint8_t frame[MAX_FRAME];
        size_t len = 0;
        bool overflow = false;
    };
}

#endif
