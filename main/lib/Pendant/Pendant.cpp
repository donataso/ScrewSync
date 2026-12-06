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
#include "Jog.hpp"
#include "Mode.hpp"
#include "Motion.hpp"
#include "Outputs.hpp"
#include "PendantLayers.hpp"
#include "PendantLink.hpp"
#include "PendantMap.hpp"
#include "PendantMapJson.hpp"
#include "PendantSession.hpp"
#include "PersistBlob.hpp"
#include "Pins.hpp"
#include "RapidDial.hpp"
#include "Settings.hpp"
#include "Stepper.hpp"
#include "Switches.hpp"
#include "Watchdog.hpp"
#include <string.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/util.h>

LOG_MODULE_REGISTER(pendant, LOG_LEVEL_INF);

#if !DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(uart2))
#error "The pendant link needs uart2 enabled in the board overlay"
#endif

#define SETTINGS_FLASH DT_GPARENT(DT_NODELABEL(storage_partition))
// Zephyr NVS refuses an item larger than a sector less 4 allocation table entries.
constexpr size_t NVS_ATE_SIZE = 8;
constexpr size_t NVS_ITEM_MAX =
    (size_t)DT_PROP(SETTINGS_FLASH, erase_block_size) * CONFIG_SETTINGS_NVS_SECTOR_SIZE_MULT - 4 * NVS_ATE_SIZE;
static_assert(sizeof(PendantMap::Stored) <= NVS_ITEM_MAX, "the stored pendant map must fit one NVS item");

using PendantMap::EncoderTarget;
using PinMap::Fn;

static_assert(PendantLink::MAX_BUTTONS * PendantLayers::COUNT <= Switches::MAX_PENDANT_SWITCHES,
              "a switch per pendant button and layer");

namespace
{
    constexpr int32_t TICK_MS = 5;
    constexpr int THREAD_PRIORITY = 4;
    constexpr const char *NVS_NS = "pendant";
    constexpr const char *NVS_KEY = "map";
    constexpr int64_t BLINK_MS = 2000;
    constexpr int64_t BLINK_HALF_PERIOD_MS = 125;

    const struct device *const UART = DEVICE_DT_GET(DT_NODELABEL(uart2));

    // Bytes are dropped when full; the frame CRC catches the gap.
    K_MSGQ_DEFINE(g_rx, sizeof(uint8_t), 256, 1);

    K_THREAD_STACK_DEFINE(g_stack, 2048);
    struct k_thread g_threadData;

    PendantLink::FrameParser g_parser;
    PendantSession::Session g_session;
    PendantLink::Outputs g_outputs;
    uint8_t g_warnedVersion = PendantLink::VERSION;

    // g_store, g_stored and g_connected under g_storeLock; g_map is the link thread's copy.
    K_MUTEX_DEFINE(g_storeLock);
    PendantMap::Store g_store;
    PendantMapJson::Connected g_connected;
    PendantMap::Stored g_stored;
    PendantMap::TypeMap g_map;
    PendantLayers::Router g_layers;
    bool g_layer2 = false;
    atomic_t g_mapChanged = ATOMIC_INIT(0);
    atomic_t g_enterOta = ATOMIC_INIT(0);
    RapidDial::Dial g_rapid;
    // At boot, as the active pin map.
    uint8_t g_disabledFeatures = 0;
    char g_err[PinMap::ERROR_MAX];

    struct k_spinlock g_blinkLock;
    size_t g_blinkLed = 0;
    int64_t g_blinkUntilMs = 0;

    struct k_spinlock g_liveLock;
    Pendant::Live g_live;
    void (*g_onLiveChange)() = nullptr;

    // Link diagnostics while no pendant is known.
    constexpr int64_t RX_REPORT_MS = 10000;
    atomic_t g_rxBytes = ATOMIC_INIT(0);
    uint32_t g_badFrames = 0;
    uint32_t g_badHellos = 0;
    int64_t g_lastRxReportMs = 0;
    bool g_reportedSilent = false;

    void onIrq(const struct device *dev, void *)
    {
        uint8_t buf[32];
        uart_irq_update(dev);
        while (uart_irq_rx_ready(dev) > 0) {
            int n = uart_fifo_read(dev, buf, sizeof(buf));
            atomic_add(&g_rxBytes, n);
            for (int i = 0; i < n; i++) {
                k_msgq_put(&g_rx, &buf[i], K_NO_WAIT);
            }
        }
    }

    bool g_txFullWarned = false;

    // Never blocks: a frame that does not fit the TX FIFO is cut, and the pendant drops it on its CRC.
    void write(const uint8_t *wire, size_t len)
    {
        int sent = uart_fifo_fill(UART, wire, (int)len);
        if (sent < (int)len && !g_txFullWarned) {
            g_txFullWarned = true;
            LOG_WRN("pendant TX FIFO full, %d of %u bytes sent", sent, (unsigned)len);
        }
    }

    void warnIgnored(const char *msg)
    {
        LOG_WRN("%s, ignored", msg);
    }

    void load()
    {
        size_t n = PersistBlob::load(NVS_NS, NVS_KEY, &g_stored, sizeof(g_stored));
        if (n == 0) {
            return;
        }
        if (n != sizeof(g_stored) || !PendantMap::fromStored(g_stored, g_store, warnIgnored)) {
            LOG_ERR("saved pendant map does not fit this firmware, ignored");
            g_store = {};
        }
    }

    // Under g_storeLock.
    bool save()
    {
        PendantMap::toStored(g_store, g_stored);
        return PersistBlob::save(NVS_NS, NVS_KEY, &g_stored, sizeof(g_stored));
    }

    void touchType()
    {
        k_mutex_lock(&g_storeLock, K_FOREVER);
        if (PendantMap::touch(g_store, g_session.typeId()) && !save()) {
            LOG_ERR("pendant map save failed");
        }
        k_mutex_unlock(&g_storeLock);
    }

    size_t switchOf(size_t button, size_t layer)
    {
        return layer * PendantLink::MAX_BUTTONS + button;
    }

    // Each button's switch in its locked layer takes its level, the others are released.
    void baselineSwitches()
    {
        size_t buttons = g_session.layout().total(PendantLink::Channel::Button);
        for (size_t i = 0; i < PendantLink::MAX_BUTTONS; i++) {
            bool held = i < buttons && g_session.buttonHeld(i) && g_map.buttons[i] != PendantMap::LAYER2;
            for (size_t layer = 0; layer < PendantLayers::COUNT; layer++) {
                Switches::baselinePendantSwitch(switchOf(i, layer), held && layer == g_layers.layer(i));
            }
        }
    }

    void applyMap()
    {
        const PendantLink::Layout &layout = g_session.layout();
        k_mutex_lock(&g_storeLock, K_FOREVER);
        const PendantMap::TypeMap *found = PendantMap::find(g_store, g_session.typeId());
        g_map = found ? *found : PendantMap::TypeMap();
        PendantMap::removeFeatures(g_map, g_disabledFeatures);
        g_connected = {true, g_session.typeId(), (uint8_t)layout.total(PendantLink::Channel::Encoder),
                       (uint8_t)layout.total(PendantLink::Channel::Button),
                       (uint8_t)layout.total(PendantLink::Channel::Led),
                       (g_session.capabilities() & PendantLink::CAP_OTA) != 0};
        k_mutex_unlock(&g_storeLock);
        PinMap::Fn fns[PendantLink::MAX_BUTTONS * PendantLayers::COUNT];
        for (size_t i = 0; i < PendantLink::MAX_BUTTONS; i++) {
            for (size_t layer = 0; layer < PendantLayers::COUNT; layer++) {
                fns[switchOf(i, layer)] = g_map.buttonFn(i, layer == 1);
            }
        }
        Switches::mapPendantSwitches(fns, ARRAY_SIZE(fns));
        baselineSwitches();
        g_layer2 = g_map.layer2Held(g_session.lastInputs(), layout.total(PendantLink::Channel::Button));
        Switches::enableDials(g_map.feeds(EncoderTarget::JogStep), g_map.feeds(EncoderTarget::FeedOverride));
    }

    bool hasXMotor()
    {
        return Pins::count(Fn::XMotor) > 0;
    }

    int32_t rapidMaxDuPerMin()
    {
        int32_t z = Settings::g_active.z.speedRapidDuPerMin;
        int32_t x = hasXMotor() ? Settings::g_active.x.speedRapidDuPerMin : 0;
        return MAX(z, x);
    }

    void turnRapid(int32_t edges, int64_t nowMs)
    {
        if (Mode::busy()) {
            return;
        }
        int32_t before = Stepper::speedOverride();
        int32_t speed = g_rapid.turn(edges, (uint32_t)nowMs, before, rapidMaxDuPerMin());
        if (speed != before) {
            Stepper::setSpeedOverride(speed);
        }
    }

    bool sameLive(const Pendant::Live &a, const Pendant::Live &b)
    {
        return a.connected == b.connected && a.layer2 == b.layer2 && a.encoderCount == b.encoderCount &&
               a.buttonCount == b.buttonCount &&
               memcmp(a.encoders, b.encoders, sizeof(a.encoders)) == 0 && memcmp(a.held, b.held, sizeof(a.held)) == 0;
    }

    void publishLive()
    {
        Pendant::Live next;
        if (g_session.known()) {
            const PendantLink::Layout &layout = g_session.layout();
            const PendantLink::Inputs &inputs = g_session.lastInputs();
            next.connected = true;
            next.layer2 = g_layer2;
            next.encoderCount = layout.total(PendantLink::Channel::Encoder);
            for (size_t i = 0; i < next.encoderCount; i++) {
                next.encoders[i] = inputs.encoders[i];
            }
            next.buttonCount = layout.total(PendantLink::Channel::Button);
            for (size_t i = 0; i < next.buttonCount; i++) {
                next.held[i] = g_session.buttonHeld(i);
            }
        }
        k_spinlock_key_t key = k_spin_lock(&g_liveLock);
        bool changed = !sameLive(next, g_live);
        g_live = next;
        k_spin_unlock(&g_liveLock, key);
        if (changed && g_onLiveChange) {
            g_onLiveChange();
        }
    }

    void onHello(int64_t nowMs)
    {
        switch (g_session.hello(g_parser.payload, g_parser.payloadLen, nowMs)) {
        case PendantSession::HelloResult::Accepted:
        {
            LOG_INF("pendant type %u connected", g_session.typeId());
            atomic_clear(&g_mapChanged);
            touchType();
            g_layers.reset();
            applyMap();
            publishLive();
            break;
        }
        case PendantSession::HelloResult::OtherVersion:
            if (g_parser.payload[0] != g_warnedVersion) {
                g_warnedVersion = g_parser.payload[0];
                LOG_WRN("pendant protocol version %u, this firmware has %u, ignored", g_warnedVersion,
                        PendantLink::VERSION);
            }
            break;
        case PendantSession::HelloResult::Bad:
            if (g_badHellos++ == 0) {
                LOG_WRN("pendant hello rejected, %u bytes", (unsigned)g_parser.payloadLen);
            }
            break;
        }
    }

    void onInputs(int64_t nowMs)
    {
        PendantSession::Deltas deltas;
        if (!g_session.inputs(g_parser.payload, g_parser.payloadLen, nowMs, deltas)) {
            return;
        }
        g_layer2 = g_map.layer2Held(g_session.lastInputs(), deltas.buttonCount);
        publishLive();
        for (size_t i = 0; i < deltas.encoderCount; i++) {
            int32_t edges = g_map.encoders[i].invert ? -deltas.encoders[i] : deltas.encoders[i];
            if (edges == 0) {
                continue;
            }
            EncoderTarget target = g_map.encoderTarget(i, g_layer2);
            if (target == EncoderTarget::RapidSpeed) {
                turnRapid(edges, nowMs);
            } else if (PendantMap::handwheelFn(target) != PendantMap::NONE) {
                Handwheel::addEdges(PendantMap::handwheelFn(target), edges);
            }
        }
        Switches::PendantPost frame[PendantLink::MAX_BUTTONS * PendantLayers::COUNT];
        size_t frameCount = 0;
        for (size_t i = 0; i < deltas.buttonCount; i++) {
            if (deltas.buttonEdges[i] == 0 || g_map.buttons[i] == PendantMap::LAYER2) {
                continue;
            }
            PendantLayers::Post posts[PendantLayers::COUNT];
            g_layers.route(i, deltas.buttonEdges[i], g_session.buttonHeld(i), g_layer2, posts);
            for (size_t layer = 0; layer < PendantLayers::COUNT; layer++) {
                if (posts[layer].due) {
                    frame[frameCount++] = {switchOf(i, layer), posts[layer].edges, posts[layer].held};
                }
            }
        }
        Switches::postPendantSwitches(frame, frameCount);
    }

    void receive(int64_t nowMs)
    {
        uint8_t b;
        while (k_msgq_get(&g_rx, &b, K_NO_WAIT) == 0) {
            PendantLink::FrameParser::Event event = g_parser.feed(b);
            if (event == PendantLink::FrameParser::Event::Bad) {
                g_badFrames++;
            }
            if (event != PendantLink::FrameParser::Event::Frame) {
                continue;
            }
            if (g_parser.msg == PendantLink::Msg::Hello) {
                onHello(nowMs);
            } else if (g_parser.msg == PendantLink::Msg::Inputs) {
                onInputs(nowMs);
            }
        }
    }

    void updateLeds(int64_t nowMs)
    {
        for (size_t i = 0; i < PendantLink::MAX_LEDS; i++) {
            Fn fn = g_map.leds[i];
            if (fn == Fn::HandwheelFine) {
                g_outputs.leds[i] = Jog::fine();
            } else {
                g_outputs.leds[i] = fn != PendantMap::NONE && Outputs::commanded(fn);
            }
        }
        k_spinlock_key_t key = k_spin_lock(&g_blinkLock);
        size_t led = g_blinkLed;
        int64_t untilMs = g_blinkUntilMs;
        k_spin_unlock(&g_blinkLock, key);
        if (nowMs < untilMs) {
            g_outputs.leds[led] = (untilMs - nowMs) / BLINK_HALF_PERIOD_MS % 2 == 0;
        }
    }

    void reportRx(int64_t nowMs)
    {
        if (nowMs - g_lastRxReportMs < RX_REPORT_MS) {
            return;
        }
        g_lastRxReportMs = nowMs;
        auto bytes = (uint32_t)atomic_set(&g_rxBytes, 0);
        if (bytes > 0) {
            LOG_WRN("pendant not connected: %u bytes, %u bad frames, %u bad hellos received", bytes, g_badFrames,
                    g_badHellos);
        } else if (!g_reportedSilent) {
            g_reportedSilent = true;
            LOG_INF("pendant not connected: no bytes received");
        }
        g_badFrames = 0;
        g_badHellos = 0;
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
                Switches::releasePendantSwitches();
                g_layer2 = false;
                k_mutex_lock(&g_storeLock, K_FOREVER);
                g_connected = {};
                k_mutex_unlock(&g_storeLock);
                publishLive();
            }
            if (g_session.known() && atomic_clear(&g_mapChanged)) {
                applyMap();
            }
            if (atomic_clear(&g_enterOta) && g_session.known()) {
                LOG_INF("pendant sent to firmware update");
                write(wire, PendantLink::encodeEnterOta(wire, sizeof(wire)));
            }
            if (g_session.whoAreYouDue(nowMs)) {
                write(wire, PendantLink::encodeWhoAreYou(wire, sizeof(wire)));
                reportRx(nowMs);
            }
            updateLeds(nowMs);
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
        g_disabledFeatures = Pins::disabledFeatures(Settings::g_active);
        load();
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

    Live live()
    {
        k_spinlock_key_t key = k_spin_lock(&g_liveLock);
        Live copy = g_live;
        k_spin_unlock(&g_liveLock, key);
        return copy;
    }

    const char *blink(size_t led)
    {
        k_mutex_lock(&g_storeLock, K_FOREVER);
        bool connected = g_connected.connected;
        size_t leds = g_connected.leds;
        k_mutex_unlock(&g_storeLock);
        if (!connected) {
            return "no pendant connected";
        }
        if (led >= leds) {
            return "no such LED";
        }
        k_spinlock_key_t key = k_spin_lock(&g_blinkLock);
        g_blinkLed = led;
        g_blinkUntilMs = k_uptime_get() + BLINK_MS;
        k_spin_unlock(&g_blinkLock, key);
        return nullptr;
    }

    const char *enterOta()
    {
        k_mutex_lock(&g_storeLock, K_FOREVER);
        bool connected = g_connected.connected;
        bool ota = g_connected.ota;
        k_mutex_unlock(&g_storeLock);
        if (!connected) {
            return "no pendant connected";
        }
        if (!ota) {
            return "pendant has no firmware update";
        }
        atomic_set(&g_enterOta, 1);
        return nullptr;
    }

    void onLiveChange(void (*callback)())
    {
        g_onLiveChange = callback;
    }

    int toJson(char *out, size_t outMax)
    {
        k_mutex_lock(&g_storeLock, K_FOREVER);
        int len = PendantMapJson::encode(g_store, g_connected, out, outMax);
        k_mutex_unlock(&g_storeLock);
        return len;
    }

    const char *fromJson(char *json, size_t len)
    {
        if (!Motion::configurable()) {
            return "machine not idle";
        }
        static PendantMap::TypeMap map;
        const char *refusal = PendantMapJson::decode(json, len, map, g_err, sizeof(g_err));
        if (refusal) {
            return refusal;
        }
        k_mutex_lock(&g_storeLock, K_FOREVER);
        PendantMap::put(g_store, map);
        bool saved = save();
        k_mutex_unlock(&g_storeLock);
        atomic_set(&g_mapChanged, 1);
        return saved ? nullptr : "save failed";
    }

    void clearDisabledFeatures()
    {
        k_mutex_lock(&g_storeLock, K_FOREVER);
        if (PendantMap::removeFeatures(g_store, Pins::disabledFeatures(Settings::g_active)) && !save()) {
            LOG_ERR("pendant map save failed");
        }
        k_mutex_unlock(&g_storeLock);
    }

    int backupJson(char *out, size_t outMax)
    {
        k_mutex_lock(&g_storeLock, K_FOREVER);
        int len = PendantMapJson::encodeBackup(g_store, out, outMax);
        k_mutex_unlock(&g_storeLock);
        return len;
    }

    const char *parseBackup(char *json, size_t len, PendantMap::Store &out)
    {
        return PendantMapJson::decodeBackup(json, len, out, g_err, sizeof(g_err));
    }

    const char *restore(const PendantMap::Store &store)
    {
        k_mutex_lock(&g_storeLock, K_FOREVER);
        g_store = store;
        bool saved = save();
        k_mutex_unlock(&g_storeLock);
        atomic_set(&g_mapChanged, 1);
        return saved ? nullptr : "save failed";
    }
}
