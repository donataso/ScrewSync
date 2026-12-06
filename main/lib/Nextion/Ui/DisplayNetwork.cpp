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
#include "DisplayInternal.hpp"
#include "Wifi.hpp"
#include <stdio.h>
#include <zephyr/sys/atomic.h>

using namespace Display::Theme;
using namespace Nextion;
using namespace Nextion::Ui;

namespace
{
    atomic_t g_open = ATOMIC_INIT(0);

    bool pushNetworkCell(size_t slot, CellType type, int color, const char *command, const char *fmt, const char *value)
    {
        char key[KEY_MAX];
        snprintf(key, sizeof(key), "c%u.txt", (unsigned)slot);
        pushText(key, fmt, value);
        snprintf(key, sizeof(key), "c%u", (unsigned)slot);
        pushColor(key, "bco", color);
        pushColor(key, "bco2", type == CellType::Info ? COLOR_PAGE : COLOR_BUTTON_PRESSED);
        pushColor(key, "borderc", color);
        pushColor(key, "pco", COLOR_TEXT);
        snprintf(key, sizeof(key), "cCmd%u.txt", (unsigned)slot);
        pushText(key, "%s", command);
        return Display::Detail::pushCellType(slot, type);
    }
}

namespace Display::Detail
{
    bool networkOpen()
    {
        return atomic_get(&g_open);
    }

    void setNetworkOpen(bool open)
    {
        if (open) {
            setPinsOpen(false);
        }
        if (atomic_set(&g_open, open) != open) {
            pushSoon();
        }
    }

    void pushNetworkView()
    {
        if (pushNum("networkOpen", networkOpen())) {
            writeCommand("click networkSync,1");
        }
    }

    bool pushNetwork()
    {
        bool on = Wifi::enabled();
        Wifi::Mode m = Wifi::mode();
        bool ap = m == Wifi::Mode::AccessPoint;
        const char *stateFmt = "Status: %s";
        const char *state = Wifi::modeName();
        if (m == Wifi::Mode::Station) {
            stateFmt = "SSID: %s";
            state = Wifi::ssid();
        } else if (ap) {
            stateFmt = "AP: %s";
            state = Wifi::apName();
        }
        const char *ip = Wifi::ip();
        bool changed = pushNetworkCell(0, CellType::Latch, on ? COLOR_SELECTED : COLOR_BUTTON, on ? "wifi off" : "wifi on", "Wi-Fi: %s",
                                       on ? "On" : "Off");
        changed |= pushNetworkCell(1, CellType::Latch, ap ? COLOR_SELECTED : COLOR_BUTTON, ap ? "wifi ap off" : "wifi ap on",
                                   "Force AP: %s", ap ? "On" : "Off");
        changed |= pushNetworkCell(2, CellType::Info, COLOR_PAGE, "", stateFmt, state);
        changed |= pushNetworkCell(3, CellType::Info, COLOR_PAGE, "", "IP: %s", ip && *ip ? ip : "-");
        for (size_t slot = 4; slot < ModeCells::MAX; slot++) {
            changed |= pushCellType(slot, CellType::Hidden);
        }
        return changed;
    }
}
