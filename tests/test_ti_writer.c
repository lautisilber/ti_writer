/*
 * test_ti_writer.c - assert-based test suite for ti_writer.c's core logic.
 *
 * No external dependencies -- plain C standard library only. Includes
 * ti_writer.c directly (its functions are otherwise static/internal), the
 * same way ti_writer_wasm.c does, so tests exercise the real
 * charset table, hibView formatting, LaTeX substitution, and header/
 * checksum assembly directly rather than through a subprocess.
 *
 * Build & run (from the repo root, so the tests/fixtures/ paths resolve):
 *   cc -O2 -Wall -Wextra -o tests/test_ti_writer tests/test_ti_writer.c
 *   ./tests/test_ti_writer
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TI_WRITER_NO_MAIN
#include "../ti_writer.c"

/* Layout constant for the fixed 84-byte header (see assemble_ti_file). */
#define HEADER_LEN 84

static int g_run = 0;
static int g_failed = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        g_run++;                                                             \
        if (!(cond)) {                                                       \
            g_failed++;                                                      \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
        }                                                                    \
    } while (0)

static unsigned char *read_file(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "could not open fixture: %s (run from the repo root?)\n", path);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    unsigned char *buf = malloc((size_t)size > 0 ? (size_t)size : 1);
    size_t n = fread(buf, 1, (size_t)size, f);
    fclose(f);
    if (n != (size_t)size) {
        fprintf(stderr, "failed reading fixture: %s\n", path);
        exit(1);
    }
    *out_len = (size_t)size;
    return buf;
}

static CPVec decode_utf8_file(const char *path) {
    size_t len;
    unsigned char *raw = read_file(path, &len);
    CPVec cps;
    cpvec_init(&cps);
    size_t bad;
    if (!utf8_decode(raw, len, &cps, &bad)) {
        fprintf(stderr, "fixture is not valid UTF-8: %s\n", path);
        exit(1);
    }
    free(raw);
    return cps;
}

static CPVec cpvec_from_ascii(const char *s) {
    CPVec v;
    cpvec_init(&v);
    for (; *s; s++) cpvec_push(&v, (unsigned char)*s);
    return v;
}

/* Strips header, length4/start-of-text prefix, and end-marker+checksum
 * suffix, leaving just the raw content bytes. Mirrors content_body() in
 * tests/test_ti_writer.py. */
static void content_body(const ByteBuf *data, const unsigned char **out, size_t *out_len) {
    *out = data->data + HEADER_LEN + 4 + 2;
    *out_len = data->len - (HEADER_LEN + 4 + 2) - 4;
}

/* ===================== byte-for-byte WordRider regression ===================== */

static void test_plain_text_matches_wordrider_reference(void) {
    CPVec text = decode_utf8_file("tests/fixtures/test.txt");
    ByteBuf data;
    char err[4096];
    bool ok = build_ti_file(&text, "test1", "main", "generated_by_WordRider", STORE_RAM, true,
                             true, false, &data, err, sizeof err);
    cpvec_free(&text);
    CHECK(ok);
    if (!ok) return;

    size_t expected_len;
    unsigned char *expected = read_file("tests/fixtures/test1.89t", &expected_len);
    CHECK(data.len == expected_len && memcmp(data.data, expected, expected_len) == 0);

    free(expected);
    free(data.data);
}

/* Cross-checks LATEX_TI_CODES against the raw bytes wordrider itself wrote
 * for each symbol in fixtures/symbols.txt -> symbols.89t, except the two
 * commands where wordrider's own choice was independently confirmed wrong
 * on hardware (see README.md). Mirrors the equivalent Python test. */
static void test_latex_table_matches_symbols_fixture(void) {
    static const char *commands[] = {
        "\\alpha", "\\beta", "\\Gamma", "\\gamma", "\\Delta", "\\delta", "\\epsilon", "\\zeta",
        "\\theta", "\\lambda", "\\mu", "\\xi", "\\pi", "\\rho", "\\sigma", "\\tau", "\\phi",
        "\\psi", "\\Omega", "\\omega", "\\int", "\\d", "\\sum", "\\Sigma", "\\Pi", "\\infty",
        "\\sqrt", "\\in", "\\le", "\\ge", "\\neq", "\\ll", "\\gg", "\\to", "\\pm",
    };
    static const char *known_mistakes[] = {"\\pm", "\\sum"};
    size_t n_cmds = sizeof(commands) / sizeof(commands[0]);

    CPVec src = decode_utf8_file("tests/fixtures/symbols.txt");

    size_t raw_len;
    unsigned char *raw = read_file("tests/fixtures/symbols.89t", &raw_len);
    const unsigned char *content = raw + HEADER_LEN + 4 + 2;
    size_t content_len = raw_len - (HEADER_LEN + 4 + 2) - 4;

    size_t src_pos = 0;
    size_t content_pos = 0;

    for (size_t cmd_idx = 0; cmd_idx < n_cmds; cmd_idx++) {
        size_t src_line_end = src_pos;
        while (src_line_end < src.len && src.data[src_line_end] != '\n') src_line_end++;

        bool is_astral = false;
        for (size_t k = src_pos; k < src_line_end; k++) {
            if (src.data[k] > 0xFFFF) {
                is_astral = true;
                break;
            }
        }
        src_pos = src_line_end + 1;

        if (is_astral) continue; /* wordrider dropped this line too (\d) */

        size_t line_end = content_pos;
        while (line_end < content_len && content[line_end] != 0x0D) line_end++;
        CHECK(line_end > content_pos);
        unsigned char wordrider_byte = content[line_end - 1];
        content_pos = line_end + 1;

        bool is_known_mistake = false;
        for (size_t k = 0; k < sizeof(known_mistakes) / sizeof(known_mistakes[0]); k++) {
            if (strcmp(commands[cmd_idx], known_mistakes[k]) == 0) is_known_mistake = true;
        }
        if (is_known_mistake) continue;

        for (size_t e = 0; e < LATEX_COUNT; e++) {
            if (strcmp(LATEX_TI_CODES[e].cmd, commands[cmd_idx]) == 0) {
                CHECK(LATEX_TI_CODES[e].ti == wordrider_byte);
                break;
            }
        }
    }

    free(raw);
    cpvec_free(&src);
}

/* ============================== hibView formatting ============================== */

static void test_hibview_line_format(void) {
    struct {
        const char *in;
        const char *expected;
    } cases[] = {
        {"abc\n", " abc"},
        {"abc\n\n\n", " abc\n \n "},
        {"no trailing newline", " no trailing newline"},
        {"a\nb\nc\n", " a\n b\n c"},
        {"", ""},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        CPVec in = cpvec_from_ascii(cases[i].in);
        CPVec out;
        apply_hibview_format(&in, &out);
        CPVec expected = cpvec_from_ascii(cases[i].expected);

        bool eq = out.len == expected.len;
        if (eq) {
            for (size_t k = 0; k < out.len; k++) {
                if (out.data[k] != expected.data[k]) {
                    eq = false;
                    break;
                }
            }
        }
        CHECK(eq);

        cpvec_free(&in);
        cpvec_free(&out);
        cpvec_free(&expected);
    }
}

/* ========================= unsupported-character detection ========================= */

static void test_unmapped_character_location(void) {
    CPVec text;
    cpvec_init(&text);
    const char *s = "hello \xe4\xb8\xad world"; /* UTF-8 for '中' */
    size_t bad;
    utf8_decode((const unsigned char *)s, strlen(s), &text, &bad);

    ByteBuf data;
    char err[4096];
    bool ok = build_ti_file(&text, "TEST", "", "", STORE_RAM, true, true, false, &data, err, sizeof err);
    CHECK(!ok);
    CHECK(strstr(err, "cannot be encoded") != NULL);
    CHECK(strstr(err, "line 1, col 7") != NULL);
    cpvec_free(&text);
}

static void test_astral_character_unsupported(void) {
    /* U+1D451 is symbols.txt's \d target -- wordrider silently drops it,
     * ti_writer refuses instead of writing something wrong. */
    CPVec text;
    cpvec_init(&text);
    cpvec_push(&text, 0x1D451);

    ByteBuf data;
    char err[512];
    bool ok = build_ti_file(&text, "T", "", "", STORE_RAM, true, true, false, &data, err, sizeof err);
    CHECK(!ok);
    cpvec_free(&text);
}

static void test_mapped_latin1_char_does_not_fail(void) {
    CPVec text;
    cpvec_init(&text);
    const char *s = "caf\xc3\xa9"; /* "café" in UTF-8 */
    size_t bad;
    utf8_decode((const unsigned char *)s, strlen(s), &text, &bad);

    ByteBuf data;
    char err[512];
    bool ok = build_ti_file(&text, "T", "", "", STORE_RAM, true, true, false, &data, err, sizeof err);
    CHECK(ok);
    if (ok) free(data.data);
    cpvec_free(&text);
}

/* ============================== LaTeX substitution ============================== */

static void test_every_verified_command_encodes_to_its_byte(void) {
    for (size_t i = 0; i < LATEX_COUNT; i++) {
        CPVec text = cpvec_from_ascii(LATEX_TI_CODES[i].cmd);
        ByteBuf data;
        char err[512];
        bool ok = build_ti_file(&text, "T", "", "", STORE_RAM, true, true, false, &data, err, sizeof err);
        CHECK(ok);
        if (ok) {
            const unsigned char *body;
            size_t body_len;
            content_body(&data, &body, &body_len);
            CHECK(body_len == 2 && body[0] == 0x20 && body[1] == LATEX_TI_CODES[i].ti);
            free(data.data);
        }
        cpvec_free(&text);
    }
}

static void test_no_latex_disables_substitution(void) {
    CPVec text = cpvec_from_ascii("\\alpha");
    ByteBuf data;
    char err[512];
    bool ok = build_ti_file(&text, "T", "", "", STORE_RAM, false, true, false, &data, err, sizeof err);
    CHECK(ok);
    if (ok) {
        const unsigned char *body;
        size_t body_len;
        content_body(&data, &body, &body_len);
        CHECK(body_len == 7 && memcmp(body, " \\alpha", 7) == 0);
        free(data.data);
    }
    cpvec_free(&text);
}

static void test_unrecognized_command_passes_through(void) {
    CPVec text = cpvec_from_ascii("\\to");
    ByteBuf data;
    char err[512];
    bool ok = build_ti_file(&text, "T", "", "", STORE_RAM, true, true, false, &data, err, sizeof err);
    CHECK(ok);
    if (ok) {
        const unsigned char *body;
        size_t body_len;
        content_body(&data, &body, &body_len);
        CHECK(body_len == 4 && memcmp(body, " \\to", 4) == 0);
        free(data.data);
    }
    cpvec_free(&text);
}

static void test_backslash_d_does_not_collide_with_delta(void) {
    CPVec d = cpvec_from_ascii("\\d");
    CPVec delta = cpvec_from_ascii("\\delta");
    ByteBuf data_d, data_delta;
    char err[512];
    bool ok1 = build_ti_file(&d, "T", "", "", STORE_RAM, true, true, false, &data_d, err, sizeof err);
    bool ok2 = build_ti_file(&delta, "T", "", "", STORE_RAM, true, true, false, &data_delta, err, sizeof err);
    CHECK(ok1 && ok2);
    if (ok1 && ok2) {
        const unsigned char *bd, *bdel;
        size_t ld, ldel;
        content_body(&data_d, &bd, &ld);
        content_body(&data_delta, &bdel, &ldel);
        CHECK(ld == 2 && bd[1] == 188);
        CHECK(ldel == 2 && bdel[1] == 133);
        free(data_d.data);
        free(data_delta.data);
    }
    cpvec_free(&d);
    cpvec_free(&delta);
}

static uint8_t latex_code_for(const char *cmd) {
    for (size_t e = 0; e < LATEX_COUNT; e++) {
        if (strcmp(LATEX_TI_CODES[e].cmd, cmd) == 0) return LATEX_TI_CODES[e].ti;
    }
    fprintf(stderr, "test bug: %s not found in LATEX_TI_CODES\n", cmd);
    exit(1);
}

static void test_sum_and_sigma_share_the_same_byte(void) {
    CHECK(latex_code_for("\\sum") == latex_code_for("\\Sigma"));
}

static void test_epsilon_case_sensitivity(void) {
    CHECK(latex_code_for("\\epsilon") != latex_code_for("\\Epsilon"));
}

/* ================================== ASCII folding ================================== */

static void test_fallback_mode_leaves_already_mapped_char_untouched(void) {
    /* 'á' (U+00E1) has a real TI byte (225) via UNICODE2TI, so the default
     * fallback-only fold must not touch it. */
    CPVec text;
    cpvec_init(&text);
    cpvec_push(&text, 0x00E1);

    ByteBuf data;
    char err[512];
    bool ok = build_ti_file(&text, "T", "", "", STORE_RAM, true, true, false, &data, err, sizeof err);
    CHECK(ok);
    if (ok) {
        const unsigned char *body;
        size_t len;
        content_body(&data, &body, &len);
        CHECK(len == 2 && body[1] == 225);
        free(data.data);
    }
    cpvec_free(&text);
}

static void test_fallback_mode_rescues_unmapped_accented_char(void) {
    /* 'č' (U+010D) has no TI charset mapping at all; without folding this
     * would fail find_unsupported_chars. */
    CPVec text;
    cpvec_init(&text);
    cpvec_push(&text, 0x010D);

    ByteBuf data;
    char err[512];
    bool ok = build_ti_file(&text, "T", "", "", STORE_RAM, true, true, false, &data, err, sizeof err);
    CHECK(ok);
    if (ok) {
        const unsigned char *body;
        size_t len;
        content_body(&data, &body, &len);
        CHECK(len == 2 && body[1] == 'c');
        free(data.data);
    }
    cpvec_free(&text);
}

static void test_ascii_fold_false_still_raises_for_unmapped_accented_char(void) {
    CPVec text;
    cpvec_init(&text);
    cpvec_push(&text, 0x010D); /* č */

    ByteBuf data;
    char err[512];
    bool ok = build_ti_file(&text, "T", "", "", STORE_RAM, true, false, false, &data, err, sizeof err);
    CHECK(!ok);
    cpvec_free(&text);
}

static void test_ascii_fold_always_overrides_existing_mapping(void) {
    CPVec text;
    cpvec_init(&text);
    cpvec_push(&text, 0x00E1); /* á */

    ByteBuf data;
    char err[512];
    bool ok = build_ti_file(&text, "T", "", "", STORE_RAM, true, true, true, &data, err, sizeof err);
    CHECK(ok);
    if (ok) {
        const unsigned char *body;
        size_t len;
        content_body(&data, &body, &len);
        CHECK(len == 2 && body[1] == 'a');
        free(data.data);
    }
    cpvec_free(&text);
}

static void test_unfoldable_unmapped_character_still_raises(void) {
    /* CJK characters have no ASCII decomposition, so folding can't rescue
     * them -- they still raise, fold or no fold. */
    CPVec text;
    cpvec_init(&text);
    cpvec_push(&text, 0x4E2D); /* 中 */

    ByteBuf data;
    char err[512];
    bool ok = build_ti_file(&text, "T", "", "", STORE_RAM, true, true, true, &data, err, sizeof err);
    CHECK(!ok);
    cpvec_free(&text);
}

static void test_astral_character_is_not_folded(void) {
    /* U+1D451 (MATHEMATICAL ITALIC SMALL D) is outside the ASCII_FOLD
     * table's range (it only spans up to Latin Extended Additional), so it
     * still hits the BMP-only unsupported-character check. */
    CPVec text;
    cpvec_init(&text);
    cpvec_push(&text, 0x1D451);

    ByteBuf data;
    char err[512];
    bool ok = build_ti_file(&text, "T", "", "", STORE_RAM, true, true, true, &data, err, sizeof err);
    CHECK(!ok);
    cpvec_free(&text);
}

/* ================================== encodings ================================== */

static void test_latin1_decode_is_one_byte_one_codepoint(void) {
    unsigned char raw[] = {0x41, 0xE9, 0x00, 0xFF}; /* 'A', 'é' in latin-1, NUL, 0xFF */
    CPVec text;
    cpvec_init(&text);
    latin1_decode(raw, sizeof raw, &text);
    CHECK(text.len == 4);
    CHECK(text.data[0] == 0x41);
    CHECK(text.data[1] == 0xE9);
    CHECK(text.data[2] == 0x00);
    CHECK(text.data[3] == 0xFF);
    cpvec_free(&text);
}

/* ============================== header fields ============================== */

static void test_folder_comment_varname_padded_and_truncated(void) {
    CPVec text = cpvec_from_ascii("x");
    ByteBuf data;
    char err[512];
    bool ok = build_ti_file(&text, "VERYLONGNAME", "F", "C", STORE_RAM, true, true, false, &data, err,
                             sizeof err);
    CHECK(ok);
    if (ok) {
        unsigned char folder_expected[8] = {'F', 0, 0, 0, 0, 0, 0, 0};
        CHECK(memcmp(data.data + 10, folder_expected, 8) == 0);

        unsigned char comment_expected[40] = {'C'};
        CHECK(memcmp(data.data + 18, comment_expected, 40) == 0);

        CHECK(memcmp(data.data + 64, "VERYLONG", 8) == 0); /* truncated to 8 chars */
        free(data.data);
    }
    cpvec_free(&text);
}

static void test_store_type_byte(void) {
    uint8_t types[] = {STORE_RAM, STORE_RAM_LOCKED, STORE_ARCHIVE};
    for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); i++) {
        CPVec text = cpvec_from_ascii("x");
        ByteBuf data;
        char err[512];
        bool ok = build_ti_file(&text, "T", "", "", types[i], true, true, false, &data, err, sizeof err);
        CHECK(ok);
        if (ok) {
            CHECK(data.data[73] == types[i]);
            free(data.data);
        }
        cpvec_free(&text);
    }
}

static void test_datatype_is_always_text(void) {
    CPVec text = cpvec_from_ascii("x");
    ByteBuf data;
    char err[512];
    bool ok = build_ti_file(&text, "T", "", "", STORE_RAM, true, true, false, &data, err, sizeof err);
    CHECK(ok);
    if (ok) {
        CHECK(data.data[72] == DATATYPE_TEXT);
        free(data.data);
    }
    cpvec_free(&text);
}

int main(void) {
    test_latin1_decode_is_one_byte_one_codepoint();
    test_plain_text_matches_wordrider_reference();
    test_latex_table_matches_symbols_fixture();
    test_hibview_line_format();
    test_unmapped_character_location();
    test_astral_character_unsupported();
    test_mapped_latin1_char_does_not_fail();
    test_every_verified_command_encodes_to_its_byte();
    test_no_latex_disables_substitution();
    test_unrecognized_command_passes_through();
    test_backslash_d_does_not_collide_with_delta();
    test_sum_and_sigma_share_the_same_byte();
    test_epsilon_case_sensitivity();
    test_fallback_mode_leaves_already_mapped_char_untouched();
    test_fallback_mode_rescues_unmapped_accented_char();
    test_ascii_fold_false_still_raises_for_unmapped_accented_char();
    test_ascii_fold_always_overrides_existing_mapping();
    test_unfoldable_unmapped_character_still_raises();
    test_astral_character_is_not_folded();
    test_folder_comment_varname_padded_and_truncated();
    test_store_type_byte();
    test_datatype_is_always_text();

    printf("%d/%d checks passed\n", g_run - g_failed, g_run);
    return g_failed > 0 ? 1 : 0;
}
