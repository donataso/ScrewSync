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
#include "GcodeAst.hpp"

namespace
{
    uint32_t nextSub(const Gcode::Stmt &sub)
    {
        return Gcode::loadU32(sub.fields() + sizeof(uint32_t));
    }
}

namespace Gcode
{
    void Ast::init(uint8_t *mem, uint32_t cap)
    {
        mem_ = mem;
        cap_ = cap;
        clear();
    }

    void Ast::clear()
    {
        size_ = 0;
        firstSub_ = NO_LINK;
        lastSub_ = NO_LINK;
        subCount_ = 0;
        endRequired_ = false;
        percentEnd_ = false;
        name_[0] = '\0';
    }

    void Ast::setName(const char *name)
    {
        strncpy(name_, name, LABEL_MAX);
        name_[LABEL_MAX] = '\0';
    }

    Stmt Ast::at(uint32_t offset) const
    {
        const uint8_t *p = mem_ + offset;
        return {(Node)p[0], loadU16(p + 1), loadU32(p + 3), p + HEAD_SIZE};
    }

    uint8_t *Ast::alloc(uint32_t count)
    {
        if (count > cap_ - size_) {
            return nullptr;
        }
        uint8_t *p = mem_ + size_;
        size_ += count;
        return p;
    }

    uint8_t *Ast::reserveTail(uint32_t count)
    {
        if (count > cap_ - size_) {
            return nullptr;
        }
        cap_ -= count;
        return mem_ + cap_;
    }

    void Ast::releaseTail(uint32_t count)
    {
        cap_ += count;
    }

    uint32_t Ast::findSub(const char *label) const
    {
        for (uint32_t off = firstSub_; off != NO_LINK; off = nextSub(at(off))) {
            if (!strcmp(at(off).label(), label)) {
                return off;
            }
        }
        return NO_LINK;
    }

    void Ast::addSub(uint32_t offset)
    {
        if (lastSub_ == NO_LINK) {
            firstSub_ = offset;
        } else {
            memcpy(mem_ + lastSub_ + HEAD_SIZE + 2 + mem_[lastSub_ + HEAD_SIZE] + sizeof(uint32_t), &offset, sizeof(offset));
        }
        lastSub_ = offset;
        subCount_++;
    }
}
