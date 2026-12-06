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
#ifndef MdiConsole_h
#define MdiConsole_h

#include <stddef.h>
#include <stdint.h>

namespace Display::Detail
{
    // The display's MDI console: the log of the sent lines and the line history.
    class MdiConsole
    {
    public:
        // The input line's size, mdiLine in displays/nextion/5in/pages/mdi.page.toml.
        static constexpr size_t INPUT_MAX = 40;
        static constexpr size_t ROWS = 8;
        static constexpr size_t HISTORY_MAX = 32;
        static constexpr size_t RESULT_MAX = 8;

        enum class State : uint8_t
        {
            Running,
            Done,
            Stopped,
            Failed,
        };

        struct Row
        {
            char line[INPUT_MAX + 1];
            State state;
            uint32_t startDone; // completed MDI steps when the line was queued
            uint32_t steps;
            uint32_t doneSteps;
        };

        // A sent line and the dispatcher's reply to it.
        void sent(const char *line, const char *reply);
        // Follows the MDI queue: completed steps, whether the machine is busy, the last job error.
        void update(uint32_t completed, bool busy, const char *error);

        // Rows shown, oldest first.
        size_t count() const;
        const Row &row(size_t index) const;
        void result(size_t index, char *out, size_t outMax) const;

        // Line history, as a shell: the text to show after one step. current is the text now.
        const char *older(const char *current);
        const char *newer(const char *current);
        void resetRecall();

    private:
        void remember(const char *line);
        const char *recalled();

        Row rows_[ROWS] = {};
        size_t count_ = 0;
        char history_[HISTORY_MAX][INPUT_MAX + 1] = {};
        size_t historyCount_ = 0;
        size_t recall_ = 0;
        char draft_[INPUT_MAX + 1] = {};
    };
}

#endif
