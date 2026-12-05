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
#ifndef MistLatch_h
#define MistLatch_h

// State of the mist output. Estop turns it off and refuses it on.
// No locking: the caller serializes.
class MistLatch
{
public:
    bool on() const
    {
        return on_;
    }

    // False if estop refuses it.
    bool set(bool on)
    {
        if (on && estop_) {
            return false;
        }
        on_ = on;
        return true;
    }

    bool toggle()
    {
        return set(!on_);
    }

    void setEstop(bool estop)
    {
        estop_ = estop;
        on_ = on_ && !estop;
    }

private:
    bool on_ = false;
    bool estop_ = true;
};

#endif
