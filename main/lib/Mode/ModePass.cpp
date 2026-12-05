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
#include "ModePass.hpp"
#include "Settings.hpp"

namespace
{
    using namespace Mode::Detail;

    enum class Phase : uint8_t
    {
        Return,  // main to just short of start
        Settle,  // main onto start in the cut direction
        Plunge,  // aux to pass depth
        Cut,
        Retract,
        Home,    // aux back to the engage point
    };

    void enter(PassJob &j, Phase phase)
    {
        j.phase = (uint8_t)phase;
        j.entered = false;
    }

    PassPlan plan(const PassJob &j)
    {
        return {j.levels, j.finishLevels, j.starts, j.depthProfile,
                j.depthDu, j.finishDu, j.lengthDu, j.endReductionDu, j.flank, j.flankTan};
    }

    int64_t passAux(const PassJob &j)
    {
        return j.auxStart + j.auxSign * duToSteps(j.aux, passDepthDu(plan(j), j.cursor.level));
    }

    int64_t flankOffset(PassJob &j, int32_t level)
    {
        if (j.offsetLevel != level) {
            j.offsetSteps = j.cutDirection * duToSteps(j.main, passFlankOffsetDu(plan(j), level));
            j.offsetLevel = level;
        }
        return j.offsetSteps;
    }

    int64_t levelStart(PassJob &j, int32_t level)
    {
        return level > passTotalLevels(plan(j)) ? j.mainStart : j.mainStart + flankOffset(j, level);
    }

    int32_t nextLevel(const PassJob &j)
    {
        return passNextLevel(plan(j), j.cursor);
    }

    int64_t passEnd(const PassJob &j)
    {
        return j.mainStart + j.cutDirection * duToSteps(j.main, passLengthDu(plan(j), j.cursor.level));
    }

    // Aux (X) offset from the taper at a main (Z) position; a growing diameter is +X.
    int64_t taperOffset(const PassJob &j, int64_t mainPos)
    {
        if (j.taper == 0) {
            return 0;
        }
        double towardChuckDu = -stepsToDu(j.main, mainPos - j.mainStart);
        return duToSteps(j.aux, towardChuckDu * (double)j.taper / 2);
    }

    const int32_t *levelPitchDu(const PassJob &j)
    {
        return passUsesFinishFeed(j.finishPitchDu != nullptr, j.cursor.level, j.levels) ? j.finishPitchDu : j.pitchDu;
    }

    // True once the cut reached the pass end.
    bool cut(PassJob &j, int64_t spindlePos)
    {
        int64_t end = passEnd(j);
        int64_t start = levelStart(j, j.cursor.level);
        switch (j.feed) {
        case PassFeed::Spindle:
            if (!j.entered) {
                j.spindleFeed.begin(j.main, start, end, spindlePos);
            }
            return j.spindleFeed.tick(spindlePos, overridden(*levelPitchDu(j)));
        case PassFeed::Phased:
        {
            if (!j.entered) {
                int32_t dupr = spindleSign() * signedDu(*levelPitchDu(j), j.reverse);
                j.link = {j.main, dupr, j.starts, 0, start};
                int64_t startOffset = (int64_t)j.cursor.startIndex * countsPerRev() / j.starts;
                j.entry.begin(helixPhase(j.link, j.mainStart, spindlePos) + spindleSign() * startOffset, spindleSign());
                j.plunged = false;
            }
            bool onHelix = j.entry.joined(j.link, spindlePos);
            int64_t target = onHelix ? j.link.target(spindlePos) : j.entry.target(j.link, spindlePos);
            if ((target - start) * j.cutDirection < 0) {
                target = start;
            } else if ((target - end) * j.cutDirection > 0) {
                target = end;
            }
            Stepper::moveTo(j.main, target, rapidSpeed(j.main));
            // Joining past the end cuts nothing: the aux stays out.
            j.plunged = j.plunged || (onHelix && target != end);
            int64_t aux = passAux(j) + taperOffset(j, Stepper::position(j.main));
            if (j.plunged) {
                Stepper::moveTo(j.aux, aux, rapidSpeed(j.aux));
            }
            return target == end && Stepper::arrived(j.main) && Stepper::position(j.main) == end &&
                   (!j.plunged || (Stepper::arrived(j.aux) && Stepper::position(j.aux) == aux));
        }
        case PassFeed::Timed:
            if (*j.speedDuPerMin == 0) {
                Stepper::stop(j.main);
                return false;
            }
            return moveAndWait(j.main, end, duPerMinToStepsPerSec(j.main, overridden(*j.speedDuPerMin)));
        }
        return false;
    }

    bool advance(PassJob &j)
    {
        return passAdvance(plan(j), j.cursor);
    }
}

namespace Mode::Detail
{
    const char *passBegin(PassJob &j, int64_t spindlePos)
    {
        const char *refusal = claim(j.main);
        if (!refusal) {
            refusal = claim(j.aux);
        }
        if (refusal) {
            return refusal;
        }
        j.cutDirection = feedDirection(signedDu(1, j.reverse));
        j.mainStart = Stepper::position(j.main);
        j.auxStart = Stepper::position(j.aux);
        j.cursor = {0, 0, 0};
        j.offsetLevel = -1;
        enter(j, Phase::Return);
        return nullptr;
    }

    void passTick(PassJob &j, int64_t spindlePos)
    {
        switch ((Phase)j.phase) {
        case Phase::Return:
            if (moveAndWait(j.main, levelStart(j, nextLevel(j)) - j.cutDirection)) {
                enter(j, Phase::Settle);
            }
            return;
        case Phase::Settle:
            if (moveAndWait(j.main, levelStart(j, nextLevel(j)))) {
                if (!advance(j)) {
                    enter(j, Phase::Home);
                } else {
                    enter(j, j.feed == PassFeed::Phased ? Phase::Cut : Phase::Plunge);
                }
            }
            return;
        case Phase::Plunge:
            if (moveAndWait(j.aux, passAux(j))) {
                enter(j, Phase::Cut);
            }
            return;
        case Phase::Cut:
        {
            bool done = cut(j, spindlePos);
            j.entered = true;
            if (done) {
                enter(j, Phase::Retract);
            }
            return;
        }
        case Phase::Retract:
        {
            if (!j.entered) {
                int64_t safe = duToSteps(j.aux, Settings::g_active.safeDistanceDu);
                int64_t from = j.retractToStart ? j.auxStart + taperOffset(j, passEnd(j)) : passAux(j);
                j.retractAux = from - j.auxSign * safe;
                j.entered = true;
            }
            if (moveAndWait(j.aux, j.retractAux)) {
                enter(j, Phase::Return);
            }
            return;
        }
        case Phase::Home:
            if (moveAndWait(j.aux, j.auxStart)) {
                finish();
            }
            return;
        }
    }

    void passSkip(PassJob &j)
    {
        passSkipLevel(plan(j), j.cursor);
    }

    void passProgress(const PassJob &j, Progress &out)
    {
        static const char *const NAMES[] = {"return", "return", "plunge", "cut", "retract", "home"};
        out.phase = j.cursor.level == 0 ? "position" : NAMES[j.phase];
        out.passes = passCount(plan(j));
        out.pass = passNumber(plan(j), j.cursor);
    }
}
