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
#include "MdiConsole.hpp"
#include <stdio.h>
#include <string.h>
#include <zephyr/sys/atomic.h>

using namespace Display::Detail;
using namespace Display::Theme;
using namespace Nextion;
using namespace Nextion::Ui;

namespace
{
    MdiConsole g_console;
    atomic_t g_sendRequested = ATOMIC_INIT(0);

    int resultColor(MdiConsole::State state)
    {
        switch (state) {
        case MdiConsole::State::Running:
            return COLOR_ZERO;
        case MdiConsole::State::Done:
            return COLOR_START;
        case MdiConsole::State::Failed:
            return COLOR_ERROR;
        default:
            return COLOR_DIM;
        }
    }

    // The input line is edited on the display, so it is written without the push cache.
    void setInput(const char *text)
    {
        char cmd[MdiConsole::INPUT_MAX + 20];
        size_t n = snprintf(cmd, sizeof(cmd), "mdiLine.txt=\"");
        for (const char *c = text; *c && n < sizeof(cmd) - 2; c++) {
            cmd[n++] = safeChar(*c);
        }
        cmd[n++] = '"';
        cmd[n] = '\0';
        writeCommand(cmd);
        writeCommand("click mdiLineSync,1");
    }
}

namespace Display::Detail
{
    void mdiCommand(const char *args, char *reply, size_t replyMax)
    {
        if (!strncmp(args, "send ", 5)) {
            runLine(args + 5, reply, replyMax);
            g_console.sent(args + 5, reply);
            pushSoon();
        } else if (!strncmp(args, "up ", 3)) {
            setInput(g_console.older(args + 3));
        } else if (!strncmp(args, "down ", 5)) {
            setInput(g_console.newer(args + 5));
        }
    }

    void mdiPageShown()
    {
        g_console.resetRecall();
    }

    void pushMdi(const Status::Snapshot &s)
    {
        // While busy, SEND is STOP.
        if (atomic_clear(&g_sendRequested) && !s.busy) {
            writeCommand("click mdiSend,0");
        }
        g_console.update((uint32_t)s.mdiDone, s.busy, s.error);
        size_t shown = g_console.count();
        for (size_t i = 0; i < MdiConsole::ROWS; i++) {
            char key[KEY_MAX];
            char result[MdiConsole::RESULT_MAX] = "";
            snprintf(key, sizeof(key), "mdiLog%u.txt", (unsigned)i);
            if (i < shown) {
                pushText(key, "> %s", g_console.row(i).line);
                g_console.result(i, result, sizeof(result));
            } else {
                pushText(key, "");
            }
            snprintf(key, sizeof(key), "mdiRes%u.txt", (unsigned)i);
            pushText(key, "%s", result);
            snprintf(key, sizeof(key), "mdiRes%u", (unsigned)i);
            pushColor(key, "pco", i < shown ? resultColor(g_console.row(i).state) : COLOR_TEXT);
        }
    }
}

namespace Display
{
    bool sendMdi()
    {
        if (page() != PAGE_MDI) {
            return false;
        }
        atomic_set(&g_sendRequested, 1);
        Detail::pushSoon();
        return true;
    }
}
