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
#include "Pins.hpp"
#include "PinMapJson.hpp"
#include "Motion.hpp"
#include "PersistBlob.hpp"
#include "Settings.hpp"

#include <dt-bindings/screwsync/pins.h>
#include <esp_rom_gpio.h>
#include <hal/pcnt_ll.h>
#include <soc/gpio_pins.h>
#include <soc/gpio_sig_map.h>
#include <string.h>
#include <zephyr/devicetree.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(pins, LOG_LEVEL_INF);

#define CONNECTORS_NODE DT_COMPAT_GET_ANY_STATUS_OKAY(screwsync_connectors)

#if !DT_NODE_EXISTS(CONNECTORS_NODE)
#error "The board overlay needs a screwsync,connectors node"
#endif
#if !DT_NODE_EXISTS(DT_NODELABEL(pcnt))
#error "The board needs the pcnt node"
#endif

using namespace PinMap;

namespace
{
    constexpr const char *NVS_NS = "pins";
    constexpr const char *NVS_KEY = "map";
    // GPIO matrix input signals of PCNT unit n are 4 apart.
    constexpr uint32_t PCNT_SIGNAL_STRIDE = PCNT_SIG_CH0_IN1_IDX - PCNT_SIG_CH0_IN0_IDX;
    constexpr uint32_t APB_MHZ = 80;

    constexpr int16_t pinCode(uint32_t v)
    {
        return v == PIN_5V ? PinMap::POWER_5V : (v == PIN_GND ? PinMap::POWER_GND : (int16_t)v);
    }

#define PIN_CODE(node, prop, idx) pinCode(DT_PROP_BY_IDX(node, prop, idx)),
#define CONNECTOR_INIT(node) \
    {DT_NODE_FULL_NAME(node), DT_PROP(node, title), DT_PROP(node, row), DT_PROP(node, col), DT_PROP_LEN(node, pins), {DT_FOREACH_PROP_ELEM(node, pins, PIN_CODE)}},

    const Connector CONNECTORS[] = {DT_FOREACH_CHILD(CONNECTORS_NODE, CONNECTOR_INIT)};

    // Each list ends with a filler, so that a missing property still gives a valid array.
#define ELEM(node, prop, idx) DT_PROP_BY_IDX(node, prop, idx),
#define LIST(prop) COND_CODE_1(DT_NODE_HAS_PROP(CONNECTORS_NODE, prop), (DT_FOREACH_PROP_ELEM(CONNECTORS_NODE, prop, ELEM)), ())
#define COUNT(prop) DT_PROP_LEN_OR(CONNECTORS_NODE, prop, 0)

    const uint8_t STRAPPING[] = {LIST(strapping_gpios) 0};
    const uint8_t RESERVED[] = {LIST(reserved_gpios) 0};
    const char *const RESERVED_NOTES[] = {LIST(reserved_notes) ""};

    static_assert(ARRAY_SIZE(CONNECTORS) <= MAX_CONNECTORS, "too many connectors");
    static_assert(COUNT(strapping_gpios) <= MAX_STRAPPING, "too many strapping pins");
    static_assert(COUNT(reserved_gpios) <= MAX_RESERVED, "too many reserved pins");
    static_assert(COUNT(reserved_notes) == COUNT(reserved_gpios), "one note per reserved pin");

    const int32_t DEFAULT_Z_MOTOR[] = {LIST(z_motor) - 1};
    const int32_t DEFAULT_X_MOTOR[] = {LIST(x_motor) - 1};
    const int32_t DEFAULT_SPINDLE[] = {LIST(spindle) - 1};
    const int32_t DEFAULT_Z_HANDWHEEL[] = {LIST(z_handwheel) - 1};
    const int32_t DEFAULT_X_HANDWHEEL[] = {LIST(x_handwheel) - 1};
    const int32_t DEFAULT_PROBE[] = {LIST(probe) - 1};

    struct DefaultPins
    {
        Fn fn;
        const int32_t *gpios;
        size_t count;
    };

    const DefaultPins DEFAULTS[] = {
        {Fn::ZMotor, DEFAULT_Z_MOTOR, COUNT(z_motor)},
        {Fn::XMotor, DEFAULT_X_MOTOR, COUNT(x_motor)},
        {Fn::Spindle, DEFAULT_SPINDLE, COUNT(spindle)},
        {Fn::ZHandwheel, DEFAULT_Z_HANDWHEEL, COUNT(z_handwheel)},
        {Fn::XHandwheel, DEFAULT_X_HANDWHEEL, COUNT(x_handwheel)},
        {Fn::Probe, DEFAULT_PROBE, COUNT(probe)},
    };

    const struct device *const GPIO0 = DEVICE_DT_GET(DT_NODELABEL(gpio0));
    const struct device *const GPIO1 = DEVICE_DT_GET(DT_NODELABEL(gpio1));

    constexpr const char *DISABLED_TEXT[FEATURE_COUNT] = {"X motor disabled", "homing disabled", "probe disabled",
                                                          "pendant disabled"};
    constexpr const char *NOT_WIRED_TEXT[FEATURE_COUNT] = {"X motor not wired", "homing not wired", "probe not wired",
                                                           "pendant not wired"};

    Board g_board;
    Map g_active;
    uint8_t g_disabledFeatures = 0;
    Stored g_stored;
    bool g_defaults = false;
    char g_err[ERROR_MAX];
    char g_fault[ERROR_MAX];

    void buildBoard()
    {
        g_board = {};
        g_board.name = DT_PROP(CONNECTORS_NODE, board_name);
        g_board.connectorCount = ARRAY_SIZE(CONNECTORS);
        for (size_t i = 0; i < ARRAY_SIZE(CONNECTORS); i++) {
            g_board.connectors[i] = CONNECTORS[i];
        }
        g_board.strappingCount = COUNT(strapping_gpios);
        memcpy(g_board.strapping, STRAPPING, g_board.strappingCount);
        g_board.reservedCount = COUNT(reserved_gpios);
        memcpy(g_board.reserved, RESERVED, g_board.reservedCount);
        for (size_t i = 0; i < g_board.reservedCount; i++) {
            g_board.reservedNotes[i] = RESERVED_NOTES[i];
        }
        for (size_t i = 0; i < g_board.connectorCount; i++) {
            if (strlen(g_board.connectors[i].id) > ID_MAX) {
                LOG_ERR("connector id %s is too long to save", g_board.connectors[i].id);
            }
        }
        g_board.pcntUnits = DT_CHILD_NUM_STATUS_OKAY(DT_NODELABEL(pcnt));
        g_board.tickNs = 1000000000u / CONFIG_SYS_CLOCK_TICKS_PER_SEC;
    }

    void updatePpr()
    {
        const Settings::Conf &c = Settings::g_active;
        g_board.ppr[(size_t)Fn::Spindle] = (float)c.encoderPpr;
        g_board.ppr[(size_t)Fn::ZHandwheel] = c.z.handwheelPpr;
        g_board.ppr[(size_t)Fn::XHandwheel] = c.x.handwheelPpr;
    }

    void defaults(Map &out)
    {
        memset(&out, 0, sizeof(out));
        for (const DefaultPins &d : DEFAULTS) {
            Assignment a;
            if (!d.count) {
                continue;
            }
            if (fromGpios(g_board, d.fn, d.gpios, d.count, a)) {
                add(out, a);
            } else {
                LOG_ERR("default pins of %s are not next to each other in one connector", def(d.fn).id);
            }
        }
    }

    Settings::Wired wiredIn(const Map &map)
    {
        return {wired(map, Feature::Homing), wired(map, Feature::Probe), wired(map, Feature::Pendant)};
    }

    void warnIgnored(const char *msg)
    {
        LOG_WRN("pin map: %s, ignored", msg);
    }

    // The saved assignments that are known to this firmware and board, not validated.
    bool loadSaved(Map &out)
    {
        memset(&out, 0, sizeof(out));
        size_t n = PersistBlob::load(NVS_NS, NVS_KEY, &g_stored, sizeof(g_stored));
        if (n == 0) {
            return false;
        }
        if (n != sizeof(g_stored) || !fromStored(g_board, g_stored, out, warnIgnored)) {
            LOG_ERR("saved pin map does not fit this firmware, using the board defaults");
            return false;
        }
        return true;
    }

    bool save(const Map &map)
    {
        toStored(g_board, map, g_stored);
        return PersistBlob::save(NVS_NS, NVS_KEY, &g_stored, sizeof(g_stored));
    }

    const struct device *portOf(int gpio)
    {
        return gpio < 32 ? GPIO0 : GPIO1;
    }

    gpio_dt_spec specOf(const Assignment &a, size_t signal)
    {
        int gpio = gpioOf(g_board, a, signal);
        if (gpio < 0 || gpio > 48 || isReserved(g_board, gpio)) {
            return {};
        }
        const SignalOptions &o = a.options[signal];
        gpio_dt_flags_t flags = o.invert ? GPIO_ACTIVE_LOW : GPIO_ACTIVE_HIGH;
        if (def(a.fn).dir == Dir::In) {
            flags |= o.pull == Pull::Up ? GPIO_PULL_UP : (o.pull == Pull::Down ? GPIO_PULL_DOWN : 0);
        }
        return {portOf(gpio), (gpio_pin_t)(gpio % 32), flags};
    }

    void configureUnused()
    {
        uint8_t unused[MAX_GPIO + 1];
        size_t n = unusedGpios(g_board, g_active, unused, sizeof(unused));
        for (size_t i = 0; i < n; i++) {
            gpio_pin_configure(portOf(unused[i]), unused[i] % 32, GPIO_INPUT);
        }
    }

    void routePendantUart()
    {
        const Assignment *tx = find(g_active, Fn::PendantTx);
        const Assignment *rx = find(g_active, Fn::PendantRx);
        gpio_dt_spec txSpec = tx ? specOf(*tx, 0) : gpio_dt_spec{};
        gpio_dt_spec rxSpec = rx ? specOf(*rx, 0) : gpio_dt_spec{};
        if (!txSpec.port || !rxSpec.port) {
            esp_rom_gpio_connect_in_signal(GPIO_MATRIX_CONST_ONE_INPUT, U2RXD_IN_IDX, false);
            return;
        }
        bool txInvert = tx->options[0].invert;
        gpio_pin_configure(txSpec.port, txSpec.pin, txInvert ? GPIO_OUTPUT_LOW : GPIO_OUTPUT_HIGH);
        esp_rom_gpio_connect_out_signal(gpioOf(g_board, *tx, 0), U2TXD_OUT_IDX, txInvert, false);
        bool rxInvert = rx->options[0].invert;
        gpio_pin_configure_dt(&rxSpec, GPIO_INPUT | (rxInvert ? GPIO_PULL_DOWN : GPIO_PULL_UP));
        esp_rom_gpio_connect_in_signal(gpioOf(g_board, *rx, 0), U2RXD_IN_IDX, rxInvert);
    }

    void routePcnt()
    {
        bool used[8] = {};
        for (size_t i = 0; i < g_active.count; i++) {
            const Assignment &as = g_active.list[i];
            int unit = pcntUnit(g_active, as.fn);
            gpio_dt_spec a = specOf(as, 0);
            gpio_dt_spec b = specOf(as, 1);
            if (unit < 0 || unit >= (int)ARRAY_SIZE(used) || !a.port || !b.port) {
                continue;
            }
            used[unit] = true;
            gpio_pin_configure_dt(&a, GPIO_INPUT);
            gpio_pin_configure_dt(&b, GPIO_INPUT);
            uint32_t gpioA = gpioOf(g_board, as, 0);
            uint32_t gpioB = gpioOf(g_board, as, 1);
            bool invA = as.options[0].invert;
            bool invB = as.options[1].invert;
            uint32_t offset = unit * PCNT_SIGNAL_STRIDE;
            esp_rom_gpio_connect_in_signal(gpioA, PCNT_SIG_CH0_IN0_IDX + offset, invA);
            esp_rom_gpio_connect_in_signal(gpioB, PCNT_CTRL_CH0_IN0_IDX + offset, invB);
            esp_rom_gpio_connect_in_signal(gpioB, PCNT_SIG_CH1_IN0_IDX + offset, invB);
            esp_rom_gpio_connect_in_signal(gpioA, PCNT_CTRL_CH1_IN0_IDX + offset, invA);
            uint32_t filterCycles = ((uint32_t)as.filterNs * APB_MHZ + 500) / 1000;
            pcnt_ll_set_glitch_filter_thres(PCNT_LL_GET_HW(0), unit, filterCycles);
            pcnt_ll_enable_glitch_filter(PCNT_LL_GET_HW(0), unit, filterCycles != 0);
        }
        for (int unit = 0; unit < g_board.pcntUnits && unit < (int)ARRAY_SIZE(used); unit++) {
            if (!used[unit]) {
                const uint32_t sigs[] = {PCNT_SIG_CH0_IN0_IDX, PCNT_CTRL_CH0_IN0_IDX, PCNT_SIG_CH1_IN0_IDX,
                                         PCNT_CTRL_CH1_IN0_IDX};
                uint32_t offset = unit * PCNT_SIGNAL_STRIDE;
                for (uint32_t sig : sigs) {
                    esp_rom_gpio_connect_in_signal(GPIO_MATRIX_CONST_ZERO_INPUT, sig + offset, false);
                }
            }
        }
    }
}

namespace Pins
{
    void begin()
    {
        static Map saved;
        buildBoard();
        g_defaults = !loadSaved(saved);
        if (g_defaults) {
            defaults(saved);
        }
        Settings::applyLoadedFeatureDefaults(wiredIn(saved));
        keepValid(g_board, saved, g_active, warnIgnored);
        g_disabledFeatures = disabledFeatures(Settings::g_active);
        removeFeatures(g_active, g_disabledFeatures);
        updatePpr();
        for (size_t i = 0; i < g_active.count; i++) {
            if (checkEdgeRate(g_board, g_active.list[i], g_err, sizeof(g_err))) {
                LOG_WRN("pin map: %s", g_err);
            }
        }
        if (missingRequired(g_active, g_fault, sizeof(g_fault))) {
            LOG_ERR("pin map: %s", g_fault);
        } else {
            g_fault[0] = '\0';
        }
        routePcnt();
        routePendantUart();
        configureUnused();
    }

    size_t count(Fn fn)
    {
        return countOf(g_active, fn);
    }

    bool spec(Fn fn, size_t nth, size_t signal, gpio_dt_spec &out)
    {
        const Assignment *a = find(g_active, fn, nth);
        out = a ? specOf(*a, signal) : gpio_dt_spec{};
        return out.port != nullptr;
    }

    bool spec(Fn fn, size_t signal, gpio_dt_spec &out)
    {
        return spec(fn, 0, signal, out);
    }

    Encoder encoder(Fn fn)
    {
        const Assignment *a = find(g_active, fn);
        return a ? a->encoder : Encoder::None;
    }

    int pcntUnit(Fn fn)
    {
        return PinMap::pcntUnit(g_active, fn);
    }

    uint32_t filterNs(Fn fn)
    {
        const Assignment *a = find(g_active, fn);
        return a ? a->filterNs : 0;
    }

    const char *unavailable(Feature feature)
    {
        if (wired(g_active, feature)) {
            return nullptr;
        }
        bool disabled = g_disabledFeatures & featureBit(feature);
        return (disabled ? DISABLED_TEXT : NOT_WIRED_TEXT)[(size_t)feature];
    }

    uint8_t disabledFeatures(const Settings::Conf &conf)
    {
        return (conf.xMotorEnabled ? 0 : featureBit(Feature::XMotor)) | (conf.homingEnabled ? 0 : featureBit(Feature::Homing)) |
               (conf.probeEnabled ? 0 : featureBit(Feature::Probe)) | (conf.pendantEnabled ? 0 : featureBit(Feature::Pendant));
    }

    void clearDisabledFeatures()
    {
        uint8_t disabled = disabledFeatures(Settings::g_active);
        if (!disabled) {
            return;
        }
        static Map saved;
        if (!loadSaved(saved)) {
            defaults(saved);
        }
        if (removeFeatures(saved, disabled)) {
            save(saved);
        }
    }

    Settings::Wired savedWired()
    {
        static Map saved;
        if (!loadSaved(saved)) {
            defaults(saved);
        }
        return wiredIn(saved);
    }

    bool inputActive(Fn fn, size_t nth, uint64_t levels)
    {
        const Assignment *a = find(g_active, fn, nth);
        int gpio = a ? gpioOf(g_board, *a, 0) : -1;
        if (gpio < 0 || gpio > (int)MAX_GPIO) {
            return false;
        }
        return (bool)(levels >> gpio & 1) != a->options[0].invert;
    }

    size_t sampledGpios(uint8_t *out, size_t outMax)
    {
        return PinMap::sampledGpios(g_board, g_active, out, outMax);
    }

    int readRaw(int gpio)
    {
        return gpio < 0 || gpio > (int)MAX_GPIO ? -1 : gpio_pin_get_raw(portOf(gpio), gpio % 32);
    }

    bool usingDefaults()
    {
        return g_defaults;
    }

    const char *fault()
    {
        return g_fault[0] ? g_fault : nullptr;
    }

    int toJson(char *out, size_t outMax)
    {
        static Map saved;
        if (!loadSaved(saved)) {
            defaults(saved);
        }
        updatePpr();
        return PinMapJson::encode(g_board, saved, out, outMax);
    }

    const char *fromJson(char *json, size_t len)
    {
        if (!Motion::configurable()) {
            return "machine not idle";
        }
        static Map map;
        const char *refusal = parse(json, len, map);
        if (refusal) {
            return refusal;
        }
        return save(map) ? nullptr : "save failed";
    }

    const char *parse(char *json, size_t len, Map &out)
    {
        updatePpr();
        return PinMapJson::decode(g_board, json, len, out, g_err, sizeof(g_err));
    }

    const char *saveIfChanged(const Map &map)
    {
        static Map current;
        static Stored currentStored;
        if (!loadSaved(current)) {
            defaults(current);
        }
        toStored(g_board, current, currentStored);
        toStored(g_board, map, g_stored);
        if (!memcmp(&currentStored, &g_stored, sizeof(g_stored))) {
            return nullptr;
        }
        return save(map) ? nullptr : "save failed";
    }

    const char *reset()
    {
        static Map map;
        defaults(map);
        return save(map) ? nullptr : "save failed";
    }
}
