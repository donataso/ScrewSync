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
#ifndef GcodeParserInternal_h
#define GcodeParserInternal_h

#include "GcodeAst.hpp"

namespace Gcode
{
    // Appends to the arena; after the arena is full every write is ignored.
    class Emitter
    {
    public:
        explicit Emitter(Ast &ast) : ast_(ast)
        {}

        bool full() const
        {
            return full_;
        }
        uint32_t pos() const
        {
            return ast_.size();
        }
        uint8_t *at(uint32_t offset)
        {
            return ast_.edit(offset);
        }
        void truncate(uint32_t size)
        {
            ast_.truncate(size);
        }
        void put(const void *data, size_t count);
        void put8(uint8_t v)
        {
            put(&v, sizeof(v));
        }
        void put16(uint16_t v)
        {
            put(&v, sizeof(v));
        }
        void put32(uint32_t v)
        {
            put(&v, sizeof(v));
        }
        void patch(uint32_t offset, const void *data, size_t count);

    private:
        Ast &ast_;
        bool full_ = false;
    };

    constexpr const char *TOO_COMPLEX = "program too complex";

    const char *compileOperand(Emitter &e, const char *&p, uint8_t letter);
    const char *compileTarget(Emitter &e, const char *&p);

    class Resolver
    {
    public:
        explicit Resolver(Ast &ast);
        ~Resolver();
        Resolver(const Resolver &) = delete;
        Resolver &operator=(const Resolver &) = delete;

        bool ok() const
        {
            return tables_ != nullptr;
        }
        const char *add(Node kind, uint32_t node, uint32_t line);
        const char *finish(uint32_t &line) const;
        // A while with this label ends the innermost block, a do.
        bool closesDo(const char *label) const;
        size_t depth() const
        {
            return depth_;
        }

    private:
        struct Open
        {
            uint32_t node;
            uint32_t line;
            uint32_t tail;
            uint32_t pending;
            uint32_t lastReturn;
            bool hasElse;
        };

        uint32_t field(uint32_t node, size_t index) const;
        void setField(uint32_t node, size_t index, uint32_t value);
        Node kindOf(uint32_t node) const;
        bool sameLabel(uint32_t a, uint32_t b) const;
        const char *claimLabel(uint32_t node);
        void resolvePending(const Open &open, uint32_t breakTarget, uint32_t continueTarget);
        void chainReturn(Open &sub, uint32_t node);
        const char *exitLoop(uint32_t node);

        Ast &ast_;
        uint8_t *tables_;
        Open stack_[BLOCK_DEPTH];
        size_t depth_ = 0;
    };
}

#endif
