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
#include "Handwheel.hpp"
#include "Pins.hpp"
#include "QuadDecoder.hpp"
#include "Settings.hpp"
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <hal/pcnt_ll.h>

LOG_MODULE_REGISTER(handwheel, LOG_LEVEL_INF);

// A handwheel is a PCNT unit (read on demand, plus a poll so the 16-bit
// counter cannot wrap unseen; this keeps the PCNT interrupt to the
// spindle), or a QuadDecoder on GPIO interrupts.
// Both count the edges of A and B and are halved to two counts per pulse
// (the jog step and feed override encoders to one).

namespace
{
    constexpr int32_t POLL_PERIOD_MS = 10;

    pcnt_dev_t *g_hw = PCNT_LL_GET_HW(0);

    struct Wheel
    {
        PinMap::Fn fn;
        int unit = -1;
        struct k_spinlock lock = {};
        int16_t last = 0;
        atomic_t count = ATOMIC_INIT(0);
        atomic_t added = ATOMIC_INIT(0);
        int shift = 1;
        bool soft = false;
        QuadDecoder::Decoder decoder;
    };

    Wheel g_z = {PinMap::Fn::ZHandwheel};
    Wheel g_x = {PinMap::Fn::XHandwheel};
    Wheel g_step = {PinMap::Fn::JogStepEncoder};
    Wheel g_feed = {PinMap::Fn::FeedEncoder};

    K_THREAD_STACK_DEFINE(g_pollStack, 1024);
    struct k_thread g_pollThreadData;

    void poll(Wheel &w)
    {
        if (w.unit < 0) {
            return;
        }
        k_spinlock_key_t key = k_spin_lock(&w.lock);
        int16_t cur = (int16_t)pcnt_ll_get_count(g_hw, w.unit);
        atomic_add(&w.count, (int16_t)(cur - w.last));
        w.last = cur;
        k_spin_unlock(&w.lock, key);
    }

    int64_t read(Wheel &w, bool invert)
    {
        poll(w);
        int64_t local = w.soft ? (int64_t)w.decoder.count() : (int64_t)atomic_get(&w.count);
        int64_t raw = local + (int64_t)atomic_get(&w.added);
        int64_t pos = raw >> w.shift;
        return invert ? -pos : pos;
    }

    Wheel *wheelOf(PinMap::Fn fn)
    {
        switch (fn) {
        case PinMap::Fn::ZHandwheel:
            return &g_z;
        case PinMap::Fn::XHandwheel:
            return &g_x;
        case PinMap::Fn::JogStepEncoder:
            return &g_step;
        case PinMap::Fn::FeedEncoder:
            return &g_feed;
        default:
            return nullptr;
        }
    }

    void pollLoop(void *, void *, void *)
    {
        while (true) {
            poll(g_z);
            poll(g_x);
            poll(g_step);
            poll(g_feed);
            k_sleep(K_MSEC(POLL_PERIOD_MS));
        }
    }

    void setUp(Wheel &w)
    {
        switch (Pins::encoder(w.fn)) {
        case PinMap::Encoder::Hw:
            w.unit = Pins::pcntUnit(w.fn);
            if (w.unit >= 0) {
                w.last = (int16_t)pcnt_ll_get_count(g_hw, w.unit);
            }
            break;
        case PinMap::Encoder::Sw:
        {
            gpio_dt_spec a = {};
            gpio_dt_spec b = {};
            if (!Pins::spec(w.fn, 0, a) || !Pins::spec(w.fn, 1, b) ||
                !w.decoder.begin(a, b, K_NSEC(Pins::filterNs(w.fn)))) {
                LOG_ERR("%s: pins not ready", PinMap::def(w.fn).id);
                return;
            }
            w.soft = true;
            break;
        }
        default:
            break;
        }
    }
}

namespace Handwheel
{
    void begin()
    {
        setUp(g_z);
        setUp(g_x);
        g_step.shift = 2;
        setUp(g_step);
        g_feed.shift = 2;
        setUp(g_feed);
        if (g_z.unit >= 0 || g_x.unit >= 0 || g_step.unit >= 0 || g_feed.unit >= 0) {
            k_thread_create(&g_pollThreadData, g_pollStack, K_THREAD_STACK_SIZEOF(g_pollStack), pollLoop, nullptr,
                            nullptr, nullptr, K_PRIO_PREEMPT(5), 0, K_NO_WAIT);
        }
    }

    int64_t z()
    {
        return read(g_z, Settings::g_active.z.invertHandwheel);
    }

    int64_t x()
    {
        return read(g_x, Settings::g_active.x.invertHandwheel);
    }

    int64_t jogStep()
    {
        return read(g_step, false);
    }

    int64_t feedOverride()
    {
        return read(g_feed, false);
    }

    void addEdges(PinMap::Fn fn, int32_t edges)
    {
        Wheel *w = wheelOf(fn);
        if (w) {
            atomic_add(&w->added, edges);
        }
    }
}
