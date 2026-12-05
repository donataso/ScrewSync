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
#include "GcodeMdi.hpp"
#include "GcodeEval.hpp"
#include "GcodeParser.hpp"
#include <string.h>

namespace
{
    using namespace Gcode;

    struct Buffer : StepSink
    {
        Step steps[Mdi::MAX_LINE_STEPS];
        size_t count = 0;
        void emit(const Step &step) override
        {
            if (count < Mdi::MAX_LINE_STEPS) {
                steps[count++] = step;
            }
        }
    };

    struct Warnings : WarnSink
    {
        static constexpr size_t MAX = 12;
        uint8_t id[MAX];
        const char *text[MAX];
        size_t count = 0;
        void warn(uint8_t code, const char *line) override
        {
            if (count < MAX) {
                id[count] = code;
                text[count++] = line;
            }
        }
    };

    bool givesG(const Words &words, double a, double b)
    {
        for (size_t i = 0; i < words.count; i++) {
            if (words.words[i].letter == 'G' && (words.words[i].value == a || words.words[i].value == b)) {
                return true;
            }
        }
        return false;
    }

    constexpr size_t LINE_ARENA = 2048;

    uint8_t g_lineMem[LINE_ARENA];
    Ast g_lineAst;
    LineValues g_values;

    bool isProgramFlow(StepKind kind)
    {
        return kind == StepKind::Pause || kind == StepKind::OptionalPause || kind == StepKind::End;
    }
}

namespace Gcode
{
    bool isMdiLine(const char *text)
    {
        if (text[0] == '#' || text[0] == '(') {
            return true;
        }
        return text[0] && strchr("gmtfxzGMTFXZ", text[0]) && text[1] && strchr("-+.0123456789", text[1]);
    }

    void Mdi::begin(Dialect &dialect, int32_t zDu, int32_t xDu, Params &params, ParamSource *source, PrintSink *printer,
                    WarnSink *warnings, int32_t unitScaleDu, bool diameter)
    {
        dialect_ = &dialect;
        params_ = &params;
        source_ = source;
        printer_ = printer;
        warnings_ = warnings;
        startUnitScaleDu_ = unitScaleDu;
        unitGiven_ = false;
        startDiameter_ = diameter;
        diameterGiven_ = false;
        lineNo_ = 0;
        dialect.begin(interp_, zDu, xDu, unitScaleDu, diameter);
    }

    void Mdi::setPosition(int32_t zDu, int32_t xDu)
    {
        interp_.setPosition(zDu, xDu);
    }

    void Mdi::setWcs(const WcsState &wcs)
    {
        interp_.setWcs(wcs);
    }

    void Mdi::probeDone(int32_t tripZDu, int32_t tripXDu, bool found, int32_t motorDu)
    {
        double scale = interp_.unitScaleDu();
        params_->setProbe(tripZDu / scale, tripXDu / scale, found, motorDu / scale);
    }

    const char *Mdi::line(const char *text, bool ui, size_t room, StepSink &sink)
    {
        Interpreter work = interp_;
        work.setMistOutput(mistOutput_);
        if (ui) {
            work.begin(interp_.zDu(), interp_.xDu(), Interpreter::Motion::None, startUnitScaleDu_, startDiameter_);
        } else {
            if (!unitGiven_) {
                work.setUnitScaleDu(startUnitScaleDu_);
            }
            if (!diameterGiven_) {
                work.setDiameter(startDiameter_);
            }
        }
        Warnings warnings;
        Context ctx{params_, source_, work.unitScaleDu()};
        ctx.interp = &work;
        ctx.line = lineNo_ + 1;
        g_lineAst.init(g_lineMem, sizeof(g_lineMem));
        const char *err = parseLine(text, strlen(text), g_lineAst);
        if (err) {
            return err;
        }
        if (g_lineAst.size()) {
            Stmt stmt = g_lineAst.at(0);
            if (stmt.kind != Node::Line) {
                return "O-word not in MDI";
            }
            err = evalLine(stmt, ctx, g_values);
            if (err) {
                return err;
            }
        } else {
            g_values.words.count = 0;
            g_values.assignCount = 0;
            g_values.comment = Comment::None;
        }
        bool printLine = printer_ && (g_values.comment == Comment::Print || g_values.comment == Comment::Debug || g_values.comment == Comment::Log);
        Buffer buf;
        ++lineNo_;
        err = applyOffsetAssigns(g_values, ctx, buf, lineNo_);
        if (err) {
            return err;
        }
        if (g_values.words.count) {
            err = dialect_->translate(g_values.words);
            if (!err) {
                err = work.line(g_values.words, lineNo_, buf, &warnings);
            }
            if (err) {
                return err;
            }
        }
        size_t stepCount = 0;
        bool ended = false;
        for (size_t i = 0; i < buf.count; i++) {
            stepCount += !isProgramFlow(buf.steps[i].kind);
            ended = ended || buf.steps[i].kind == StepKind::End;
        }
        stepCount += printLine;
        if (stepCount > room) {
            return "queue full";
        }
        err = applyAssigns(g_values, ctx);
        if (err) {
            return err;
        }
        char printText[MESSAGE_MAX * 2];
        if (printLine) {
            err = expandComment(g_values, ctx, printText, sizeof(printText), printLine);
            if (err) {
                return err;
            }
        }
        if (work.wcs().active != interp_.wcs().active || ended) {
            bool known = true;
            params_->setNumbered(ACTIVE_WCS_NUMBER, work.wcs().active + 1, known);
        }
        if (printLine) {
            printer_->print(printKind(g_values.comment), printText);
            Step printStep = {};
            printStep.kind = StepKind::Print;
            printStep.line = lineNo_;
            sink.emit(printStep);
        }
        for (size_t i = 0; warnings_ && i < warnings.count; i++) {
            warnings_->warn(warnings.id[i], warnings.text[i]);
        }
        if (ui) {
            interp_.setPosition(work.zDu(), work.xDu());
            interp_.setWcs(work.wcs());
        } else {
            interp_ = work;
            unitGiven_ = unitGiven_ || givesG(g_values.words, 20, 21);
            diameterGiven_ = diameterGiven_ || givesG(g_values.words, 7, 8);
        }
        for (size_t i = 0; i < buf.count; i++) {
            if (!isProgramFlow(buf.steps[i].kind)) {
                sink.emit(buf.steps[i]);
            }
        }
        return nullptr;
    }
}
