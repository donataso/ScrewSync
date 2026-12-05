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
#include "QuadDecoder.hpp"

namespace QuadDecoder
{
    namespace
    {
        uint8_t pinState(const Decoder &d)
        {
            return (uint8_t)((gpio_pin_get_dt(&d.pinA) << 1) | gpio_pin_get_dt(&d.pinB));
        }

        void onSettled(struct k_timer *timer)
        {
            CONTAINER_OF(timer, Decoder, settleTimer)->decode();
        }

        void onEdgeA(const struct device *, struct gpio_callback *cb, uint32_t)
        {
            CONTAINER_OF(cb, Decoder, cbA)->onEdge();
        }

        void onEdgeB(const struct device *, struct gpio_callback *cb, uint32_t)
        {
            CONTAINER_OF(cb, Decoder, cbB)->onEdge();
        }
    }

    bool Decoder::begin(const gpio_dt_spec &a, const gpio_dt_spec &b, k_timeout_t settle)
    {
        pinA = a;
        pinB = b;
        if (!gpio_is_ready_dt(&pinA) || !gpio_is_ready_dt(&pinB)) {
            return false;
        }
        gpio_pin_configure_dt(&pinA, GPIO_INPUT);
        gpio_pin_configure_dt(&pinB, GPIO_INPUT);
        state = pinState(*this);
        k_timer_init(&settleTimer, onSettled, nullptr);
        settleTime = settle;
        gpio_init_callback(&cbA, onEdgeA, BIT(pinA.pin));
        gpio_init_callback(&cbB, onEdgeB, BIT(pinB.pin));
        gpio_add_callback(pinA.port, &cbA);
        gpio_add_callback(pinB.port, &cbB);
        gpio_pin_interrupt_configure_dt(&pinA, GPIO_INT_EDGE_BOTH);
        gpio_pin_interrupt_configure_dt(&pinB, GPIO_INT_EDGE_BOTH);
        return true;
    }

    atomic_val_t Decoder::count() const
    {
        return atomic_get(&counted);
    }

    void Decoder::decode()
    {
        k_spinlock_key_t key = k_spin_lock(&lock);
        uint8_t now = pinState(*this);
        atomic_add(&counted, step(state, now));
        state = now;
        k_spin_unlock(&lock, key);
    }

    void Decoder::onEdge()
    {
        if (K_TIMEOUT_EQ(settleTime, K_NO_WAIT)) {
            decode();
        } else {
            k_timer_start(&settleTimer, settleTime, K_NO_WAIT);
        }
    }
}
