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
#ifndef DisplayInternal_h
#define DisplayInternal_h

#include "Display.hpp"
#include "DisplayFormat.hpp"
#include "DisplayText.hpp"
#include "DisplayTheme.hpp"
#include "ModeCells.hpp"
#include "Nextion.hpp"
#include "NextionUiLayout.hpp"
#include "Status.hpp"
#include <stddef.h>
#include <stdint.h>

namespace Display::Detail
{
    using Nextion::KEY_MAX;

    void pushSelected(const char *component, bool selected);
    void showToast(const char *msg);
    void setToastShown();

    void pushStatus();
    void pushSoon();
    void clearPreview();

    bool pushCellType(size_t slot, Theme::CellType type);

    bool keypadOpen();

    bool pinsOpen();
    void setPinsOpen(bool open);
    bool pushPins();
    void pushPinsView();

    bool networkOpen();
    void setNetworkOpen(bool open);
    bool pushNetwork();
    void pushNetworkView();

    // locked: a job runs, so mode picks and value cells are inactive. No mode is selected on the MDI page.
    void pushMenu(Mode::Id current, bool locked, bool modeSelected);
    // Returns whether any cell's type changed.
    bool pushPanel(Mode::Id id, const char *params, bool locked);
    // Gear and Async direction button of the running view; returns whether it toggled.
    bool pushRunDir(Mode::Id id, const char *params, bool running);

    void armRunView(bool armed);
    // Closes an open or requested run view on the next push. False if none.
    bool requestRunViewClose();
    bool runViewOpen();

    void setPanelPage(size_t page);
    size_t panelPage();

    // Runs a command line as the display's, and logs and reports a refusal.
    void runLine(const char *line, char *reply, size_t replyMax);

    // The args of a "ui mdi " line.
    void mdiCommand(const char *args, char *reply, size_t replyMax);
    void mdiPageShown();
    void pushMdi(const Status::Snapshot &s);

    void openPicker();
    void pushPicker();
    void selectPickerGroup(const char *group);
}

#endif
