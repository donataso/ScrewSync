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
#include "Io.hpp"
#include "LinkUart.hpp"
#include "Ota.hpp"
#include "OtaMode.hpp"
#include "PendantLink.hpp"
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(main, LOG_LEVEL_INF);

namespace
{
    constexpr uint16_t TYPE_ID = 1;
    constexpr int32_t TICK_MS = 5;
    constexpr int64_t SELF_TEST_PERIOD_MS = 100;
    // The same tag and value as --custom-tlv in prj.conf.
    constexpr uint16_t PRODUCT_TLV_TYPE = 0xa0;
    constexpr const char *PRODUCT = "screwsync-pendant";
    constexpr int64_t HEARTBEAT_MS = 50;
    // Longer than the machine's output heartbeat.
    constexpr int64_t MACHINE_TIMEOUT_MS = 1000;

    PendantLink::FrameParser g_parser;
    PendantLink::Inputs g_inputs;
    PendantLink::Inputs g_sent;
    bool g_connected = false;
    bool g_enterOta = false;
    int64_t g_lastMachineMs = 0;
    int64_t g_lastSentMs = 0;

    void send(const uint8_t *wire, size_t len, int64_t nowMs)
    {
        if (len > 0) {
            LinkUart::write(wire, len);
            g_lastSentMs = nowMs;
        }
    }

    void sendHello(int64_t nowMs)
    {
        PendantLink::Hello hello;
        hello.typeId = TYPE_ID;
        hello.capabilities = PendantLink::CAP_OTA;
        hello.layout = Io::layout();
        hello.inputs = g_inputs;
        uint8_t wire[PendantLink::MAX_WIRE];
        send(wire, PendantLink::encodeHello(hello, wire, sizeof(wire)), nowMs);
        g_sent = g_inputs;
    }

    void sendInputs(int64_t nowMs)
    {
        uint8_t wire[PendantLink::MAX_WIRE];
        send(wire, PendantLink::encodeInputs(Io::layout(), g_inputs, wire, sizeof(wire)), nowMs);
        g_sent = g_inputs;
    }

    void onFrame(int64_t nowMs)
    {
        switch (g_parser.msg) {
        case PendantLink::Msg::WhoAreYou:
            if (!g_connected) {
                LOG_INF("connected");
            }
            g_connected = true;
            g_lastMachineMs = nowMs;
            sendHello(nowMs);
            break;
        case PendantLink::Msg::Outputs:
        {
            PendantLink::Outputs outputs;
            if (g_connected && PendantLink::decodeOutputs(Io::layout(), g_parser.payload, g_parser.payloadLen, outputs)) {
                g_lastMachineMs = nowMs;
                Io::setOutputs(outputs);
            }
            break;
        }
        case PendantLink::Msg::EnterOta:
            if (g_connected && PendantLink::decodeEnterOta(g_parser.payload, g_parser.payloadLen)) {
                g_enterOta = true;
            }
            break;
        default:
            break;
        }
    }

    void receive(int64_t nowMs)
    {
        uint8_t b;
        while (LinkUart::read(b)) {
            if (g_parser.feed(b) == PendantLink::FrameParser::Event::Frame) {
                onFrame(nowMs);
            }
        }
    }

    bool changed()
    {
        return memcmp(&g_inputs, &g_sent, sizeof(g_inputs)) != 0;
    }
}

int main(void)
{
    if (!Io::begin() || !LinkUart::begin()) {
        return 0;
    }
    Ota::requireTlv(PRODUCT_TLV_TYPE, PRODUCT);
    Ota::begin();
    LOG_INF("pendant started");
    int64_t lastSelfTestMs = 0;
    while (true) {
        int64_t nowMs = k_uptime_get();
        Io::sample(g_inputs);
        receive(nowMs);
        if (g_enterOta) {
            Io::ledsOff();
            OtaMode::run();
        }
        if (nowMs - lastSelfTestMs >= SELF_TEST_PERIOD_MS) {
            lastSelfTestMs = nowMs;
            Ota::selfTestTick((uint32_t)nowMs);
        }
        if (g_connected) {
            if (nowMs - g_lastMachineMs > MACHINE_TIMEOUT_MS) {
                LOG_INF("machine lost");
                g_connected = false;
                Io::ledsOff();
            } else if (changed() || nowMs - g_lastSentMs >= HEARTBEAT_MS) {
                sendInputs(nowMs);
            }
        }
        k_sleep(K_MSEC(TICK_MS));
    }
}
