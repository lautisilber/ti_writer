/*
 * ti_writer_wasm.c - WebAssembly bridge for ti_writer.c.
 *
 * Exposes a small function-call API a browser can drive directly, instead
 * of ti_writer.c's argv/file-based CLI (which doesn't make sense without a
 * real filesystem). All the actual format logic -- charset table, hibView
 * formatting, LaTeX substitution, checksum/header assembly -- lives
 * unchanged in ti_writer.c; this file only adds the glue.
 *
 * Build:
 *   emcc ti_writer_wasm.c -O2 \
 *     -sMODULARIZE=1 -sEXPORT_NAME=TiWriterModule \
 *     -sEXPORTED_FUNCTIONS=_wasm_build_ti_file,_wasm_last_error,_wasm_free_buffer,_wasm_store_ram,_wasm_store_locked,_wasm_store_archive,_malloc,_free \
 *     -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPU32,ccall,cwrap,UTF8ToString \
 *     -sALLOW_MEMORY_GROWTH=1 -sFILESYSTEM=0 -sENVIRONMENT=web \
 *     -o ti_writer.js
 *
 * Produces ti_writer.js (loader/glue) + ti_writer.wasm (~29KB). Verified
 * against tests/fixtures/test1.89t and cross-checked against the CLI's
 * LaTeX substitution and unsupported-character error paths -- see
 * README.md for how to call it from a page once the UI exists.
 */
#include <emscripten.h>

#define TI_WRITER_NO_MAIN
#include "ti_writer.c"

static char g_error_buf[8192];

/* Converts `input` (input_len bytes, UTF-8 unless input_is_latin1 is
 * nonzero) into a .89t file. On success, returns a pointer to a
 * malloc'd buffer of *out_len bytes -- the caller must free it via
 * wasm_free_buffer(). On failure, returns NULL, sets *out_len to 0, and
 * the error message is available via wasm_last_error(). */
EMSCRIPTEN_KEEPALIVE
unsigned char *wasm_build_ti_file(const unsigned char *input, int input_len,
                                   int input_is_latin1, const char *var_name,
                                   const char *folder_name, const char *comment,
                                   int store_type, int latex_enabled, int *out_len) {
    g_error_buf[0] = '\0';
    *out_len = 0;

    CPVec text;
    cpvec_init(&text);
    if (input_is_latin1) {
        latin1_decode(input, (size_t)input_len, &text);
    } else {
        size_t bad_pos;
        if (!utf8_decode(input, (size_t)input_len, &text, &bad_pos)) {
            snprintf(g_error_buf, sizeof g_error_buf,
                     "input is not valid UTF-8 (invalid byte at offset %zu)", bad_pos);
            cpvec_free(&text);
            return NULL;
        }
    }

    /* ascii_fold is on (fallback mode) with ascii_fold_always off, matching
     * the CLI's defaults -- not yet exposed as a separate JS-facing option. */
    ByteBuf data;
    bool ok = build_ti_file(&text, var_name, folder_name, comment, (uint8_t)store_type,
                             latex_enabled != 0, true, false, &data, g_error_buf,
                             sizeof g_error_buf);
    cpvec_free(&text);
    if (!ok) {
        return NULL;
    }

    *out_len = (int)data.len;
    return data.data;
}

/* Message from the most recent failed wasm_build_ti_file call. Owned by
 * this module; valid until the next call. */
EMSCRIPTEN_KEEPALIVE
const char *wasm_last_error(void) { return g_error_buf; }

/* Frees a buffer returned by wasm_build_ti_file. */
EMSCRIPTEN_KEEPALIVE
void wasm_free_buffer(unsigned char *ptr) { free(ptr); }

/* Store-type constants, exported so JS doesn't need to hardcode them. */
EMSCRIPTEN_KEEPALIVE
int wasm_store_ram(void) { return STORE_RAM; }
EMSCRIPTEN_KEEPALIVE
int wasm_store_locked(void) { return STORE_RAM_LOCKED; }
EMSCRIPTEN_KEEPALIVE
int wasm_store_archive(void) { return STORE_ARCHIVE; }
