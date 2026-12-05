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
#include <zephyr/ztest.h>
#include <string.h>
#include "GcodeMeta.hpp"
#include "GcodeDialects.hpp"
#include "GcodeLathecode.hpp"

using namespace GcodeMeta;

namespace
{
    ValidateResult validate(const char *text, size_t len, Gcode::Dialect &dialect)
    {
        static uint8_t mem[64 * 1024];
        static Gcode::Ast ast;
        ast.init(mem, sizeof(mem));
        return validateProgram(text, len, dialect, ast, true);
    }
}

ZTEST_SUITE(gcode_meta, NULL, NULL, NULL, NULL, NULL);

ZTEST(gcode_meta, test_valid_name)
{
    zassert_true(validName("part1", 5));
    zassert_true(validName("caf\xc3\xa9", 5)); // UTF-8 "café"
    zassert_false(validName("", 0));
    zassert_false(validName(nullptr, 0));
    zassert_false(validName("x\ty", 3)); // tab is a control char
    zassert_false(validName("x\x7fy", 3)); // DEL
    char tooLong[NAME_MAX_LEN + 2];
    memset(tooLong, 'a', sizeof(tooLong));
    zassert_true(validName(tooLong, NAME_MAX_LEN));
    zassert_false(validName(tooLong, NAME_MAX_LEN + 1));
}

ZTEST(gcode_meta, test_header_round_trip)
{
    char buf[128];
    int n = encodeHeader("lathecode", "part1", buf, sizeof(buf));
    zassert_true(n > 0);
    zassert_mem_equal(buf, "lathecode\tpart1\n", n);

    Header h;
    zassert_true(decodeHeader(buf, n, h));
    zassert_equal(h.dialectLen, 9);
    zassert_mem_equal(h.dialect, "lathecode", h.dialectLen);
    zassert_equal(h.nameLen, 5);
    zassert_mem_equal(h.name, "part1", h.nameLen);
    zassert_equal(h.bodyOffset, (size_t)n);
}

ZTEST(gcode_meta, test_encode_header_too_small)
{
    char buf[4];
    zassert_equal(encodeHeader("lathecode", "part1", buf, sizeof(buf)), -1);
}

ZTEST(gcode_meta, test_decode_header_with_body)
{
    const char *text = "lathecode\tmy part\nG0 X0 Z0\nG1 X1\n";
    Header h;
    zassert_true(decodeHeader(text, strlen(text), h));
    zassert_equal(h.dialectLen, 9);
    zassert_equal(h.nameLen, 7);
    zassert_mem_equal(h.name, "my part", h.nameLen);
    zassert_str_equal(text + h.bodyOffset, "G0 X0 Z0\nG1 X1\n");
}

ZTEST(gcode_meta, test_decode_header_malformed)
{
    Header h;
    zassert_false(decodeHeader("no newline here", 16, h)); // no '\n'
    zassert_false(decodeHeader("noheadertab\n", 12, h)); // no tab
    zassert_false(decodeHeader("\tname\n", 6, h)); // empty dialect
    zassert_false(decodeHeader("lathecode\t\n", 11, h)); // empty name
}

ZTEST(gcode_meta, test_validate_program_ok)
{
    Gcode::Lathecode dialect;
    const char *text = "G0 Z-1 X0\nG1 X1 Z-2 F100\n";
    ValidateResult r = validate(text, strlen(text), dialect);
    zassert_true(r.ok);
    zassert_is_null(r.error);
    zassert_equal(r.steps, 2);
}

ZTEST(gcode_meta, test_validate_program_axes_mismatch)
{
    Gcode::Lathecode dialect;
    const char *text = "; Axes expected: Z+ points left, X+ points up\nG1 X1 Z-2 F100\n";
    ValidateResult r = validate(text, strlen(text), dialect);
    zassert_false(r.ok);
    zassert_not_null(strstr(r.error, "axes mismatch"));
}

ZTEST(gcode_meta, test_validate_program_empty)
{
    Gcode::Lathecode dialect;
    ValidateResult r = validate("", 0, dialect);
    zassert_false(r.ok);
    zassert_str_equal(r.error, "empty program");
}

ZTEST(gcode_meta, test_validate_program_embedded_nul)
{
    Gcode::Lathecode dialect;
    char text[] = {'G', '0', ' ', 'X', '0', '\0', '\n'};
    ValidateResult r = validate(text, sizeof(text), dialect);
    zassert_false(r.ok);
    zassert_str_equal(r.error, "embedded NUL byte");
}

ZTEST(gcode_meta, test_validate_program_line_too_long)
{
    Gcode::Lathecode dialect;
    char text[Gcode::MAX_LINE_LEN + 32];
    size_t n = 0;
    text[n++] = 'G';
    text[n++] = '0';
    text[n++] = ' ';
    text[n++] = 'X';
    while (n < sizeof(text) - 2) {
        text[n++] = '0';
    }
    text[n++] = '\n';
    ValidateResult r = validate(text, n, dialect);
    zassert_false(r.ok);
    zassert_str_equal(r.error, "line too long");
    zassert_equal(r.line, 1);
}

ZTEST(gcode_meta, test_validate_program_syntax_error_reports_line)
{
    Gcode::Lathecode dialect;
    const char *text = "G0 X0 Z0\nG96\nG1 X1\n";
    ValidateResult r = validate(text, strlen(text), dialect);
    zassert_false(r.ok);
    zassert_not_null(r.error);
    zassert_equal(r.line, 2);
}

ZTEST(gcode_meta, test_validate_program_no_motion_steps)
{
    Gcode::Lathecode dialect;
    const char *text = "G20\nG90\n(just comments)\n";
    ValidateResult r = validate(text, strlen(text), dialect);
    zassert_false(r.ok);
    zassert_str_equal(r.error, "no motion steps");
}

ZTEST(gcode_meta, test_validate_program_with_only_mist_codes)
{
    Gcode::Lathecode lathecode;
    const char *text = "M7\n";
    ValidateResult r = validate(text, strlen(text), lathecode);
    zassert_true(r.ok);
    zassert_equal(r.steps, 0);
    text = "M9\n";
    zassert_true(validate(text, strlen(text), lathecode).ok);
    Gcode::Dialect *linuxcnc = Gcode::find("linuxcnc");
    text = "M7\nM2\n";
    r = validate(text, strlen(text), *linuxcnc);
    zassert_true(r.ok);
    zassert_equal(r.steps, 0);
    text = "M9 M2\n";
    zassert_true(validate(text, strlen(text), *linuxcnc).ok);
    text = "%\nM9\n%\n";
    zassert_true(validate(text, strlen(text), *linuxcnc).ok);
    text = "M2\n";
    zassert_false(validate(text, strlen(text), *linuxcnc).ok);
    text = "M30\n";
    zassert_false(validate(text, strlen(text), *linuxcnc).ok);
    text = "G20\n";
    zassert_false(validate(text, strlen(text), lathecode).ok);
}

ZTEST(gcode_meta, test_axes_mismatch_no_header)
{
    const char *text = "G0 X0 Z0\n";
    zassert_false(axesMismatch(text, strlen(text)));
}

ZTEST(gcode_meta, test_axes_mismatch_matches)
{
    const char *text = "; Axes expected: Z+ points right, X+ points down\nG0 X0 Z0\n";
    zassert_false(axesMismatch(text, strlen(text)));
}

ZTEST(gcode_meta, test_axes_mismatch_x_wrong)
{
    const char *text = "; Axes expected: Z+ points right, X+ points up\nG0 X0 Z0\n";
    zassert_true(axesMismatch(text, strlen(text)));
}

ZTEST(gcode_meta, test_axes_mismatch_z_wrong)
{
    const char *text = "; Axes expected: Z+ points left, X+ points down\nG0 X0 Z0\n";
    zassert_true(axesMismatch(text, strlen(text)));
}

ZTEST(gcode_meta, test_axes_mismatch_both_wrong)
{
    const char *text = "; Axes expected: Z+ points left, X+ points up\nG0 X0 Z0\n";
    zassert_true(axesMismatch(text, strlen(text)));
}

ZTEST(gcode_meta, test_axes_mismatch_case_insensitive)
{
    const char *text = "; AXES EXPECTED: z+ POINTS RIGHT, x+ POINTS DOWN\nG0 X0 Z0\n";
    zassert_false(axesMismatch(text, strlen(text)));
}

ZTEST(gcode_meta, test_valid_id)
{
    zassert_true(GcodeMeta::validId("0000abcd", 8));
    zassert_true(GcodeMeta::validId("12345678", 8));
    zassert_false(GcodeMeta::validId("0000ABCD", 8));
    zassert_false(GcodeMeta::validId("0000abc", 8));
    zassert_false(GcodeMeta::validId("0000abcde", 8));
    zassert_false(GcodeMeta::validId("0000abcg", 8));
    zassert_false(GcodeMeta::validId("../../ab", 8));
    zassert_false(GcodeMeta::validId("", 8));
}

ZTEST(gcode_meta, test_program_file_id)
{
    uint32_t id = 0;
    zassert_true(GcodeMeta::programFileId("0000001f.gc", 8, id));
    zassert_equal(id, 0x1f);
    zassert_true(GcodeMeta::programFileId("ffffffff.gc", 8, id));
    zassert_equal(id, 0xffffffff);
    zassert_false(GcodeMeta::programFileId("0000001f.tmp", 8, id));
    zassert_false(GcodeMeta::programFileId("0000001f.gcx", 8, id));
    zassert_false(GcodeMeta::programFileId("0000001f", 8, id));
    zassert_false(GcodeMeta::programFileId("000001f.gc", 8, id));
    zassert_false(GcodeMeta::programFileId("0000001g.gc", 8, id));
}

ZTEST(gcode_meta, test_has_x_word)
{
    auto has = [](const char *text) {
        return GcodeMeta::hasXWord(text, strlen(text));
    };
    zassert_true(has("G0 X5 Z2"));
    zassert_true(has("g1 x-1.5"));
    zassert_true(has("G1 X#1"));
    zassert_true(has("G1 X [#1+1]"));
    zassert_false(has("G0 Z5 (X5)"));
    zassert_false(has("G0 Z5 ; X5"));
    zassert_false(has("#<x> = 5\nG0 Z[#<x>]"));
    zassert_false(has("o<xprobe> call [1]"));
    zassert_false(has("M3 S100\nEXIT"));
    zassert_true(has("(note)\nG0 X1"));
}

ZTEST(gcode_meta, test_has_x_word_after_digits)
{
    zassert_true(GcodeMeta::hasXWord("G1X5", 4));
    zassert_false(GcodeMeta::hasXWord("#<ax> = 1", 9));
}

ZTEST(gcode_meta, test_has_unit_code)
{
    auto has = [](const char *text) {
        return GcodeMeta::hasUnitCode(text, strlen(text));
    };
    zassert_true(has("G21\nG1 X1"));
    zassert_true(has("g20"));
    zassert_true(has("G90 G21 G0 X1"));
    zassert_true(has("G90G21"));
    zassert_true(has("G 2 1"));
    zassert_true(has("(a)\nN10 G21"));
    zassert_false(has("G0 X1\nG1 Z2 F20"));
    zassert_false(has("G2 X1"));
    zassert_false(has("G210"));
    zassert_false(has("G21.5"));
    zassert_false(has("(G21)"));
    zassert_false(has("; G21"));
    zassert_false(has("#<g21> = 1"));
    zassert_false(has("M21"));
}

ZTEST(gcode_meta, test_validate_numbered_parameters)
{
    const char *unknownRead = "#<a> = #100\nG0 X1\nM2\n";
    ValidateResult r = validate(unknownRead, strlen(unknownRead), *Gcode::find("linuxcnc"));
    zassert_true(r.ok, "%s", r.error);
    zassert_false(r.stepsKnown);
    const char *known = "#100 = 1\n#<a> = #100\nG0 X#<a>\nM2\n";
    r = validate(known, strlen(known), *Gcode::find("linuxcnc"));
    zassert_true(r.ok, "%s", r.error);
    zassert_true(r.stepsKnown);
    zassert_equal(r.steps, 1);
    const char *range = "#5602 = 1\nG0 X1\nM2\n";
    r = validate(range, strlen(range), *Gcode::find("linuxcnc"));
    zassert_false(r.ok);
    zassert_str_equal(r.error, "parameter number out of range");
    zassert_equal(r.line, 1);
    const char *readOnly = "G0 X1\n#5420 = 1\nM2\n";
    r = validate(readOnly, strlen(readOnly), *Gcode::find("linuxcnc"));
    zassert_false(r.ok);
    zassert_str_equal(r.error, "read-only parameter");
    zassert_equal(r.line, 2);
    const char *predefined = "#<_x> = 1\nG0 X1\nM2\n";
    r = validate(predefined, strlen(predefined), *Gcode::find("linuxcnc"));
    zassert_false(r.ok);
    zassert_str_equal(r.error, "read-only parameter");
}

ZTEST(gcode_meta, test_validate_state_values)
{
    const char *modal = "G20\no1 if [#<_imperial>]\nG0 X1\no1 endif\nM2\n";
    ValidateResult r = validate(modal, strlen(modal), *Gcode::find("linuxcnc"));
    zassert_true(r.ok, "%s", r.error);
    zassert_true(r.stepsKnown);
    zassert_equal(r.steps, 1);
    const char *position = "G0 X1\no1 if [#<_x> GT 0]\nG0 X2\no1 endif\nM2\n";
    r = validate(position, strlen(position), *Gcode::find("linuxcnc"));
    zassert_true(r.ok, "%s", r.error);
    zassert_false(r.stepsKnown);
}
