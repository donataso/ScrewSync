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
#include "Machine.hpp"
#include <stdio.h>

namespace Display::Detail
{
    void pushSelected(const char *component, bool selected)
    {
        Nextion::pushColor(component, "bco", selected ? Theme::COLOR_SELECTED : Theme::COLOR_BUTTON);
    }

    void showToast(const char *msg)
    {
        char text[Nextion::Ui::TOAST_MAX_CHARS + 1];
        size_t n = 0;
        for (; *msg && n < Nextion::Ui::TOAST_MAX_CHARS; msg++) {
            if (*msg >= 32 && *msg <= 126) {
                text[n++] = Nextion::safeChar(*msg);
            }
        }
        text[n] = '\0';

        char cmd[Nextion::Ui::TOAST_MAX_CHARS + 16];
        if (Machine::state() == Machine::State::EStop) {
            snprintf(cmd, sizeof(cmd), "estopMsg.txt=\"%s\"", text);
            Nextion::writeCommand(cmd);
            snprintf(cmd, sizeof(cmd), "estopMsg.pco=%d", Theme::COLOR_ERROR);
            Nextion::writeCommand(cmd);
            return;
        }
        snprintf(cmd, sizeof(cmd), "toast.txt=\"%s\"", text);
        Nextion::writeCommand(cmd);
        Nextion::writeCommand("click toastShow,1");
        setToastShown();
    }
}
