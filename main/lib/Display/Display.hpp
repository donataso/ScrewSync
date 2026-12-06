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
#ifndef Display_h
#define Display_h

#include <stdint.h>
#include <stddef.h>

namespace Display
{
    void begin();

    bool connected();

    // Opens the selected mode's run view, as the screen's Prepare. The refusal, or nullptr.
    const char *prepare();
    // True while the selected mode has a run view that is not open.
    bool prepareDue();
    // Closes a shown toast, else the open run view, as the screen's tap and Back. The refusal, or nullptr.
    const char *back();
    // True while a toast or the run view is open.
    bool backDue();
    // Sends the MDI page's input line, as the screen's SEND. False when the page is not shown.
    bool sendMdi();

    // Image px = origin + mm * pxPerMm; Z across, X down. pxPerMm 0 = unknown.
    struct PreviewMapping
    {
        float originX;
        float originY;
        float pxPerMm;
    };

    // A baseline JPEG into the display's RAM for the gcode panel. Blocks the link for the transfer.
    bool sendPreview(const uint8_t *jpeg, size_t len, const PreviewMapping &mapping);
}

#endif
