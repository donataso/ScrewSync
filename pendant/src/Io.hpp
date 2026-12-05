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
#ifndef Io_h
#define Io_h

#include "PendantLink.hpp"

namespace Io
{
    const PendantLink::Layout &layout();

    bool begin();
    // Call at a fixed period: buttons are debounced over calls.
    void sample(PendantLink::Inputs &inputs);
    void setOutputs(const PendantLink::Outputs &outputs);
    void ledsOff();
}

#endif
