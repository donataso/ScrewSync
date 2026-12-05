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
#ifndef QuadDecoder_h
#define QuadDecoder_h

#include <stdint.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

// Quadrature decoding on GPIO interrupts. Counts every edge of A and B,
// so bounce on one line cancels; read A and B once both have been quiet
// for the settle time.
namespace QuadDecoder
{
    // State = A << 1 | B. Both lines changing at once is a missed edge and counts nothing.
    inline int8_t step(uint8_t prev, uint8_t now)
    {
        constexpr int8_t STEPS[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
        return STEPS[((prev & 3) << 2) | (now & 3)];
    }

    struct Decoder
    {
        // False if a pin is not ready. K_NO_WAIT decodes in the interrupt.
        bool begin(const gpio_dt_spec &a, const gpio_dt_spec &b, k_timeout_t settle);
        atomic_val_t count() const;

        void onEdge();
        void decode();

        // Plain members: the callbacks find the decoder with CONTAINER_OF.
        gpio_dt_spec pinA = {};
        gpio_dt_spec pinB = {};
        gpio_callback cbA = {};
        gpio_callback cbB = {};
        struct k_timer settleTimer = {};
        struct k_spinlock lock = {};
        atomic_t counted = ATOMIC_INIT(0);
        uint8_t state = 0;
        k_timeout_t settleTime = K_NO_WAIT;
    };
}

#endif
