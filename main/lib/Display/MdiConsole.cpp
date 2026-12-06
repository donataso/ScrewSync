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
#include "MdiConsole.hpp"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{
    void copyTrimmed(const char *text, char *out, size_t outMax)
    {
        while (*text == ' ') {
            text++;
        }
        size_t len = strlen(text);
        while (len && text[len - 1] == ' ') {
            len--;
        }
        len = len < outMax - 1 ? len : outMax - 1;
        memcpy(out, text, len);
        out[len] = '\0';
    }

    bool field(const char *reply, const char *name, uint32_t &value)
    {
        const char *at = strstr(reply, name);
        if (!at) {
            return false;
        }
        value = (uint32_t)strtoul(at + strlen(name), nullptr, 10);
        return true;
    }
}

namespace Display::Detail
{
    void MdiConsole::sent(const char *line, const char *reply)
    {
        Row row = {};
        copyTrimmed(line, row.line, sizeof(row.line));
        if (!row.line[0]) {
            return;
        }
        remember(row.line);
        row.state = State::Failed;
        if (!strncmp(reply, "ok", 2)) {
            field(reply, "steps=", row.steps);
            field(reply, "done=", row.startDone);
            row.state = row.steps ? State::Running : State::Done;
        }
        if (count_ == ROWS) {
            memmove(rows_, rows_ + 1, sizeof(rows_) - sizeof(rows_[0]));
            count_--;
        }
        rows_[count_++] = row;
    }

    void MdiConsole::update(uint32_t completed, bool busy, const char *error)
    {
        for (size_t i = 0; i < count_; i++) {
            Row &row = rows_[i];
            if (row.state != State::Running) {
                continue;
            }
            row.doneSteps = completed > row.startDone ? completed - row.startDone : 0;
            if (row.doneSteps >= row.steps) {
                row.state = State::Done;
            } else if (!busy) {
                row.state = *error ? State::Failed : State::Stopped;
            }
        }
    }

    size_t MdiConsole::count() const
    {
        return count_;
    }

    const MdiConsole::Row &MdiConsole::row(size_t index) const
    {
        return rows_[index];
    }

    void MdiConsole::result(size_t index, char *out, size_t outMax) const
    {
        const Row &r = rows_[index];
        switch (r.state) {
        case State::Running:
            if (r.steps > 1) {
                uint32_t current = r.doneSteps + 1 < r.steps ? r.doneSteps + 1 : r.steps;
                snprintf(out, outMax, "%u/%u", (unsigned)current, (unsigned)r.steps);
            } else {
                snprintf(out, outMax, "run");
            }
            break;
        case State::Done:
            snprintf(out, outMax, "ok");
            break;
        case State::Stopped:
            snprintf(out, outMax, "stop");
            break;
        case State::Failed:
            snprintf(out, outMax, "err");
            break;
        }
    }

    void MdiConsole::remember(const char *line)
    {
        recall_ = historyCount_;
        if (historyCount_ && !strcmp(history_[historyCount_ - 1], line)) {
            return;
        }
        if (historyCount_ == HISTORY_MAX) {
            memmove(history_, history_ + 1, sizeof(history_) - sizeof(history_[0]));
            historyCount_--;
        }
        snprintf(history_[historyCount_++], sizeof(history_[0]), "%s", line);
        recall_ = historyCount_;
    }

    const char *MdiConsole::recalled()
    {
        return recall_ == historyCount_ ? draft_ : history_[recall_];
    }

    const char *MdiConsole::older(const char *current)
    {
        if (recall_ == historyCount_) {
            copyTrimmed(current, draft_, sizeof(draft_));
        }
        if (recall_ > 0) {
            recall_--;
        }
        return recalled();
    }

    const char *MdiConsole::newer(const char *current)
    {
        if (recall_ == historyCount_) {
            copyTrimmed(current, draft_, sizeof(draft_));
        } else {
            recall_++;
        }
        return recalled();
    }

    void MdiConsole::resetRecall()
    {
        recall_ = historyCount_;
        draft_[0] = '\0';
    }
}
