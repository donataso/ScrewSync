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
#include "LinkUart.hpp"
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(link_uart, LOG_LEVEL_INF);

namespace
{
    const struct device *const g_uart = DEVICE_DT_GET(DT_CHOSEN(screwsync_link_uart));

    // Bytes are dropped when full; the frame CRC catches the gap.
    K_MSGQ_DEFINE(g_rx, sizeof(uint8_t), 256, 1);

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
}

namespace LinkUart
{
    bool begin()
    {
        if (!device_is_ready(g_uart)) {
            LOG_ERR("link UART not ready");
            return false;
        }
        uart_irq_callback_user_data_set(g_uart, onIrq, nullptr);
        uart_irq_rx_enable(g_uart);
        return true;
    }

    bool read(uint8_t &b)
    {
        return k_msgq_get(&g_rx, &b, K_NO_WAIT) == 0;
    }

    void write(const uint8_t *data, size_t len)
    {
        for (size_t i = 0; i < len; i++) {
            uart_poll_out(g_uart, data[i]);
        }
    }
}
