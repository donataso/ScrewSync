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
#include "GcodeProgram.hpp"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace
{
    using namespace Gcode;

    struct Counter : StepSink
    {
        StepSink &sink;
        size_t count = 0;
        bool ended = false;
        explicit Counter(StepSink &s) : sink(s)
        {}
        void emit(const Step &step) override
        {
            count++;
            ended = ended || step.kind == StepKind::End;
            sink.emit(step);
        }
    };

    bool testBit(const uint8_t *bits, size_t index)
    {
        return (bits[index / 8] & (1u << (index % 8))) != 0;
    }

    void setBit(uint8_t *bits, size_t index)
    {
        bits[index / 8] |= (uint8_t)(1u << (index % 8));
    }

    template <size_t N>
    void copyStr(char (&out)[N], const char *s)
    {
        strncpy(out, s, N - 1);
        out[N - 1] = '\0';
    }
}

namespace Gcode
{
    void Program::begin(const Setup &setup, const Ast &ast, int32_t startZDu, int32_t startXDu, const WcsState &wcs)
    {
        setup_ = setup;
        setup_.dialect->begin(interp_, startZDu, startXDu, setup_.unitScaleDu, setup_.diameter);
        interp_.setWcs(wcs);
        interp_.setMistOutput(setup.mistOutput);
        setup_.params->resetCalls();
        depth_ = 0;
        repeatCount_ = 0;
        frames_[0] = {&ast, 0, 0};
        lineNo_ = 0;
        error_ = nullptr;
        errorRoutine_[0] = '\0';
        errorLine_ = 0;
        message_[0] = '\0';
        unknown_ = false;
        jumped_ = false;
        ended_ = false;
        warned_ = 0;
        memset(passed_, 0, sizeof(passed_));
        memset(called_, 0, sizeof(called_));
    }

    Context Program::context()
    {
        Context ctx{setup_.params, setup_.source, interp_.unitScaleDu()};
        ctx.dryRun = setup_.dryRun;
        ctx.interp = &interp_;
        ctx.line = lineNo_;
        return ctx;
    }

    void Program::warn(uint8_t id, const char *text)
    {
        if (warned_ & (1u << id)) {
            return;
        }
        warned_ |= (uint16_t)(1u << id);
        const char *routine = frames_[depth_].ast->name();
        if (*routine) {
            snprintf(warnText_, sizeof(warnText_), "%s line %lu: %s", routine, (unsigned long)lineNo_, text);
        } else {
            snprintf(warnText_, sizeof(warnText_), "line %lu: %s", (unsigned long)lineNo_, text);
        }
        setup_.warnings->warn(id, warnText_);
    }

    bool Program::storeActiveWcs()
    {
        bool known = true;
        setup_.params->setNumbered(ACTIVE_WCS_NUMBER, interp_.wcs().active + 1, known);
        return known;
    }

    Program::Status Program::fail(const char *reason)
    {
        error_ = reason;
        errorLine_ = lineNo_;
        copyStr(errorRoutine_, frames_[depth_].ast->name());
        return Status::Error;
    }

    Program::Status Program::evalReturn(const Stmt &stmt, bool passing)
    {
        const uint8_t *fields = stmt.fields();
        double v = 0;
        bool has = fields[sizeof(uint32_t)] != 0;
        if (has) {
            Context ctx = context();
            ctx.definingSub = passing;
            const uint8_t *arg = fields + sizeof(uint32_t) + 1;
            const char *err = evalOperand(arg, ctx, v);
            if (ctx.unknown) {
                unknown_ = true;
                return Status::End;
            }
            if (err) {
                return fail(err);
            }
        }
        setup_.params->setReturn(v, has);
        return Status::Busy;
    }

    Program::Status Program::leave(const Stmt &stmt)
    {
        Status status = evalReturn(stmt, false);
        if (status != Status::Busy) {
            return status;
        }
        repeatCount_ = frames_[depth_].repeatBase;
        depth_--;
        setup_.params->leave();
        return Status::Busy;
    }

    Program::Status Program::pass(const Stmt &stmt)
    {
        const uint8_t *fields = stmt.fields();
        size_t ordinal = fields[3 * sizeof(uint32_t)];
        if (testBit(called_, ordinal)) {
            return fail("sub reached after its call");
        }
        setBit(passed_, ordinal);
        Frame &f = frames_[depth_];
        for (uint32_t n = loadU32(fields + 2 * sizeof(uint32_t)); n != NO_LINK; n = loadU32(f.ast->at(n).fields())) {
            Stmt ret = f.ast->at(n);
            lineNo_ = ret.line;
            Status status = evalReturn(ret, true);
            if (status != Status::Busy) {
                return status;
            }
        }
        f.pc = loadU32(fields);
        return Status::Busy;
    }

    Program::Status Program::call(const Stmt &stmt)
    {
        const uint8_t *p = stmt.fields();
        size_t argc = *p++;
        bool indirect = *p++ != 0;
        Context ctx = context();
        const char *err = nullptr;
        char indirectLabel[LABEL_MAX + 1];
        const char *label = stmt.label();
        if (indirect) {
            double v = 0;
            err = evalOperand(p, ctx, v);
            if (!err && !integerLabel(v, indirectLabel)) {
                err = "bad label";
            }
            label = indirectLabel;
        }
        for (size_t i = 0; i < argc && !err; i++) {
            err = evalOperand(p, ctx, args_[i]);
        }
        if (ctx.unknown) {
            unknown_ = true;
            return Status::End;
        }
        if (err) {
            return fail(err);
        }
        if (depth_ >= CALL_DEPTH) {
            return fail("calls too deep");
        }
        const Ast *main = frames_[0].ast;
        const Ast *ast = frames_[depth_].ast;
        uint32_t sub = ast == main ? NO_LINK : ast->findSub(label);
        uint32_t mainSub = main->findSub(label);
        size_t ordinal = mainSub == NO_LINK ? 0 : main->at(mainSub).fields()[3 * sizeof(uint32_t)];
        bool mainCalled = mainSub != NO_LINK && testBit(called_, ordinal);
        if (sub == NO_LINK && mainSub != NO_LINK && testBit(passed_, ordinal)) {
            ast = main;
            sub = mainSub;
        }
        if (sub == NO_LINK && !mainCalled) {
            const char *error = nullptr;
            ast = setup_.routines ? setup_.routines->find(label, error) : nullptr;
            if (!ast && error) {
                return fail(error);
            }
            if (ast) {
                sub = ast->findSub(label);
                if (sub == NO_LINK) {
                    return fail("routine has no sub");
                }
            }
        }
        if (sub == NO_LINK && mainSub != NO_LINK && (!setup_.dryRun || setup_.routines)) {
            ast = main;
            sub = mainSub;
            setBit(called_, ordinal);
        }
        if (sub == NO_LINK) {
            if (setup_.dryRun) {
                unknown_ = true;
                return Status::End;
            }
            return fail("unknown routine");
        }
        if (!setup_.params->enter(args_, argc)) {
            return fail("calls too deep");
        }
        frames_[++depth_] = {ast, sub + (uint32_t)ast->at(sub).size, (uint32_t)repeatCount_};
        return Status::Busy;
    }

    Program::Status Program::flow(const Stmt &stmt, uint32_t after)
    {
        Frame &f = frames_[depth_];
        const uint8_t *fields = stmt.fields();
        bool jumped = jumped_;
        jumped_ = false;
        switch (stmt.kind) {
        case Node::Sub:
            return pass(stmt);
        case Node::Endsub:
        case Node::Return:
            return leave(stmt);
        case Node::Call:
            return call(stmt);
        case Node::Endif:
        case Node::Do:
            return Status::Busy;
        case Node::Else:
            f.pc = jumped ? after : loadU32(fields);
            return Status::Busy;
        case Node::Endwhile:
            f.pc = loadU32(fields);
            return Status::Busy;
        case Node::Break:
        case Node::Continue:
            repeatCount_ -= fields[2 * sizeof(uint32_t)];
            f.pc = loadU32(fields);
            return Status::Busy;
        case Node::Endrepeat:
            if (--repeats_[repeatCount_ - 1] > 0) {
                f.pc = loadU32(fields);
            } else {
                repeatCount_--;
            }
            return Status::Busy;
        default:
            break;
        }
        bool labeled = stmt.kind == Node::If || stmt.kind == Node::While || stmt.kind == Node::Repeat;
        const uint8_t *arg = fields + (labeled ? 2 : 1) * sizeof(uint32_t);
        double v = 0;
        Context ctx = context();
        const char *err = evalOperand(arg, ctx, v);
        if (ctx.unknown) {
            unknown_ = true;
            return Status::End;
        }
        if (err) {
            return fail(err);
        }
        uint32_t target = loadU32(fields);
        switch (stmt.kind) {
        case Node::If:
            f.pc = v != 0 ? after : target;
            jumped_ = v == 0;
            break;
        case Node::Elseif:
            f.pc = jumped && v != 0 ? after : target;
            jumped_ = jumped && v == 0;
            break;
        case Node::While:
            f.pc = v != 0 ? after : target;
            break;
        case Node::DoWhile:
            f.pc = v != 0 ? target : after;
            break;
        default:
        {
            double count = nearbyint(v);
            if (count <= 0) {
                f.pc = target;
                break;
            }
            if (repeatCount_ >= REPEAT_MAX) {
                return fail("blocks too deep");
            }
            repeats_[repeatCount_++] = count > 1e9 ? 1000000000 : (int32_t)count;
            break;
        }
        }
        return Status::Busy;
    }

    Program::Status Program::line(const Stmt &stmt, StepSink &sink)
    {
        Context ctx = context();
        const char *err = evalLine(stmt, ctx, values_);
        if (ctx.unknown) {
            unknown_ = true;
            return Status::End;
        }
        if (err) {
            return fail(err);
        }
        Counter counter(sink);
        uint8_t activeBefore = interp_.wcs().active;
        err = applyOffsetAssigns(values_, ctx, counter, stmt.line);
        if (!err) {
            err = applyAssigns(values_, ctx);
        }
        if (err) {
            return fail(err);
        }
        if (values_.comment == Comment::Msg) {
            copyStr(message_, values_.message());
        } else if (values_.comment != Comment::None && !setup_.dryRun) {
            bool shown;
            err = expandComment(values_, ctx, printText_, sizeof(printText_), shown);
            if (err) {
                return fail(err);
            }
            if (values_.comment == Comment::Abort) {
                copyStr(errorText_, printText_);
                error_ = errorText_;
                errorLine_ = 0;
                errorRoutine_[0] = '\0';
                return Status::Error;
            }
            if (shown && setup_.printer) {
                setup_.printer->print(printKind(values_.comment), printText_);
            }
        } else if (values_.comment == Comment::Abort) {
            unknown_ = true;
            return Status::End;
        }
        if (values_.words.count) {
            err = setup_.dialect->translate(values_.words);
            if (!err) {
                err = interp_.line(values_.words, stmt.line, counter, setup_.warnings && !setup_.dryRun ? this : nullptr);
            }
            if (err) {
                return fail(err);
            }
        }
        if (interp_.wcs().active != activeBefore || counter.ended) {
            ctx.unknown = ctx.unknown || !storeActiveWcs();
        }
        if (ctx.unknown) {
            unknown_ = true;
            return Status::End;
        }
        ended_ = counter.ended;
        return counter.count ? Status::Steps : Status::Busy;
    }

    Program::Status Program::next(StepSink &sink, uint32_t maxLines)
    {
        for (uint32_t n = 0; n < maxLines; n++) {
            if (ended_) {
                return Status::End;
            }
            Frame &f = frames_[depth_];
            if (f.pc >= f.ast->size()) {
                if (f.ast->endRequired() && !f.ast->percentEnd()) {
                    lineNo_ = 0;
                    return fail("program end missing");
                }
                if (depth_ == 0 && setup_.dialect->endsAtEof()) {
                    Counter counter(sink);
                    const char *err = interp_.programEnd(lineNo_, counter);
                    if (err) {
                        return fail(err);
                    }
                    ended_ = true;
                    if (!storeActiveWcs()) {
                        unknown_ = true;
                    }
                    return Status::Steps;
                }
                return Status::End;
            }
            Stmt stmt = f.ast->at(f.pc);
            uint32_t after = f.pc + (uint32_t)stmt.size;
            f.pc = after;
            lineNo_ = stmt.line;
            Status status = stmt.kind == Node::Line ? line(stmt, sink) : flow(stmt, after);
            if (status != Status::Busy) {
                return status;
            }
        }
        return Status::Busy;
    }

    void Program::probeDone(int32_t zDu, int32_t xDu, int32_t tripZDu, int32_t tripXDu, bool found, int32_t motorDu)
    {
        interp_.setPosition(zDu, xDu);
        double scale = interp_.unitScaleDu();
        setup_.params->setProbe(tripZDu / scale, tripXDu / scale, found, motorDu / scale);
    }
}
