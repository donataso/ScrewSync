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

    Node opener(Node closer)
    {
        switch (closer) {
        case Node::Endsub:
            return Node::Sub;
        case Node::Endif:
            return Node::If;
        case Node::Endwhile:
            return Node::While;
        default:
            return Node::Repeat;
        }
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

    void Resolver::patch(uint32_t node, uint32_t target)
    {
        uint8_t *p = ast_.edit(node);
        memcpy(p + HEAD_SIZE + 2 + p[HEAD_SIZE], &target, sizeof(target));
    }

    bool Resolver::sameLabel(uint32_t a, uint32_t b) const
    {
        return !strcmp(ast_.at(a).label(), ast_.at(b).label());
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
        case Node::Repeat:
            if (kind == Node::Sub && depth_) {
                return "sub inside a block";
            }
            if (depth_ >= BLOCK_DEPTH) {
                return "blocks too deep";
            }
            stack_[depth_++] = {node, NO_LINK, line};
            if (kind == Node::Sub) {
                ast_.addSub(node);
            }
            return nullptr;
        case Node::Else:
        {
            Open *top = depth_ ? &stack_[depth_ - 1] : nullptr;
            if (!top || ast_.at(top->node).kind != Node::If || !sameLabel(top->node, node) || top->elseNode != NO_LINK) {
                return "unmatched else";
            }
            top->elseNode = node;
            patch(top->node, after);
            return nullptr;
        }
        default:
            break;
        }
        if (!depth_ || ast_.at(stack_[depth_ - 1].node).kind != opener(kind) || !sameLabel(stack_[depth_ - 1].node, node)) {
            return "unmatched O-word";
        }
        Open top = stack_[--depth_];
        switch (kind) {
        case Node::Endif:
            patch(top.elseNode != NO_LINK ? top.elseNode : top.node, after);
            break;
        case Node::Endwhile:
            patch(top.node, after);
            patch(node, top.node);
            break;
        case Node::Endrepeat:
            patch(top.node, after);
            patch(node, top.node + (uint32_t)ast_.at(top.node).size);
            break;
        default:
            patch(top.node, after);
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
