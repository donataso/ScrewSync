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
#include <string.h>

namespace
{
    using namespace Gcode;

    struct Counter : StepSink
    {
        StepSink &sink;
        size_t count = 0;
        explicit Counter(StepSink &s) : sink(s)
        {}
        void emit(const Step &step) override
        {
            count++;
            sink.emit(step);
        }
    };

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
        setup_.dialect->begin(interp_, startZDu, startXDu);
        interp_.setWcs(wcs);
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
    }

    Context Program::context() const
    {
        Context ctx{setup_.params, setup_.source, interp_.unitScaleDu()};
        ctx.dryRun = setup_.dryRun;
        return ctx;
    }

    Program::Status Program::fail(const char *reason)
    {
        error_ = reason;
        errorLine_ = lineNo_;
        copyStr(errorRoutine_, frames_[depth_].ast->name());
        return Status::Error;
    }

    Program::Status Program::call(const Stmt &stmt)
    {
        const uint8_t *p = stmt.fields();
        size_t argc = *p++;
        Context ctx = context();
        const char *err = nullptr;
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
        const char *label = stmt.label();
        const Ast *ast = frames_[depth_].ast;
        uint32_t sub = ast->findSub(label);
        if (sub == NO_LINK && depth_) {
            ast = frames_[0].ast;
            sub = ast->findSub(label);
        }
        if (sub == NO_LINK) {
            if (setup_.dryRun) {
                unknown_ = true;
                return Status::End;
            }
            const char *error = nullptr;
            ast = setup_.routines ? setup_.routines->find(label, error) : nullptr;
            if (!ast) {
                return fail(error ? error : "unknown routine");
            }
            sub = ast->findSub(label);
            if (sub == NO_LINK) {
                return fail("routine has no sub");
            }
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
        switch (stmt.kind) {
        case Node::Sub:
        case Node::Else:
        case Node::Endwhile:
            f.pc = loadU32(fields);
            return Status::Busy;
        case Node::Endsub:
            repeatCount_ = f.repeatBase;
            depth_--;
            setup_.params->leave();
            return Status::Busy;
        case Node::Call:
            return call(stmt);
        case Node::Endif:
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
        const uint8_t *arg = fields + sizeof(uint32_t);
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
        bool enter = v != 0;
        if (stmt.kind == Node::Repeat) {
            double count = round(v);
            enter = count > 0;
            if (enter) {
                if (repeatCount_ >= REPEAT_MAX) {
                    return fail("blocks too deep");
                }
                repeats_[repeatCount_++] = count > 1e9 ? 1000000000 : (int32_t)count;
            }
        }
        f.pc = enter ? after : loadU32(fields);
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
        if (values_.comment == Comment::Abort) {
            if (setup_.dryRun) {
                unknown_ = true;
                return Status::End;
            }
            copyStr(errorText_, values_.message());
            error_ = errorText_;
            errorLine_ = 0;
            errorRoutine_[0] = '\0';
            return Status::Error;
        }
        if (values_.comment == Comment::Msg) {
            copyStr(message_, values_.message());
        }
        if (values_.comment == Comment::Print && setup_.printer && !setup_.dryRun) {
            const char *printErr = formatPrint(values_.commentData, ctx, printText_, sizeof(printText_));
            if (printErr) {
                return fail(printErr);
            }
            setup_.printer->print(printText_);
        }
        Counter counter(sink);
        if (values_.words.count) {
            err = setup_.dialect->translate(values_.words);
            if (!err) {
                err = interp_.line(values_.words, stmt.line, counter);
            }
            if (err) {
                return fail(err);
            }
        }
        err = applyAssigns(values_, *setup_.params, setup_.source);
        if (err) {
            return fail(err);
        }
        return counter.count ? Status::Steps : Status::Busy;
    }

    Program::Status Program::next(StepSink &sink, uint32_t maxLines)
    {
        for (uint32_t n = 0; n < maxLines; n++) {
            Frame &f = frames_[depth_];
            if (f.pc >= f.ast->size()) {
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
