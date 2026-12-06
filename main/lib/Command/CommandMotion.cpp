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
#include "CommandInternal.hpp"
#include "Mode.hpp"
#include "Jog.hpp"
#include "RunSettings.hpp"

namespace
{
    using Command::Detail::skipSpaces;

    void jogStep(const char *v, char *out, size_t outMax)
    {
        long du;
        bool custom = !strncmp(v, "custom ", 7);
        if (custom) {
            v = skipSpaces(v + 7);
        }
        bool query = !*v && !custom;
        if (!query && Mode::busy()) {
            snprintf(out, outMax, "err jog step: stop first");
        } else if (!strcmp(v, "next") && !custom) {
            RunSettings::nextJogStep();
            snprintf(out, outMax, "ok step=%ld", (long)RunSettings::jogStepDu());
        } else if (query) {
            snprintf(out, outMax, "ok step=%ld", (long)RunSettings::jogStepDu());
        } else if (!Command::Detail::parseLong(v, du) || !RunSettings::setJogStepDu((int32_t)du, true, custom)) {
            snprintf(out, outMax, "err jog step [custom] <deci-microns> out of range");
        } else {
            snprintf(out, outMax, "ok step=%ld", du);
        }
    }

    void jogFine(const char *v, char *out, size_t outMax)
    {
        if (*v && Mode::busy()) {
            snprintf(out, outMax, "err jog fine: stop first");
            return;
        }
        if (!strcmp(v, "on") || !strcmp(v, "off")) {
            Jog::setFine(!strcmp(v, "on"));
        } else if (!strcmp(v, "toggle")) {
            Jog::setFine(!Jog::fine());
        } else if (*v) {
            snprintf(out, outMax, "err jog fine [on|off|toggle]");
            return;
        }
        snprintf(out, outMax, "ok fine=%s", Jog::fine() ? "on" : "off");
    }

    void jogPress(Stepper::Axis axis, const char *axisTok, const char *rest, char *out, size_t outMax)
    {
        int direction = rest[0] == '+' ? 1 : -1;
        const char *modifier = skipSpaces(rest + 1);
        bool isHold = !strcmp(modifier, "hold");
        if (!strcmp(modifier, "release")) {
            Jog::release(axis);
            snprintf(out, outMax, "ok %s %c release", axisTok, rest[0]);
            return;
        }
        if (*modifier && !isHold) {
            snprintf(out, outMax, "err jog %s +|- [hold|release]", axisTok);
            return;
        }
        const char *refusal = isHold ? Jog::hold(axis, direction) : Jog::tap(axis, direction);
        if (refusal) {
            snprintf(out, outMax, "err jog %s: %s", axisTok, refusal);
        } else {
            snprintf(out, outMax, "ok %s %c%s", axisTok, rest[0], isHold ? " hold" : "");
        }
    }

    void jogSpeed(const char *v, char *out, size_t outMax)
    {
        if (Mode::busy()) {
            snprintf(out, outMax, "err jog speed: stop first");
            return;
        }
        long du;
        if (!Command::Detail::parseLong(v, du) || du < 0 || du > INT32_MAX) {
            snprintf(out, outMax, "err jog speed <du/min|0>");
            return;
        }
        Stepper::setSpeedOverride((int32_t)du);
        snprintf(out, outMax, "ok speed=%ld", du);
    }
}

namespace Command::Detail
{
    void jog(const char *args, char *out, size_t outMax)
    {
        const char *a = skipSpaces(args);
        if (!strncmp(a, "step", 4) && (a[4] == '\0' || a[4] == ' ')) {
            jogStep(skipSpaces(a + 4), out, outMax);
            return;
        }
        if (!strncmp(a, "speed ", 6)) {
            jogSpeed(skipSpaces(a + 6), out, outMax);
            return;
        }
        if (!strncmp(a, "fine", 4) && (a[4] == '\0' || a[4] == ' ')) {
            jogFine(skipSpaces(a + 4), out, outMax);
            return;
        }
        char axisTok[4];
        Stepper::Axis axis;
        const char *rest;
        if (!takeAxis(a, "jog",
                      "jog step [[custom] <deci-microns>|next] | speed <du/min|0> | fine [on|off|toggle] | z|x +|- [hold|release] | status",
                      axisTok, axis, rest, out, outMax)) {
            return;
        }

        if (!*rest || !strcmp(rest, "status")) {
            snprintf(out, outMax, "ok axis=%s", axisTok);
        } else if (rest[0] == '+' || rest[0] == '-') {
            jogPress(axis, axisTok, rest, out, outMax);
        } else {
            snprintf(out, outMax, "err jog '%s'", rest);
        }
    }
}
