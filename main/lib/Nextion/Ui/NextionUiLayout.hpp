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
#ifndef NextionUiLayout_h
#define NextionUiLayout_h

#include <stddef.h>
#include <stdint.h>

// The Nextion 5in UI: displays/nextion/5in/ and scripts/screenshots.py.
namespace Nextion::Ui
{
    // displays/nextion/5in/app.toml font order; arrows exist only in the symbols font.
    constexpr int FONT_LABEL = 0;
    constexpr int FONT_SYMBOLS = 2;

    // Page ids, displays/nextion/5in/app.toml order.
    constexpr uint8_t PAGE_MAIN = 0;
    constexpr uint8_t PAGE_THREADS = 1;
    constexpr uint8_t PAGE_MDI = 2;
    // Pages that include pages/lib/header.nx; each also has lockSync and layoutSync.
    constexpr uint8_t HEADER_PAGES[] = {PAGE_MAIN, PAGE_MDI};

    constexpr size_t MENU_SLOTS = 10;
    constexpr size_t PICKER_SLOT = 15; // "picker" button in the last narrow cell
    constexpr size_t TOAST_MAX_CHARS = 60; // page0 toast.txt_maxl

    // Must match gcodePic and gcodeTool in displays/nextion/5in/pages/page0.page.toml.
    constexpr char PREVIEW_PATH[] = "ram/preview.jpg";
    constexpr int PREVIEW_X = 320;
    constexpr int PREVIEW_Y = 80;
    constexpr int PREVIEW_W = 464;
    constexpr int PREVIEW_H = 288;
    constexpr int TOOL_SIZE = 8;
}

#endif
