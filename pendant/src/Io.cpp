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
#include "QuadDecoder.hpp"
#include "SwitchDebounce.hpp"
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(io, LOG_LEVEL_INF);

using PendantLink::Channel;

namespace
{
    constexpr uint32_t EC11_SETTLE_US = 1000;
    constexpr uint8_t DEBOUNCE_SAMPLES = 3;

    constexpr size_t WHEELS = 2;
    constexpr size_t ENCODERS = WHEELS + 1;
    constexpr size_t BUTTONS = 3;
    constexpr size_t LEDS = 2;

#define USER_NODE DT_PATH(zephyr_user)

    const gpio_dt_spec ENCODER_PINS[ENCODERS][2] = {
        {GPIO_DT_SPEC_GET_BY_IDX(USER_NODE, wheel_z_gpios, 0), GPIO_DT_SPEC_GET_BY_IDX(USER_NODE, wheel_z_gpios, 1)},
        {GPIO_DT_SPEC_GET_BY_IDX(USER_NODE, wheel_x_gpios, 0), GPIO_DT_SPEC_GET_BY_IDX(USER_NODE, wheel_x_gpios, 1)},
        {GPIO_DT_SPEC_GET_BY_IDX(USER_NODE, ec11_gpios, 0), GPIO_DT_SPEC_GET_BY_IDX(USER_NODE, ec11_gpios, 1)},
    };

    const gpio_dt_spec BUTTON_PINS[BUTTONS] = {
        GPIO_DT_SPEC_GET_BY_IDX(USER_NODE, button_gpios, 0),
        GPIO_DT_SPEC_GET_BY_IDX(USER_NODE, button_gpios, 1),
        GPIO_DT_SPEC_GET(USER_NODE, ec11_switch_gpios),
    };

    const gpio_dt_spec LED_PINS[LEDS] = {
        GPIO_DT_SPEC_GET_BY_IDX(USER_NODE, button_led_gpios, 0),
        GPIO_DT_SPEC_GET_BY_IDX(USER_NODE, button_led_gpios, 1),
    };

    const PendantLink::Layout LAYOUT = {
        {{Channel::Encoder, ENCODERS}, {Channel::Button, BUTTONS}, {Channel::Led, LEDS}},
        3,
    };

    QuadDecoder::Decoder g_decoders[ENCODERS];
    SwitchDebounce g_debounce[BUTTONS];
    uint8_t g_edges[BUTTONS];
}

namespace Io
{
    const PendantLink::Layout &layout()
    {
        return LAYOUT;
    }

    bool begin()
    {
        for (size_t i = 0; i < ENCODERS; i++) {
            k_timeout_t settle = i < WHEELS ? K_NO_WAIT : K_USEC(EC11_SETTLE_US);
            if (!g_decoders[i].begin(ENCODER_PINS[i][0], ENCODER_PINS[i][1], settle)) {
                LOG_ERR("encoder %u pins not ready", (unsigned)i);
                return false;
            }
        }
        for (size_t i = 0; i < BUTTONS; i++) {
            if (!gpio_is_ready_dt(&BUTTON_PINS[i]) || gpio_pin_configure_dt(&BUTTON_PINS[i], GPIO_INPUT) != 0) {
                LOG_ERR("button %u pin not ready", (unsigned)i);
                return false;
            }
            g_debounce[i] = {gpio_pin_get_dt(&BUTTON_PINS[i]) > 0, 0};
            g_edges[i] = g_debounce[i].stable ? 1 : 0;
        }
        for (size_t i = 0; i < LEDS; i++) {
            if (!gpio_is_ready_dt(&LED_PINS[i]) || gpio_pin_configure_dt(&LED_PINS[i], GPIO_OUTPUT_INACTIVE) != 0) {
                LOG_ERR("LED %u pin not ready", (unsigned)i);
                return false;
            }
        }
        return true;
    }

    void sample(PendantLink::Inputs &inputs)
    {
        for (size_t i = 0; i < ENCODERS; i++) {
            inputs.encoders[i] = (uint16_t)g_decoders[i].count();
        }
        for (size_t i = 0; i < BUTTONS; i++) {
            bool was = g_debounce[i].stable;
            g_debounce[i].pressed(gpio_pin_get_dt(&BUTTON_PINS[i]) > 0, DEBOUNCE_SAMPLES);
            if (g_debounce[i].stable != was) {
                g_edges[i] = (uint8_t)((g_edges[i] + 1) & 0x0F);
            }
            inputs.buttons[i] = g_edges[i];
        }
    }

    void setOutputs(const PendantLink::Outputs &outputs)
    {
        for (size_t i = 0; i < LEDS; i++) {
            gpio_pin_set_dt(&LED_PINS[i], outputs.leds[i] ? 1 : 0);
        }
    }

    void ledsOff()
    {
        setOutputs(PendantLink::Outputs{});
    }
}
