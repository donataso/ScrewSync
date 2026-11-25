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
#ifndef GcodeAst_h
#define GcodeAst_h

#include "GcodeParams.hpp"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// A parsed program: statements in one arena, in text order, linked by byte
// offsets. Strings are inside the nodes, so the text is not needed after
// the parse. No Zephyr dependency; no heap.
//
// Statement: kind u8, size u16, line u32, body.
//   Line:      count u8, comment u8, items, comment text.
//              Item: operand, the tag has the letter (0-25), or 31 and two
//              operands (target, value) for an assignment.
//              Comment text: MSG: len u8, text, NUL | PRINT, DEBUG, LOG, ABORT: pieces.
//   O-words:   label (len u8, text, NUL), then
//              Sub u32 exit, u32 next sub, u32 first return, u8 number |
//              Endsub, Return u32 next return, has value u8, operand |
//              Call count u8, indirect u8, label operand if indirect, operands |
//              If u32 next branch, u32 next label, operand |
//              Elseif u32 next branch, operand | Else u32 next branch |
//              While u32 exit, u32 next label, operand | Endwhile u32 while |
//              Do u32 unused, u32 next label |
//              DoWhile u32 first body statement, operand |
//              Repeat u32 exit, u32 next label, operand |
//              Endrepeat u32 first body statement |
//              Break, Continue u32 target, u32 next pending, u8 repeats to drop.
// Operand: tag u8 (kind in the top 3 bits), then the payload of the kind.
// Code: the instructions of a postfix expression.
namespace Gcode
{
    constexpr uint32_t NO_LINK = 0xFFFFFFFFu;
    constexpr size_t BLOCK_DEPTH = 16;
    constexpr size_t SUB_MAX = 128;
    constexpr size_t LABEL_BUCKETS = 64;
    constexpr size_t EXPR_DEPTH = 16;
    constexpr size_t EXPR_STACK = 32;
    constexpr size_t HEAD_SIZE = 7;
    constexpr uint8_t ASSIGN_TAG = 31;

    enum class Node : uint8_t
    {
        Line = 1,
        Sub,
        Endsub,
        Call,
        If,
        Else,
        Endif,
        While,
        Endwhile,
        Repeat,
        Endrepeat,
        Elseif,
        Do,
        DoWhile,
        Break,
        Continue,
        Return,
    };

    enum class Comment : uint8_t
    {
        None,
        Msg,
        Abort,
        Print,
        Debug,
        Log,
    };

    namespace Code
    {
        // Operand kinds and instructions that push a value.
        constexpr uint8_t PUSH_I8 = 0;     // i8
        constexpr uint8_t PUSH_I16 = 1;    // i16
        constexpr uint8_t PUSH_SCALED = 2; // i32 mantissa, u8 decimals
        constexpr uint8_t PUSH_DOUBLE = 3; // f64
        constexpr uint8_t PUSH_NUM = 4;    // i16: value of #n
        constexpr uint8_t PUSH_NAME = 5;   // len u8, text, NUL: value of #<name>
        constexpr uint8_t BLOCK = 6;       // operand only: len u16, instructions
        constexpr uint8_t PUSH_EXISTS = 7; // len u8, text, NUL: 1 if #<name> is set

        constexpr uint8_t NEG = 8;
        constexpr uint8_t PARAM = 9; // value of #[top]
        constexpr uint8_t ATAN = 10;
        constexpr uint8_t ABS = 11;
        constexpr uint8_t ACOS = 12;
        constexpr uint8_t ASIN = 13;
        constexpr uint8_t COS = 14;
        constexpr uint8_t SIN = 15;
        constexpr uint8_t TAN = 16;
        constexpr uint8_t EXP = 17;
        constexpr uint8_t FIX = 18;
        constexpr uint8_t FUP = 19;
        constexpr uint8_t ROUND = 20;
        constexpr uint8_t LN = 21;
        constexpr uint8_t SQRT = 22;

        constexpr uint8_t POW = 32;
        constexpr uint8_t MUL = 33;
        constexpr uint8_t DIV = 34;
        constexpr uint8_t MOD = 35;
        constexpr uint8_t ADD = 36;
        constexpr uint8_t SUB = 37;
        constexpr uint8_t EQ = 38;
        constexpr uint8_t NE = 39;
        constexpr uint8_t GT = 40;
        constexpr uint8_t GE = 41;
        constexpr uint8_t LT = 42;
        constexpr uint8_t LE = 43;
        constexpr uint8_t AND = 44;
        constexpr uint8_t OR = 45;
        constexpr uint8_t XOR = 46;
        constexpr uint8_t BIN_FIRST = 32;
        constexpr uint8_t BIN_LAST = 46;
    }

    // The text of a PRINT, DEBUG, LOG or ABORT comment: pieces up to END.
    namespace Piece
    {
        constexpr uint8_t END = 0;
        constexpr uint8_t TEXT = 1;   // len u8, text
        constexpr uint8_t NUMBER = 2; // u32 number of #n
        constexpr uint8_t NAME = 3;   // len u8, text, NUL: #<name>
        constexpr uint8_t FORMAT = 4; // u8 decimals of the numbers after it
    }

    inline uint16_t loadU16(const uint8_t *p)
    {
        uint16_t v;
        memcpy(&v, p, sizeof(v));
        return v;
    }

    inline int32_t loadI8(const uint8_t *p)
    {
        return p[0] < 128 ? p[0] : p[0] - 256;
    }

    inline uint32_t loadU32(const uint8_t *p)
    {
        uint32_t v;
        memcpy(&v, p, sizeof(v));
        return v;
    }

    // After the operand at p.
    inline const uint8_t *skipOperand(const uint8_t *p)
    {
        uint8_t kind = *p++ >> 5;
        switch (kind) {
        case Code::PUSH_I8:
            return p + 1;
        case Code::PUSH_I16:
        case Code::PUSH_NUM:
            return p + 2;
        case Code::PUSH_SCALED:
            return p + 5;
        case Code::PUSH_DOUBLE:
            return p + 8;
        case Code::BLOCK:
            return p + 2 + loadU16(p);
        default:
            return p + 2 + p[0];
        }
    }

    struct Stmt
    {
        Node kind;
        uint32_t size;
        uint32_t line;
        const uint8_t *body;

        const char *label() const
        {
            return (const char *)body + 1;
        }
        // O-words: after the label.
        const uint8_t *fields() const
        {
            return body + 2 + body[0];
        }
    };

    class Ast
    {
    public:
        void init(uint8_t *mem, uint32_t cap);
        void clear();

        const char *name() const
        {
            return name_;
        }
        void setName(const char *name);

        uint32_t size() const
        {
            return size_;
        }
        Stmt at(uint32_t offset) const;
        // The first sub of that name; NO_LINK if none.
        uint32_t findSub(const char *label) const;

        uint8_t *alloc(uint32_t count);
        uint8_t *edit(uint32_t offset)
        {
            return mem_ + offset;
        }
        void truncate(uint32_t size)
        {
            size_ = size;
        }
        void addSub(uint32_t offset);
        uint32_t subCount() const
        {
            return subCount_;
        }

        // Memory for the parse only, from the end of the arena.
        uint8_t *reserveTail(uint32_t count);
        void releaseTail(uint32_t count);

        // A program needs M2, M30 or a closing % to end.
        bool endRequired() const
        {
            return endRequired_;
        }
        bool percentEnd() const
        {
            return percentEnd_;
        }
        void setEnd(bool required, bool percent)
        {
            endRequired_ = required;
            percentEnd_ = percent;
        }

    private:
        uint8_t *mem_ = nullptr;
        uint32_t cap_ = 0;
        uint32_t size_ = 0;
        uint32_t firstSub_ = NO_LINK;
        uint32_t lastSub_ = NO_LINK;
        uint32_t subCount_ = 0;
        bool endRequired_ = false;
        bool percentEnd_ = false;
        char name_[LABEL_MAX + 1] = "";
    };
}

#endif
