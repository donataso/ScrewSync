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
#include "ModeSteps.hpp"
#include "GcodePredefined.hpp"
#include "HomeInput.hpp"
#include "PersistBlob.hpp"
#include "Wcs.hpp"

#ifndef FW_VERSION
#define FW_VERSION "dev"
#endif

#ifdef CONFIG_ESP_SPIRAM
#define EXT_RAM_BSS __attribute__((section(".ext_ram.bss")))
#else
#define EXT_RAM_BSS
#endif

// Work offsets #5221+ are saved by Wcs; the other persistent numbers are one blob.
namespace
{
    constexpr const char *NVS_NS = "ngc";
    constexpr const char *NVS_KEY = "persist";

    double g_cells[Gcode::CELL_COUNT] EXT_RAM_BSS;
    double g_blob[Gcode::PERSIST_COUNT] EXT_RAM_BSS;
}

namespace Mode::Detail
{
    void paramsBegin()
    {
        Gcode::setVersion(FW_VERSION);
        Gcode::Params &p = params();
        p.attach(g_cells);
        if (HomeInput::sensors() && PersistBlob::load(NVS_NS, NVS_KEY, g_blob, sizeof(g_blob)) == sizeof(g_blob)) {
            p.loadPersistent(g_blob);
        }
        double number;
        bool known;
        p.numbered(Gcode::ACTIVE_WCS_NUMBER, number, known);
        number += 0.0001;
        if (!(number >= 1 && number < Wcs::COUNT + 1) || Wcs::select((size_t)number - 1)) {
            Wcs::select(0);
            p.setNumbered(Gcode::ACTIVE_WCS_NUMBER, 1, known);
        }
    }

    void paramsSave()
    {
        if (params().takePersistentDirty() && HomeInput::sensors()) {
            params().savePersistent(g_blob);
            PersistBlob::save(NVS_NS, NVS_KEY, g_blob, sizeof(g_blob));
        }
        Wcs::flush();
    }
}
