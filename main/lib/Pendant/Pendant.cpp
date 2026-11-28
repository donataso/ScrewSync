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
#include "Pendant.hpp"
#include "Handwheel.hpp"
#include "PendantLink.hpp"
#include "PendantSession.hpp"
#include "Pins.hpp"
#include "Watchdog.hpp"
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

LOG_MODULE_REGISTER(pendant, LOG_LEVEL_INF);

#if !DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(uart2))
#error "The pendant link needs uart2 enabled in the board overlay"
#endif

using PinMap::Fn;

namespace
{
    constexpr int32_t TICK_MS = 5;
    constexpr int THREAD_PRIORITY = 6;
    // Until the mapping is configurable.
    constexpr Fn ENCODER_FNS[] = {Fn::ZHandwheel, Fn::XHandwheel, Fn::JogStepEncoder};

    const struct device *const UART = DEVICE_DT_GET(DT_NODELABEL(uart2));

    // Bytes are dropped when full; the frame CRC catches the gap.
    K_MSGQ_DEFINE(g_rx, sizeof(uint8_t), 256, 1);

    K_THREAD_STACK_DEFINE(g_stack, 2048);
    struct k_thread g_threadData;

    PendantLink::FrameParser g_parser;
    PendantSession::Session g_session;
    PendantLink::Outputs g_outputs;
    uint8_t g_warnedVersion = PendantLink::VERSION;

    void onIrq(const struct device *dev, void *)
    {
        uint8_t buf[32];
        uart_irq_update(dev);
        while (uart_irq_rx_ready(dev) > 0) {
            int n = uart_fifo_read(dev, buf, sizeof(buf));
            for (int i = 0; i < n; i++) {
                k_msgq_put(&g_rx, &buf[i], K_NO_WAIT);
            }
        }
    }

    void write(const uint8_t *wire, size_t len)
    {
        for (size_t i = 0; i < len; i++) {
            uart_poll_out(UART, wire[i]);
        }
    }

    void onHello(int64_t nowMs)
    {
        switch (g_session.hello(g_parser.payload, g_parser.payloadLen, nowMs)) {
        case PendantSession::HelloResult::Accepted:
            LOG_INF("pendant type %u connected", g_session.typeId());
            break;
        case PendantSession::HelloResult::OtherVersion:
            if (g_parser.payload[0] != g_warnedVersion) {
                g_warnedVersion = g_parser.payload[0];
                LOG_WRN("pendant protocol version %u, this firmware has %u, ignored", g_warnedVersion,
                        PendantLink::VERSION);
            }
            break;
        case PendantSession::HelloResult::Bad:
            break;
        }
    }

    void onInputs(int64_t nowMs)
    {
        PendantSession::Deltas deltas;
        if (!g_session.inputs(g_parser.payload, g_parser.payloadLen, nowMs, deltas)) {
            return;
        }
        for (size_t i = 0; i < deltas.encoderCount && i < ARRAY_SIZE(ENCODER_FNS); i++) {
            if (deltas.encoders[i] != 0) {
                Handwheel::addEdges(ENCODER_FNS[i], deltas.encoders[i]);
            }
        }
    }

    void receive(int64_t nowMs)
    {
        uint8_t b;
        while (k_msgq_get(&g_rx, &b, K_NO_WAIT) == 0) {
            if (g_parser.feed(b) != PendantLink::FrameParser::Event::Frame) {
                continue;
            }
            if (g_parser.msg == PendantLink::Msg::Hello) {
                onHello(nowMs);
            } else if (g_parser.msg == PendantLink::Msg::Inputs) {
                onInputs(nowMs);
            }
        }
    }

    void loop(void *, void *, void *)
    {
        uint8_t wire[PendantLink::MAX_WIRE];
        int wdt = Watchdog::add("pendant");
        while (true) {
            Watchdog::feed(wdt);
            int64_t nowMs = k_uptime_get();
            receive(nowMs);
            if (g_session.lost(nowMs)) {
                LOG_WRN("pendant lost");
            }
            if (g_session.whoAreYouDue(nowMs)) {
                write(wire, PendantLink::encodeWhoAreYou(wire, sizeof(wire)));
            }
            if (g_session.outputsDue(g_outputs, nowMs)) {
                write(wire, PendantLink::encodeOutputs(g_session.layout(), g_outputs, wire, sizeof(wire)));
            }
            k_sleep(K_MSEC(TICK_MS));
        }
    }
}

namespace Pendant
{
    bool wired()
    {
        return Pins::count(Fn::PendantTx) > 0 && Pins::count(Fn::PendantRx) > 0;
    }

    void begin()
    {
        if (!wired()) {
            return;
        }
        if (!device_is_ready(UART)) {
            LOG_ERR("pendant UART not ready");
            return;
        }
        uart_irq_callback_user_data_set(UART, onIrq, nullptr);
        uart_irq_rx_enable(UART);
        k_thread_create(&g_threadData, g_stack, K_THREAD_STACK_SIZEOF(g_stack), loop, nullptr, nullptr, nullptr,
                        K_PRIO_PREEMPT(THREAD_PRIORITY), 0, K_NO_WAIT);
    }
}
