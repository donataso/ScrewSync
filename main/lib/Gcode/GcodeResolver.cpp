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
#include "GcodeParserInternal.hpp"

namespace
{
    using namespace Gcode;

    constexpr uint32_t TABLE_BYTES = (uint32_t)(LABEL_BUCKETS * sizeof(uint32_t));
    constexpr uint32_t TABLES_BYTES = 2 * TABLE_BYTES;

    Node opener(Node closer)
    {
        switch (closer) {
        case Node::Endsub:
            return Node::Sub;
        case Node::Endif:
            return Node::If;
        case Node::Endwhile:
            return Node::While;
        case Node::DoWhile:
            return Node::Do;
        default:
            return Node::Repeat;
        }
    }

    size_t bucketOf(const char *label)
    {
        uint32_t h = 5381;
        for (; *label; label++) {
            h = h * 33 + (uint8_t)*label;
        }
        return h % LABEL_BUCKETS;
    }
}

namespace Gcode
{
    void Emitter::put(const void *data, size_t count)
    {
        uint8_t *p = full_ ? nullptr : ast_.alloc((uint32_t)count);
        if (!p) {
            full_ = true;
            return;
        }
        memcpy(p, data, count);
    }

    void Emitter::patch(uint32_t offset, const void *data, size_t count)
    {
        if (!full_) {
            memcpy(ast_.edit(offset), data, count);
        }
    }

    Resolver::Resolver(Ast &ast) : ast_(ast)
    {
        tables_ = ast.reserveTail(TABLES_BYTES);
        if (tables_) {
            memset(tables_, 0xFF, TABLES_BYTES);
        }
    }

    Resolver::~Resolver()
    {
        if (tables_) {
            ast_.releaseTail(TABLES_BYTES);
        }
    }

    uint32_t Resolver::field(uint32_t node, size_t index) const
    {
        const uint8_t *p = ast_.at(node).fields();
        return loadU32(p + index * sizeof(uint32_t));
    }

    void Resolver::setField(uint32_t node, size_t index, uint32_t value)
    {
        uint8_t *p = ast_.edit(node) + HEAD_SIZE + 2 + ast_.edit(node)[HEAD_SIZE];
        memcpy(p + index * sizeof(uint32_t), &value, sizeof(value));
    }

    Node Resolver::kindOf(uint32_t node) const
    {
        return ast_.at(node).kind;
    }

    bool Resolver::sameLabel(uint32_t a, uint32_t b) const
    {
        return !strcmp(ast_.at(a).label(), ast_.at(b).label());
    }

    bool Resolver::closesDo(const char *label) const
    {
        if (!depth_ || kindOf(stack_[depth_ - 1].node) != Node::Do) {
            return false;
        }
        return !strcmp(ast_.at(stack_[depth_ - 1].node).label(), label);
    }

    const char *Resolver::claimLabel(uint32_t node)
    {
        bool inSub = depth_ && kindOf(stack_[0].node) == Node::Sub;
        uint8_t *slot = tables_ + (inSub ? TABLE_BYTES : 0) + bucketOf(ast_.at(node).label()) * sizeof(uint32_t);
        uint32_t head = loadU32(slot);
        for (uint32_t n = head; n != NO_LINK; n = field(n, 1)) {
            if (sameLabel(n, node)) {
                return "label already used";
            }
        }
        setField(node, 1, head);
        memcpy(slot, &node, sizeof(node));
        return nullptr;
    }

    void Resolver::resolvePending(const Open &open, uint32_t breakTarget, uint32_t continueTarget)
    {
        for (uint32_t n = open.pending; n != NO_LINK;) {
            uint32_t next = field(n, 1);
            setField(n, 0, kindOf(n) == Node::Break ? breakTarget : continueTarget);
            n = next;
        }
    }

    void Resolver::chainReturn(Open &sub, uint32_t node)
    {
        if (sub.lastReturn == NO_LINK) {
            setField(sub.node, 2, node);
        } else {
            setField(sub.lastReturn, 0, node);
        }
        sub.lastReturn = node;
    }

    const char *Resolver::exitLoop(uint32_t node)
    {
        size_t target = depth_;
        for (size_t i = 0; i < depth_; i++) {
            if (!strcmp(ast_.at(stack_[i].node).label(), ast_.at(node).label())) {
                target = i;
            }
        }
        if (target == depth_ || (kindOf(stack_[target].node) != Node::While && kindOf(stack_[target].node) != Node::Do)) {
            return "no matching while or do";
        }
        size_t repeats = 0;
        for (size_t i = target + 1; i < depth_; i++) {
            repeats += kindOf(stack_[i].node) == Node::Repeat;
        }
        uint8_t *p = ast_.edit(node);
        p[HEAD_SIZE + 2 + p[HEAD_SIZE] + 2 * sizeof(uint32_t)] = (uint8_t)repeats;
        setField(node, 1, stack_[target].pending);
        stack_[target].pending = node;
        return nullptr;
    }

    const char *Resolver::add(Node kind, uint32_t node, uint32_t line)
    {
        uint32_t after = ast_.size();
        switch (kind) {
        case Node::Line:
        case Node::Call:
            return nullptr;
        case Node::Sub:
        case Node::If:
        case Node::While:
        case Node::Do:
        case Node::Repeat:
        {
            if (kind == Node::Sub && depth_) {
                return "sub inside a block";
            }
            if (depth_ >= BLOCK_DEPTH) {
                return "blocks too deep";
            }
            if (kind == Node::Sub) {
                if (ast_.findSub(ast_.at(node).label()) != NO_LINK) {
                    return "sub already defined";
                }
                if (ast_.subCount() >= SUB_MAX) {
                    return "too many subs";
                }
                uint8_t *p = ast_.edit(node);
                p[HEAD_SIZE + 2 + p[HEAD_SIZE] + 3 * sizeof(uint32_t)] = (uint8_t)ast_.subCount();
                memset(tables_ + TABLE_BYTES, 0xFF, TABLE_BYTES);
                ast_.addSub(node);
            } else {
                const char *err = claimLabel(node);
                if (err) {
                    return err;
                }
            }
            stack_[depth_++] = {node, line, node, NO_LINK, NO_LINK, false};
            return nullptr;
        }
        case Node::Elseif:
        case Node::Else:
        {
            Open *top = depth_ ? &stack_[depth_ - 1] : nullptr;
            if (!top || kindOf(top->node) != Node::If || !sameLabel(top->node, node) || top->hasElse) {
                return kind == Node::Else ? "unmatched else" : "unmatched elseif";
            }
            setField(top->tail, 0, node);
            top->tail = node;
            top->hasElse = kind == Node::Else;
            return nullptr;
        }
        case Node::Break:
        case Node::Continue:
            return exitLoop(node);
        case Node::Return:
            if (!depth_ || kindOf(stack_[0].node) != Node::Sub) {
                return "return outside a sub";
            }
            if (sameLabel(stack_[0].node, node)) {
                chainReturn(stack_[0], node);
            }
            return nullptr;
        default:
            break;
        }
        if (!depth_ || kindOf(stack_[depth_ - 1].node) != opener(kind) || !sameLabel(stack_[depth_ - 1].node, node)) {
            return "unmatched O-word";
        }
        Open top = stack_[--depth_];
        switch (kind) {
        case Node::Endif:
            setField(top.tail, 0, node);
            break;
        case Node::Endwhile:
            setField(top.node, 0, after);
            setField(node, 0, top.node);
            resolvePending(top, after, top.node);
            break;
        case Node::DoWhile:
            setField(node, 0, top.node + (uint32_t)ast_.at(top.node).size);
            resolvePending(top, after, node);
            break;
        case Node::Endrepeat:
            setField(top.node, 0, after);
            setField(node, 0, top.node + (uint32_t)ast_.at(top.node).size);
            break;
        default:
            chainReturn(top, node);
            setField(top.node, 0, after);
            break;
        }
        return nullptr;
    }

    const char *Resolver::finish(uint32_t &line) const
    {
        if (!depth_) {
            return nullptr;
        }
        line = stack_[depth_ - 1].line;
        return "O-word not closed";
    }
}
