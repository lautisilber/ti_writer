// test_wasm.mjs - test suite for the compiled WASM build.
//
// Uses only Node.js built-ins (fs, path, url, assert) against the already-
// committed docs/ti_writer.wasm + docs/ti_writer.js -- no npm packages, no
// browser. Node is already required to build the WASM module in the first
// place (via Emscripten), so this adds no new tooling.
//
// If ti_writer.c or ti_writer_wasm.c changed, rebuild docs/ti_writer.wasm
// first (see README.md's "WebAssembly target" section) -- this suite tests
// the committed build artifacts directly, not the C source.
//
// Run (from the repo root): node tests/test_wasm.mjs

import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import TiWriterModule from "../docs/ti_writer.js";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const FIXTURES = path.join(__dirname, "fixtures");

// docs/ti_writer.js is built with -sENVIRONMENT=web, so it loads the .wasm
// via fetch() -- which doesn't resolve local files under plain Node. We
// don't want a Node-specific build (that would mean testing a different
// artifact than what's actually deployed), so instead we hand the module
// its bytes directly via Emscripten's instantiateWasm hook, which is the
// officially supported way to override loading in a custom environment.
const wasmBytes = fs.readFileSync(path.join(__dirname, "..", "docs", "ti_writer.wasm"));
const Module = await TiWriterModule({
  instantiateWasm(imports, successCallback) {
    WebAssembly.instantiate(wasmBytes, imports).then((result) =>
      successCallback(result.instance, result.module)
    );
    return {};
  },
});
const build = Module.cwrap("wasm_build_ti_file", "number", [
  "number", "number", "number", "string", "string", "string", "number", "number", "number",
  "number", "number",
]);
const lastError = Module.cwrap("wasm_last_error", "string", []);
const STORE = {
  ram: Module.ccall("wasm_store_ram", "number", [], []),
  locked: Module.ccall("wasm_store_locked", "number", [], []),
  archive: Module.ccall("wasm_store_archive", "number", [], []),
};

function buildTiFile(
  text, varName, folder = "", comment = "", storeType = STORE.ram, latex = true,
  asciiFold = true, asciiFoldAlways = false
) {
  const inputBytes = new TextEncoder().encode(text);
  const inputPtr = Module._malloc(inputBytes.length || 1);
  Module.HEAPU8.set(inputBytes, inputPtr);
  const outLenPtr = Module._malloc(4);

  const resultPtr = build(
    inputPtr, inputBytes.length, 0, varName, folder, comment, storeType,
    latex ? 1 : 0, asciiFold ? 1 : 0, asciiFoldAlways ? 1 : 0, outLenPtr
  );
  Module._free(inputPtr);

  if (resultPtr === 0) {
    const message = lastError();
    Module._free(outLenPtr);
    throw new Error(message);
  }
  const outLen = Module.HEAPU32[outLenPtr / 4];
  Module._free(outLenPtr);
  const bytes = Buffer.from(Module.HEAPU8.slice(resultPtr, resultPtr + outLen));
  Module._free(resultPtr);
  return bytes;
}

// Strips header, length4/start-of-text prefix, and end-marker+checksum
// suffix -- mirrors content_body() in the Python/C test suites.
function contentBody(bytes) {
  return bytes.subarray(84 + 4 + 2, bytes.length - 4);
}

let passed = 0;
let failed = 0;
function test(name, fn) {
  try {
    fn();
    passed++;
    console.log(`ok   ${name}`);
  } catch (err) {
    failed++;
    console.log(`FAIL ${name}: ${err.message}`);
  }
}

test("matches WordRider reference fixture byte-for-byte", () => {
  const text = fs.readFileSync(path.join(FIXTURES, "test.txt"), "utf-8");
  const expected = fs.readFileSync(path.join(FIXTURES, "test1.89t"));
  const got = buildTiFile(text, "test1", "main", "generated_by_WordRider", STORE.ram, true);
  assert.deepEqual(got, expected);
});

test("LaTeX substitution: \\pm, \\div, \\Sigma/\\sum share a byte", () => {
  const got = buildTiFile("\\pm \\div \\Sigma \\sum", "T");
  const body = contentBody(got);
  assert.deepEqual([...body], [0x20, 177, 0x20, 247, 0x20, 142, 0x20, 142]);
});

test("\\d does not collide with \\delta", () => {
  assert.deepEqual([...contentBody(buildTiFile("\\d", "T"))], [0x20, 188]);
  assert.deepEqual([...contentBody(buildTiFile("\\delta", "T"))], [0x20, 133]);
});

test("--no-latex equivalent leaves commands literal", () => {
  const got = buildTiFile("\\alpha", "T", "", "", STORE.ram, false);
  assert.deepEqual(contentBody(got), Buffer.from(" \\alpha"));
});

test("unrecognized command passes through literally", () => {
  const got = buildTiFile("\\to", "T");
  assert.deepEqual(contentBody(got), Buffer.from(" \\to"));
});

test("unsupported character throws with line/col in the message", () => {
  assert.throws(() => buildTiFile("hello 中 world", "T"), /line 1, col 7/);
});

test("astral character (symbols.txt's \\d target) is unsupported", () => {
  assert.throws(() => buildTiFile("\u{1D451}", "T"), /cannot be encoded/);
});

test("hibView blank-line formatting matches the CLI (multiple trailing blank lines)", () => {
  const got = buildTiFile("abc\n\n\n", "T");
  assert.deepEqual(contentBody(got), Buffer.from(" abc\r \r "));
});

test("folder/comment/varname are truncated and zero-padded in the header", () => {
  const got = buildTiFile("x", "VERYLONGNAME", "F", "C");
  assert.deepEqual(got.subarray(10, 18), Buffer.concat([Buffer.from("F"), Buffer.alloc(7)]));
  assert.deepEqual(got.subarray(18, 58), Buffer.concat([Buffer.from("C"), Buffer.alloc(39)]));
  assert.deepEqual(got.subarray(64, 72), Buffer.from("VERYLONG"));
});

test("store type byte reflects the requested option", () => {
  assert.equal(buildTiFile("x", "T", "", "", STORE.ram)[73], STORE.ram);
  assert.equal(buildTiFile("x", "T", "", "", STORE.locked)[73], STORE.locked);
  assert.equal(buildTiFile("x", "T", "", "", STORE.archive)[73], STORE.archive);
});

test("ASCII fold: fallback mode leaves an already-mapped accented char untouched", () => {
  const got = buildTiFile("á", "T"); // 'á', maps to TI byte 225
  assert.deepEqual([...contentBody(got)], [0x20, 225]);
});

test("ASCII fold: fallback mode rescues an unmapped accented char", () => {
  const got = buildTiFile("č", "T"); // 'č', no TI charset mapping
  assert.deepEqual(contentBody(got), Buffer.from(" c"));
});

test("ASCII fold: disabling it restores the unsupported-character error", () => {
  assert.throws(() => buildTiFile("č", "T", "", "", STORE.ram, true, false), /cannot be encoded/);
});

test("ASCII fold: always mode overrides an existing mapping", () => {
  const got = buildTiFile("á", "T", "", "", STORE.ram, true, true, true); // 'á' -> 'a'
  assert.deepEqual(contentBody(got), Buffer.from(" a"));
});

test("ASCII fold: astral characters are still unsupported even with always mode", () => {
  assert.throws(
    () => buildTiFile("\u{1D451}", "T", "", "", STORE.ram, true, true, true),
    /cannot be encoded/
  );
});

console.log(`\n${passed}/${passed + failed} tests passed`);
process.exit(failed > 0 ? 1 : 0);
