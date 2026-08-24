/*
 * ti_writer.c - convert a .txt file into a .89t TI text-variable file.
 *
 * Single-file C port of ti_writer.py. Produces byte-for-byte identical
 * output to wordrider's net.wordrider.files.ti68kformat.TITextFileWriter
 * (see wordrider_example/ and tests/fixtures/ for provenance), including
 * the LaTeX-command substitution feature. See README.md for the full
 * writeup of the binary format and the LaTeX symbol table's derivation.
 *
 * Build:
 *   cc -O2 -Wall -Wextra -o ti_writer ti_writer.c
 *
 * Usage:
 *   ./ti_writer <input.txt> <VARNAME> [options]
 */
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================== Constants ============================== */

static const unsigned char FILE_HEADER[8] = {'*', '*', 'T', 'I', '9', '2', 'P', '*'};
#define DATATYPE_TEXT 0x0B

#define STORE_RAM 0
#define STORE_RAM_LOCKED 1
#define STORE_ARCHIVE 2

/* PUA codepoints in [LATEX_PUA_BASE, LATEX_PUA_BASE+256) mean "already
 * resolved to raw TI byte (cp - LATEX_PUA_BASE)"; used to thread verified
 * LaTeX substitution bytes through the pipeline without touching
 * UNICODE2TI. Mirrors ti_writer.py's _LATEX_PUA_BASE trick exactly. */
#define LATEX_PUA_BASE 0xE000u

/* ========================= Unicode -> TI charset ========================= */
/* Ported verbatim from ti_writer.py's UNICODE2TI (itself ported from
 * wordrider's TITextFileWriter). Sorted ascending by codepoint for binary
 * search. */
typedef struct {
    uint32_t cp;
    uint8_t ti;
} U2T;

static const U2T UNICODE2TI[] = {
    {0x0078, 215}, {0x007C, 166}, {0x0081, 129}, {0x008D, 141}, {0x008F, 143},
    {0x0090, 144}, {0x009D, 157}, {0x00A1, 160}, {0x00A2, 161}, {0x00A3, 162},
    {0x00A4, 163}, {0x00A5, 164}, {0x00A6, 165}, {0x00A7, 168}, {0x00A8, 174},
    {0x00A9, 172}, {0x00AA, 173}, {0x00AB, 175}, {0x00AC, 176}, {0x00AD, 177},
    {0x00AE, 178}, {0x00AF, 179}, {0x00B0, 180}, {0x00B1, 181}, {0x00B2, 183},
    {0x00B3, 184}, {0x00B4, 185}, {0x00B5, 186}, {0x00B6, 188}, {0x00B7, 189},
    {0x00B8, 190}, {0x00B9, 191}, {0x00BB, 22},  {0x00BC, 28},  {0x00BD, 29},
    {0x00BE, 30},  {0x00BF, 31},  {0x00C0, 192}, {0x00C1, 193}, {0x00C2, 194},
    {0x00C3, 195}, {0x00C4, 196}, {0x00C5, 197}, {0x00C6, 151}, {0x00C7, 199},
    {0x00C8, 200}, {0x00C9, 201}, {0x00CA, 202}, {0x00CB, 203}, {0x00CC, 205},
    {0x00CD, 206}, {0x00CF, 207}, {0x00D0, 18},  {0x00D1, 209}, {0x00D2, 210},
    {0x00D3, 211}, {0x00D4, 212}, {0x00D5, 213}, {0x00D6, 214}, {0x00D7, 171},
    {0x00D8, 216}, {0x00D9, 217}, {0x00DA, 218}, {0x00DB, 219}, {0x00DC, 220},
    {0x00DD, 221}, {0x00DE, 187}, {0x00DF, 223}, {0x00E0, 224}, {0x00E1, 225},
    {0x00E2, 226}, {0x00E3, 227}, {0x00E4, 228}, {0x00E5, 229}, {0x00E6, 230},
    {0x00E7, 231}, {0x00E8, 232}, {0x00E9, 233}, {0x00EA, 234}, {0x00EB, 235},
    {0x00EC, 236}, {0x00ED, 237}, {0x00EE, 238}, {0x00EF, 239}, {0x00F0, 240},
    {0x00F1, 241}, {0x00F2, 242}, {0x00F3, 243}, {0x00F4, 244}, {0x00F5, 245},
    {0x00F6, 246}, {0x00F7, 247}, {0x00F8, 248}, {0x00F9, 249}, {0x00FA, 250},
    {0x00FB, 251}, {0x00FC, 252}, {0x00FD, 253}, {0x00FE, 254}, {0x00FF, 255},
    {0x0152, 140}, {0x0153, 156}, {0x0160, 138}, {0x0161, 154}, {0x0178, 159},
    {0x017D, 142}, {0x017E, 158}, {0x0192, 131}, {0x02C6, 136}, {0x02DC, 152},
    {0x2013, 149}, {0x2014, 150}, {0x2018, 145}, {0x2019, 146}, {0x201A, 130},
    {0x201C, 147}, {0x201D, 148}, {0x201E, 132}, {0x2020, 134}, {0x2021, 135},
    {0x2026, 133}, {0x2030, 137}, {0x2039, 139}, {0x203A, 155}, {0x20AC, 128},
    {0x2122, 153},
};
#define UNICODE2TI_COUNT (sizeof(UNICODE2TI) / sizeof(UNICODE2TI[0]))

static bool unicode2ti_lookup(uint32_t cp, uint8_t *out) {
    size_t lo = 0, hi = UNICODE2TI_COUNT;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (UNICODE2TI[mid].cp == cp) {
            *out = UNICODE2TI[mid].ti;
            return true;
        } else if (UNICODE2TI[mid].cp < cp) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return false;
}

/* ======================= LaTeX command -> TI byte ======================= */
/* Hardware-verified table; see README.md "LaTeX symbol substitution" for
 * full derivation and the two WordRider bugs this corrects for. */
typedef struct {
    const char *cmd;
    uint8_t ti;
} LatexEntry;

static const LatexEntry LATEX_TI_CODES[] = {
    {"\\alpha", 128},  {"\\beta", 129}, {"\\Gamma", 130}, {"\\gamma", 131},
    {"\\Delta", 132},  {"\\delta", 133}, {"\\epsilon", 134}, {"\\zeta", 135},
    {"\\theta", 136},  {"\\lambda", 137}, {"\\mu", 181}, {"\\xi", 138},
    {"\\pi", 140},     {"\\rho", 141}, {"\\sigma", 143}, {"\\tau", 144},
    {"\\phi", 145},    {"\\psi", 146}, {"\\Omega", 147}, {"\\omega", 148},
    {"\\Epsilon", 149}, {"\\Pi", 139}, {"\\Sigma", 142}, {"\\sum", 142},
    {"\\d", 188},      {"\\int", 189}, {"\\infty", 190}, {"\\sqrt", 168},
    {"\\ll", 171},     {"\\gg", 187}, {"\\le", 156}, {"\\ge", 158},
    {"\\neq", 157},    {"\\pm", 177}, {"\\div", 247},
};
#define LATEX_COUNT (sizeof(LATEX_TI_CODES) / sizeof(LATEX_TI_CODES[0]))

/* ============================ Codepoint vector ============================ */

typedef struct {
    uint32_t *data;
    size_t len;
    size_t cap;
} CPVec;

static void cpvec_init(CPVec *v) {
    v->data = NULL;
    v->len = 0;
    v->cap = 0;
}

static void cpvec_free(CPVec *v) {
    free(v->data);
    v->data = NULL;
    v->len = v->cap = 0;
}

static void cpvec_push(CPVec *v, uint32_t cp) {
    if (v->len == v->cap) {
        v->cap = v->cap ? v->cap * 2 : 64;
        uint32_t *next = realloc(v->data, v->cap * sizeof(uint32_t));
        if (!next) {
            fprintf(stderr, "error: out of memory\n");
            exit(1);
        }
        v->data = next;
    }
    v->data[v->len++] = cp;
}

/* ============================== Byte buffer ============================== */

typedef struct {
    unsigned char *data;
    size_t len;
    size_t cap;
} ByteBuf;

static void bytebuf_init(ByteBuf *b) {
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

static void bytebuf_reserve(ByteBuf *b, size_t extra) {
    if (b->len + extra <= b->cap) return;
    size_t need = b->len + extra;
    size_t cap = b->cap ? b->cap * 2 : 64;
    while (cap < need) cap *= 2;
    unsigned char *next = realloc(b->data, cap);
    if (!next) {
        fprintf(stderr, "error: out of memory\n");
        exit(1);
    }
    b->data = next;
    b->cap = cap;
}

static void bytebuf_push(ByteBuf *b, unsigned char byte) {
    bytebuf_reserve(b, 1);
    b->data[b->len++] = byte;
}

static void bytebuf_append(ByteBuf *b, const unsigned char *bytes, size_t n) {
    bytebuf_reserve(b, n);
    memcpy(b->data + b->len, bytes, n);
    b->len += n;
}

/* ============================ UTF-8 / Latin-1 ============================ */

/* Decodes strictly: rejects truncated sequences and invalid continuation
 * bytes. Does not reject overlong encodings or surrogate codepoints --
 * an accepted simplification for this tool. Returns false on malformed
 * input (byte_pos set to the offending byte index). */
static bool utf8_decode(const unsigned char *buf, size_t n, CPVec *out, size_t *byte_pos) {
    size_t i = 0;
    while (i < n) {
        unsigned char b0 = buf[i];
        uint32_t cp;
        int len;
        if (b0 < 0x80) {
            cp = b0;
            len = 1;
        } else if ((b0 & 0xE0) == 0xC0) {
            cp = b0 & 0x1F;
            len = 2;
        } else if ((b0 & 0xF0) == 0xE0) {
            cp = b0 & 0x0F;
            len = 3;
        } else if ((b0 & 0xF8) == 0xF0) {
            cp = b0 & 0x07;
            len = 4;
        } else {
            if (byte_pos) *byte_pos = i;
            return false;
        }
        if (i + (size_t)len > n) {
            if (byte_pos) *byte_pos = i;
            return false;
        }
        for (int k = 1; k < len; k++) {
            unsigned char bk = buf[i + (size_t)k];
            if ((bk & 0xC0) != 0x80) {
                if (byte_pos) *byte_pos = i;
                return false;
            }
            cp = (cp << 6) | (uint32_t)(bk & 0x3F);
        }
        cpvec_push(out, cp);
        i += (size_t)len;
    }
    return true;
}

static void latin1_decode(const unsigned char *buf, size_t n, CPVec *out) {
    for (size_t i = 0; i < n; i++) cpvec_push(out, buf[i]);
}

/* Encodes one codepoint to UTF-8 for display purposes (error messages). */
static int utf8_encode_cp(uint32_t cp, char out[5]) {
    if (cp < 0x80) {
        out[0] = (char)cp;
        out[1] = '\0';
        return 1;
    } else if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        out[2] = '\0';
        return 2;
    } else if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        out[3] = '\0';
        return 3;
    } else {
        out[0] = (char)(0xF0 | (cp >> 18));
        out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[3] = (char)(0x80 | (cp & 0x3F));
        out[4] = '\0';
        return 4;
    }
}

/* ASCII-encodes a UTF-8 CLI string, replacing non-ASCII characters with a
 * single '?' each (matches Python's text.encode("ascii", errors="replace")
 * applied to an already-decoded str). Truncates/zero-pads to `length`
 * bytes, mirroring TIFileWriter.writeString. */
static void write_ascii_field(ByteBuf *out, const char *utf8_str, size_t length) {
    CPVec cps;
    cpvec_init(&cps);
    size_t n = strlen(utf8_str);
    size_t bad;
    if (!utf8_decode((const unsigned char *)utf8_str, n, &cps, &bad)) {
        /* Malformed UTF-8 in a CLI argument: fall back to raw-byte
         * ascii-replace so we degrade gracefully instead of crashing. */
        cpvec_free(&cps);
        cpvec_init(&cps);
        for (size_t i = 0; i < n; i++) cpvec_push(&cps, (unsigned char)utf8_str[i]);
    }
    size_t written = 0;
    for (size_t i = 0; i < cps.len && written < length; i++, written++) {
        uint32_t cp = cps.data[i];
        bytebuf_push(out, cp < 128 ? (unsigned char)cp : (unsigned char)'?');
    }
    for (; written < length; written++) bytebuf_push(out, 0x00);
    cpvec_free(&cps);
}

/* ========================= LaTeX substitution ========================= */

static bool is_ascii_letter(uint32_t cp) {
    return (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z');
}

/* Replace recognized LaTeX-style commands (e.g. \alpha) with a PUA
 * placeholder carrying their verified TI byte. Picks the longest command
 * whose match is not immediately followed by another ASCII letter, so
 * \d cannot falsely match inside \delta, etc. */
static void apply_latex_replacements(const CPVec *in, CPVec *out) {
    cpvec_init(out);
    size_t n = in->len;
    size_t i = 0;
    while (i < n) {
        if (in->data[i] != '\\') {
            cpvec_push(out, in->data[i]);
            i++;
            continue;
        }
        int best_len = -1;
        uint8_t best_ti = 0;
        for (size_t e = 0; e < LATEX_COUNT; e++) {
            const char *cmd = LATEX_TI_CODES[e].cmd;
            size_t cmd_len = strlen(cmd);
            if (i + cmd_len > n) continue;
            bool matches = true;
            for (size_t k = 0; k < cmd_len; k++) {
                if (in->data[i + k] != (uint32_t)(unsigned char)cmd[k]) {
                    matches = false;
                    break;
                }
            }
            if (!matches) continue;
            if (i + cmd_len < n && is_ascii_letter(in->data[i + cmd_len])) continue;
            if ((int)cmd_len > best_len) {
                best_len = (int)cmd_len;
                best_ti = LATEX_TI_CODES[e].ti;
            }
        }
        if (best_len > 0) {
            cpvec_push(out, LATEX_PUA_BASE + best_ti);
            i += (size_t)best_len;
        } else {
            cpvec_push(out, in->data[i]);
            i++;
        }
    }
}

/* ===================== hibView per-line leading space ===================== */

typedef struct {
    size_t start, len;
} Span;

/* Reproduces wordrider's plain-text import: every line (including blank
 * ones) gets a leading space, and a trailing '\n' at EOF does not produce
 * an extra empty line. Implemented as a direct split/join, matching
 * ti_writer.py's _apply_hibview_line_format exactly (a naive single pass
 * mishandles multiple trailing blank lines -- verified against Python
 * before committing to this approach). */
static void apply_hibview_format(const CPVec *in, CPVec *out) {
    cpvec_init(out);
    size_t n = in->len;

    Span *spans = NULL;
    size_t span_count = 0, span_cap = 0;
    size_t seg_start = 0;
    for (size_t i = 0; i <= n; i++) {
        if (i == n || in->data[i] == '\n') {
            if (span_count == span_cap) {
                span_cap = span_cap ? span_cap * 2 : 16;
                spans = realloc(spans, span_cap * sizeof(Span));
            }
            spans[span_count].start = seg_start;
            spans[span_count].len = i - seg_start;
            span_count++;
            seg_start = i + 1;
        }
    }
    if (span_count > 0 && spans[span_count - 1].len == 0) span_count--;

    for (size_t s = 0; s < span_count; s++) {
        if (s > 0) cpvec_push(out, '\n');
        cpvec_push(out, ' ');
        for (size_t k = 0; k < spans[s].len; k++) {
            cpvec_push(out, in->data[spans[s].start + k]);
        }
    }
    free(spans);
}

/* ========================= Unsupported-character check ========================= */

typedef struct {
    uint32_t cp;
    int line, col;
    const char *reason;
} Issue;

typedef struct {
    Issue *data;
    size_t len, cap;
} IssueVec;

static void issuevec_push(IssueVec *v, uint32_t cp, int line, int col, const char *reason) {
    if (v->len == v->cap) {
        v->cap = v->cap ? v->cap * 2 : 8;
        v->data = realloc(v->data, v->cap * sizeof(Issue));
    }
    v->data[v->len++] = (Issue){cp, line, col, reason};
}

/* Scans `text` (post-LaTeX-substitution) for characters _encode_content
 * would mishandle: unmapped >=U+0080 characters, or characters beyond the
 * Basic Multilingual Plane (which Java/wordrider would see as a surrogate
 * pair rather than the single codepoint we treat it as). */
static void find_unsupported_chars(const CPVec *text, IssueVec *issues) {
    issues->data = NULL;
    issues->len = issues->cap = 0;
    int line = 1, col = 0;
    for (size_t i = 0; i < text->len; i++) {
        uint32_t cp = text->data[i];
        col++;
        if (cp >= LATEX_PUA_BASE && cp < LATEX_PUA_BASE + 256) {
            /* already-resolved LaTeX substitution, always valid */
        } else if (cp > 0xFFFF) {
            issuevec_push(issues, cp, line, col, "outside the Basic Multilingual Plane");
        } else if (cp >= 128) {
            uint8_t dummy;
            if (!unicode2ti_lookup(cp, &dummy))
                issuevec_push(issues, cp, line, col, "no TI charset mapping for this character");
        }
        if (cp == '\n') {
            line++;
            col = 0;
        }
    }
}

/* Formats the same message the CLI has always printed to stderr, but into
 * a caller-owned buffer instead -- shared by the CLI and the WASM bridge,
 * which have no stderr a user can see. Always nul-terminates; truncates
 * (safely) if buf_size is too small, which shouldn't happen in practice
 * given the 20-issue cap below. */
static void format_unsupported_error(const IssueVec *issues, char *buf, size_t buf_size) {
    if (buf_size == 0) return;
    size_t pos = 0;
    int n = snprintf(buf + pos, buf_size - pos,
                      "input contains %zu character(s) that cannot be encoded "
                      "for the TI charset:\n",
                      issues->len);
    if (n < 0) { buf[0] = '\0'; return; }
    pos += (size_t)n < buf_size - pos ? (size_t)n : buf_size - pos - 1;

    size_t shown = issues->len < 20 ? issues->len : 20;
    for (size_t i = 0; i < shown && pos < buf_size; i++) {
        char utf8[5];
        utf8_encode_cp(issues->data[i].cp, utf8);
        n = snprintf(buf + pos, buf_size - pos, "  line %d, col %d: '%s' (U+%04X) - %s\n",
                     issues->data[i].line, issues->data[i].col, utf8, issues->data[i].cp,
                     issues->data[i].reason);
        if (n < 0) break;
        pos += (size_t)n < buf_size - pos ? (size_t)n : buf_size - pos - 1;
    }
    if (issues->len > shown && pos < buf_size) {
        snprintf(buf + pos, buf_size - pos, "  ... and %zu more\n", issues->len - shown);
    }
}

/* ============================== Content encode ============================== */

/* Port of the char-mapping loop in TITextFileWriter.writeContent. Produces
 * one TI byte per input codepoint (assumes `text` already passed
 * find_unsupported_chars) plus the running checksum contribution (full
 * pre-truncation code, matching wordrider's `sum += ch`). */
static void encode_content(const CPVec *text, uint8_t *ti_codes, uint32_t *checksum) {
    uint32_t sum = 0;
    for (size_t i = 0; i < text->len; i++) {
        uint32_t cp = text->data[i];
        uint32_t code;
        if (cp >= LATEX_PUA_BASE && cp < LATEX_PUA_BASE + 256) {
            code = cp - LATEX_PUA_BASE;
        } else if (cp >= 128) {
            uint8_t mapped;
            code = unicode2ti_lookup(cp, &mapped) ? mapped : cp;
        } else if (cp == '\n') {
            code = '\r';
        } else {
            code = cp;
        }
        sum += code;
        ti_codes[i] = (uint8_t)(code & 0xFF);
    }
    *checksum = sum;
}

/* ============================== File assembly ============================== */

/* Builds a complete .89t file directly from raw TI charset byte codes.
 * Byte-for-byte matches wordrider's TITextFileWriter/TIFileWriter for a
 * given code sequence (see ti_writer.py's _assemble_ti_file). */
static void assemble_ti_file(const uint8_t *ti_codes, size_t length, uint32_t char_checksum,
                              const char *var_name, const char *folder_name,
                              const char *comment, uint8_t store_type, ByteBuf *out) {
    bytebuf_init(out);

    uint32_t length4 = (uint32_t)length + 4;

    ByteBuf content;
    bytebuf_init(&content);
    unsigned char len4_be[4] = {(unsigned char)(length4 >> 24), (unsigned char)(length4 >> 16),
                                 (unsigned char)(length4 >> 8), (unsigned char)(length4)};
    bytebuf_append(&content, len4_be, 4);
    bytebuf_push(&content, 0x00);
    bytebuf_push(&content, 0x01); /* start of text */
    bytebuf_append(&content, ti_codes, length);
    bytebuf_push(&content, 0x00);
    bytebuf_push(&content, 0xE0); /* end marker */

    uint32_t checksum = (((length4 & 0xFF) + ((length4 >> 8) & 0xFF)) + char_checksum + 0xE0 +
                          0x1) &
                         0xFFFF;

    size_t content_file_size = 0x12 + length;

    ByteBuf header;
    bytebuf_init(&header);
    bytebuf_append(&header, FILE_HEADER, 8);
    bytebuf_push(&header, 0x01);
    bytebuf_push(&header, 0x00);
    write_ascii_field(&header, folder_name, 8);
    write_ascii_field(&header, comment, 40);
    bytebuf_push(&header, 0x01);
    bytebuf_push(&header, 0x00); /* number of vars = 1 */
    bytebuf_push(&header, 0x52);
    bytebuf_push(&header, 0x00);
    bytebuf_push(&header, 0x00);
    bytebuf_push(&header, 0x00); /* data address */
    write_ascii_field(&header, var_name, 8);
    bytebuf_push(&header, DATATYPE_TEXT);
    bytebuf_push(&header, store_type);
    bytebuf_push(&header, 0xFF);
    bytebuf_push(&header, 0x00);

    uint32_t filesize = (uint32_t)header.len + (uint32_t)content_file_size;
    /* Matches wordrider's (seemingly non-standard) byte order exactly. */
    bytebuf_push(&header, (unsigned char)(filesize & 0xFF));
    bytebuf_push(&header, (unsigned char)((filesize >> 8) & 0xFF));
    bytebuf_push(&header, (unsigned char)((filesize >> 24) & 0xFF));
    bytebuf_push(&header, (unsigned char)((filesize >> 16) & 0xFF));
    bytebuf_push(&header, 0xA5);
    bytebuf_push(&header, 0x5A); /* separator */
    bytebuf_push(&header, 0x00);
    bytebuf_push(&header, 0x00);

    bytebuf_append(out, header.data, header.len);
    bytebuf_append(out, content.data, content.len);
    bytebuf_push(out, (unsigned char)(checksum & 0xFF));
    bytebuf_push(out, (unsigned char)((checksum >> 8) & 0xFF));

    free(header.data);
    free(content.data);
}

/* Build a complete .89t file, byte-for-byte matching wordrider's
 * TITextFileWriter. If `latex` is true, recognized LaTeX-style commands
 * are substituted with their verified TI charset symbol before anything
 * else. Returns true on success; on failure, writes a message into
 * error_buf (if non-NULL) and returns false (out is left unmodified).
 * Doesn't touch stderr itself, so it's equally usable from the CLI and
 * from the WASM bridge (see ti_writer_wasm.c), which have no stderr a
 * user can see. */
static bool build_ti_file(const CPVec *raw_text, const char *var_name, const char *folder_name,
                           const char *comment, uint8_t store_type, bool latex, ByteBuf *out,
                           char *error_buf, size_t error_buf_size) {
    CPVec after_latex;
    if (latex) {
        apply_latex_replacements(raw_text, &after_latex);
    } else {
        cpvec_init(&after_latex);
        for (size_t i = 0; i < raw_text->len; i++) cpvec_push(&after_latex, raw_text->data[i]);
    }

    IssueVec issues;
    find_unsupported_chars(&after_latex, &issues);
    if (issues.len > 0) {
        if (error_buf) format_unsupported_error(&issues, error_buf, error_buf_size);
        free(issues.data);
        cpvec_free(&after_latex);
        return false;
    }
    free(issues.data);

    CPVec formatted;
    apply_hibview_format(&after_latex, &formatted);
    cpvec_free(&after_latex);

    uint8_t *ti_codes = malloc(formatted.len > 0 ? formatted.len : 1);
    if (!ti_codes) {
        if (error_buf) snprintf(error_buf, error_buf_size, "out of memory");
        cpvec_free(&formatted);
        return false;
    }
    uint32_t checksum;
    encode_content(&formatted, ti_codes, &checksum);

    assemble_ti_file(ti_codes, formatted.len, checksum, var_name, folder_name, comment,
                      store_type, out);

    free(ti_codes);
    cpvec_free(&formatted);
    return true;
}

/* ==================================== CLI ====================================
 * Compiled out entirely when building the WASM bridge (ti_writer_wasm.c
 * defines TI_WRITER_NO_MAIN before #include-ing this file) -- argv parsing
 * and real file I/O don't apply in a browser. */
#ifndef TI_WRITER_NO_MAIN

static void print_usage(const char *prog) {
    fprintf(stderr,
            "usage: %s <input.txt> <VARNAME> [options]\n"
            "\n"
            "Convert a .txt file into a TI-89/92 .89t variable file\n"
            "(byte-for-byte compatible with wordrider).\n"
            "\n"
            "options:\n"
            "  -o, --output PATH     output .89t path (default: <VARNAME>.89t next to the input file)\n"
            "  --folder NAME         TI folder name (default: none)\n"
            "  --comment TEXT        comment stored in the file header (default: none)\n"
            "  --store-type TYPE     one of ram, locked, archive (default: ram)\n"
            "  --encoding ENC        input file encoding: utf-8 or latin-1 (default: utf-8)\n"
            "  --no-latex            disable LaTeX-command substitution (e.g. \\alpha -> alpha symbol)\n"
            "  -h, --help            show this help message and exit\n",
            prog);
}

static bool streq(const char *a, const char *b) { return strcmp(a, b) == 0; }

static char *xstrdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (!p) {
        fprintf(stderr, "error: out of memory\n");
        exit(1);
    }
    memcpy(p, s, n);
    return p;
}

/* Accepts "--flag value" or "--flag=value". Returns NULL and leaves *i
 * unchanged if `arg` isn't `flag` in either form. Otherwise advances *i
 * past the consumed argument(s). */
static const char *match_flag_value(int argc, char **argv, int *i, const char *flag) {
    const char *arg = argv[*i];
    size_t flag_len = strlen(flag);
    if (streq(arg, flag)) {
        if (*i + 1 >= argc) {
            fprintf(stderr, "error: %s requires a value\n", flag);
            exit(2);
        }
        (*i)++;
        return argv[*i];
    }
    if (strncmp(arg, flag, flag_len) == 0 && arg[flag_len] == '=') {
        return arg + flag_len + 1;
    }
    return NULL;
}

int main(int argc, char **argv) {
    const char *input_path = NULL;
    const char *varname = NULL;
    const char *output_path = NULL;
    const char *folder = "";
    const char *comment = "";
    const char *store_type_str = "ram";
    const char *encoding = "utf-8";
    bool latex = true;

    for (int i = 1; i < argc; i++) {
        const char *v;
        if (streq(argv[i], "-h") || streq(argv[i], "--help")) {
            print_usage(argv[0]);
            return 0;
        } else if (streq(argv[i], "--no-latex")) {
            latex = false;
        } else if ((v = match_flag_value(argc, argv, &i, "-o")) ||
                   (v = match_flag_value(argc, argv, &i, "--output"))) {
            output_path = v;
        } else if ((v = match_flag_value(argc, argv, &i, "--folder"))) {
            folder = v;
        } else if ((v = match_flag_value(argc, argv, &i, "--comment"))) {
            comment = v;
        } else if ((v = match_flag_value(argc, argv, &i, "--store-type"))) {
            store_type_str = v;
        } else if ((v = match_flag_value(argc, argv, &i, "--encoding"))) {
            encoding = v;
        } else if (argv[i][0] == '-' && strlen(argv[i]) > 1) {
            fprintf(stderr, "error: unrecognized argument: %s\n", argv[i]);
            print_usage(argv[0]);
            return 2;
        } else if (!input_path) {
            input_path = argv[i];
        } else if (!varname) {
            varname = argv[i];
        } else {
            fprintf(stderr, "error: unexpected argument: %s\n", argv[i]);
            print_usage(argv[0]);
            return 2;
        }
    }

    if (!input_path || !varname) {
        print_usage(argv[0]);
        return 2;
    }

    uint8_t store_type;
    if (streq(store_type_str, "ram")) {
        store_type = STORE_RAM;
    } else if (streq(store_type_str, "locked")) {
        store_type = STORE_RAM_LOCKED;
    } else if (streq(store_type_str, "archive")) {
        store_type = STORE_ARCHIVE;
    } else {
        fprintf(stderr, "error: --store-type must be one of ram, locked, archive\n");
        return 2;
    }

    bool use_latin1;
    if (streq(encoding, "utf-8") || streq(encoding, "utf8")) {
        use_latin1 = false;
    } else if (streq(encoding, "latin-1") || streq(encoding, "latin1") ||
               streq(encoding, "iso-8859-1")) {
        use_latin1 = true;
    } else {
        fprintf(stderr, "error: --encoding must be utf-8 or latin-1\n");
        return 2;
    }

    FILE *f = fopen(input_path, "rb");
    if (!f) {
        fprintf(stderr, "error: could not open %s: %s\n", input_path, strerror(errno));
        return 1;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fprintf(stderr, "error: could not read %s\n", input_path);
        fclose(f);
        return 1;
    }
    long fsize = ftell(f);
    if (fsize < 0) {
        fprintf(stderr, "error: could not read %s\n", input_path);
        fclose(f);
        return 1;
    }
    rewind(f);
    unsigned char *raw = malloc((size_t)fsize > 0 ? (size_t)fsize : 1);
    if (!raw) {
        fprintf(stderr, "error: out of memory\n");
        fclose(f);
        return 1;
    }
    size_t nread = fread(raw, 1, (size_t)fsize, f);
    fclose(f);
    if (nread != (size_t)fsize) {
        fprintf(stderr, "error: failed to read %s\n", input_path);
        free(raw);
        return 1;
    }

    CPVec text;
    cpvec_init(&text);
    if (use_latin1) {
        latin1_decode(raw, (size_t)fsize, &text);
    } else {
        size_t bad_pos;
        if (!utf8_decode(raw, (size_t)fsize, &text, &bad_pos)) {
            fprintf(stderr, "error: %s is not valid UTF-8 (invalid byte at offset %zu)\n",
                    input_path, bad_pos);
            free(raw);
            cpvec_free(&text);
            return 1;
        }
    }
    free(raw);

    ByteBuf data;
    char error_msg[8192];
    bool ok = build_ti_file(&text, varname, folder, comment, store_type, latex, &data, error_msg,
                             sizeof error_msg);
    cpvec_free(&text);
    if (!ok) {
        fprintf(stderr, "error: %s", error_msg);
        return 1;
    }

    char *final_output = NULL;
    if (output_path) {
        final_output = xstrdup(output_path);
    } else {
        const char *slash = strrchr(input_path, '/');
        size_t dir_len = slash ? (size_t)(slash - input_path) + 1 : 0;
        size_t needed = dir_len + strlen(varname) + strlen(".89t") + 1;
        final_output = malloc(needed);
        memcpy(final_output, input_path, dir_len);
        strcpy(final_output + dir_len, varname);
        strcat(final_output, ".89t");
    }

    FILE *out = fopen(final_output, "wb");
    if (!out) {
        fprintf(stderr, "error: could not write %s\n", final_output);
        free(final_output);
        free(data.data);
        return 1;
    }
    fwrite(data.data, 1, data.len, out);
    fclose(out);
    printf("Wrote %s (%zu bytes)\n", final_output, data.len);

    free(final_output);
    free(data.data);
    return 0;
}

#endif /* TI_WRITER_NO_MAIN */
