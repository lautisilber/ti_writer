# ti_writer

Convert a plain `.txt` file into a `.89t` TI text variable, ready to transfer to a
TI-89 (Titanium)/TI-92 Plus calculator with a tool like
[webtilp](https://tiplanet.org/scripts/webtilibs/webtilp.html) or
[TiLP](https://github.com/debrouxl/tilp_and_gfm).

No text editor, no GUI, no dependencies — just a single Python script that produces
files byte-for-byte identical to [WordRider](https://wordrider.net)'s output. A
single-file C port (`ti_writer.c`) is also available with an identical CLI and
byte-for-byte identical output — see [C version](#c-version) below.

## Web version

`docs/` contains a static, no-backend web UI (plain HTML/CSS/JS) that runs the
same conversion entirely client-side via the [WebAssembly build](#webassembly-target)
— nothing is uploaded anywhere, so hosting it costs nothing beyond serving static
files. It's built to be served directly by GitHub Pages with no build step of
its own: `docs/ti_writer.wasm` and `docs/ti_writer.js` are committed pre-built.

Enabled at **Settings → Pages → Source: Deploy from a branch → Branch: `main`,
folder: `/docs`**, live at `https://<username>.github.io/<repo>/`.
You can visit [this](https://lautisilber.github.io/ti_writer/) live version.

If you change `ti_writer_wasm.c` or `ti_writer.c` and push to `main`, CI
rebuilds `docs/ti_writer.wasm`/`.js` and commits the result automatically
(see [CI](#ci)) — you don't need to rebuild by hand unless you're testing
locally before pushing.

## Why

WordRider is a full text editor for TI-89/92 calculators that, among other things,
can export documents as `.89t` variable files readable by
[hibView](https://www.hibnet.org/attic/ti/hibview/). `ti_writer` reimplements just
that export step in Python, so you can script `.txt` → `.89t` conversion without
running a Java word processor.

## Usage

```sh
python3 ti_writer.py <input.txt> <VARNAME>
```

This writes `<VARNAME>.89t` next to `input.txt`. `VARNAME` is the name the file
will show up under on the calculator; TI variable names are limited to 8 ASCII
characters, so longer names are silently truncated (matching WordRider's own
behavior).

### Options

| Flag | Default | Description |
|---|---|---|
| `-o`, `--output` | `<VARNAME>.89t` next to the input file | Explicit output path |
| `--folder` | *(none)* | TI folder name to store the variable in |
| `--comment` | *(none)* | Comment stored in the file header |
| `--store-type` | `ram` | One of `ram`, `locked`, `archive` |
| `--encoding` | `utf-8` | Text encoding to read the input file with |
| `--no-latex` | *(off)* | Disable LaTeX-command substitution (see below) |
| `--no-ascii-fold` | *(off)* | Disable folding unmapped accented characters to ASCII (see below) |
| `--ascii-fold-always` | *(off)* | Fold every accented character to ASCII, even ones already supported |

### Example

```sh
python3 ti_writer.py notes.txt NOTES --folder main --comment "my notes"
# -> Wrote notes/NOTES.89t (183 bytes)
```

Then upload the resulting `.89t` file to your calculator with webtilp/TiLP.

## LaTeX symbol substitution

By default, `ti_writer` also replaces a set of LaTeX-style commands with their
TI charset symbol before encoding, so you can write `\alpha`, `\pm`, etc. directly
in your `.txt` source. Pass `--no-latex` to disable this and keep the literal
backslash text instead.

These mappings are **not** derived from the general Unicode→TI charset table
(WordRider's own text editor doesn't use it for its Greek/math symbol picker
either — see [Credits](#credits)). Each byte below was independently confirmed
by dumping every TI charset code to a real TI-89 Titanium and reading the
result off the screen; WordRider's own choice turned out to be wrong for two
of them (`\pm` and `\sum`, noted below).

| Command | Character | TI byte | Command | Character | TI byte |
|---|---|---|---|---|---|
| `\alpha` | α | 128 | `\phi` | ϕ | 145 |
| `\beta` | β | 129 | `\psi` | ψ | 146 |
| `\Gamma` | Γ | 130 | `\Omega` | Ω | 147 |
| `\gamma` | γ | 131 | `\omega` | ω | 148 |
| `\Delta` | Δ | 132 | `\Epsilon` | Ε | 149 |
| `\delta` | δ | 133 | `\Pi` | ∏ | 139 |
| `\epsilon` | ε | 134 | `\Sigma`, `\sum` | Σ | 142 |
| `\zeta` | ζ | 135 | `\sqrt` | √ | 168 |
| `\theta` | θ | 136 | `\int` | ∫ | 189 |
| `\lambda` | λ | 137 | `\infty` | ∞ | 190 |
| `\mu` | µ | 181 | `\le` | ≤ | 156 |
| `\xi` | ξ | 138 | `\ge` | ≥ | 158 |
| `\pi` | π | 140 | `\neq` | ≠ | 157 |
| `\rho` | ρ | 141 | `\ll` | « | 171 |
| `\sigma` | σ | 143 | `\gg` | ≫ | 187 |
| `\tau` | τ | 144 | `\pm` | ± | 177 |
| `\d` | 𝑑 (italic d) | 188 | `\div` | ÷ | 247 |

Notes on the two symbols where WordRider itself got the byte wrong:
- `\pm`: WordRider's editor writes byte 247 for `±`, but 247 actually renders
  as `÷` on hardware. The real `±` is byte 177, which `\pm` now uses instead.
  Byte 247 is now used for `\div`.
- `\sum`: WordRider's editor writes byte 188 for the "sum" Σ, but 188 actually
  renders as an italic "d" (not Σ) on hardware — which is coincidentally
  exactly what `\d` needs, since its literal Unicode target (U+1D451) has no
  TI charset representation at all. `\sum` now points at the same (confirmed)
  byte as `\Sigma`, since no distinct "sum operator" glyph was found.

`\to` (→) and `\in` (∈) are intentionally unsupported. WordRider's own bytes
for these (22 and 31) sit in the 0-31 control-code range, which doesn't
render as visible text on real hardware at all (a dump of that range showed
nothing) — so there's no usable TI byte for either symbol.

## Unsupported characters

The TI-89/92 charset only covers a specific set of Latin-1/Windows-1252-ish
characters (plus the usual ASCII range). If the input file contains a character
`ti_writer` can't map to that charset, it fails loudly instead of silently writing
a corrupted variable:

```
error: input contains 1 character(s) that cannot be encoded for the TI charset:
  line 1, col 7: '中' (U+4E2D) - no TI charset mapping for this character
```

## ASCII folding

The TI charset (see [Unsupported characters](#unsupported-characters) above)
covers the full Latin-1 Supplement, so common accented letters like `á`, `ñ`,
`ü`, `ç` already have a real TI byte and render as-is. Plenty of other
accented Latin letters don't, though — Czech `č`, Polish `ł`, Turkish `ğ`,
Vietnamese tone marks, and so on — and those would otherwise fail with an
`UnsupportedCharacterError`.

By default, `ti_writer` folds those *unmapped* accented characters down to
their plain-ASCII base letter (`č` → `c`) as a fallback, purely so a stray
character from a language the TI charset doesn't cover doesn't blow up the
whole conversion. It never touches a character that already has a real TI
byte. Pass `--no-ascii-fold` to disable this and get the old strict
behavior back.

`--ascii-fold-always` goes further and folds *every* accented character it
can, even ones the TI charset already supports — so `á` becomes `a` instead
of the accented glyph. This is opt-in, off by default.

Folding is best-effort: it's driven by each character's canonical Unicode
decomposition (`á` decomposes to `a` + a combining accent, which gets
stripped), so it only fires for characters that actually *are* an ASCII
letter plus decoration. Characters with no such decomposition (e.g. CJK
text) are unaffected and still raise `UnsupportedCharacterError` as before.
Astral characters (outside the Basic Multilingual Plane) are also left
untouched, so they keep hitting the BMP check documented above rather than
being silently folded away.

`ti_writer.py` computes folds dynamically via Python's `unicodedata`
(`NFKD` decomposition), so it covers all of Unicode. `ti_writer.c` has no
Unicode database to draw on, so its fold table is a frozen snapshot
generated the same way — every codepoint in `[0x00C0, 0x2100)` (Latin-1
Supplement through Latin Extended Additional/Vietnamese) whose `NFKD`
decomposition reduces to a single ASCII letter:

```python
import unicodedata

def fold(cp):
    ch = chr(cp)
    decomposed = unicodedata.normalize("NFKD", ch)
    base = "".join(c for c in decomposed if not unicodedata.combining(c))
    if len(base) == 1 and ord(base) < 128 and base != ch:
        return base
    return None
```

The web version exposes both as checkboxes ("Fold unsupported accented
characters to ASCII" and "Always fold accents, even supported ones"),
mirroring `--no-ascii-fold` and `--ascii-fold-always`.

## C version

`ti_writer.c` is a single-file C port with the same CLI surface (`--folder`,
`--comment`, `--store-type`, `--no-latex`, etc.) and byte-for-byte identical
output to `ti_writer.py`, verified against the same WordRider reference
fixtures plus a differential test suite comparing both implementations
directly against each other (multi-line text, blank-line edge cases, LaTeX
substitution, Latin-1 supplement characters, and truncation/store-type
options all match). It has no dependencies beyond the C standard library.

Build:

```sh
cc -O2 -Wall -Wextra -o ti_writer ti_writer.c
```

Usage is identical to the Python version:

```sh
./ti_writer notes.txt NOTES --folder main --comment "my notes"
```

One difference: `--encoding` only accepts `utf-8` (default) or `latin-1`,
rather than the full range of codecs Python's `str.decode` supports.

### WebAssembly target

`ti_writer_wasm.c` compiles the same format logic to WebAssembly for use in
a browser, with no server-side processing needed. It reuses `ti_writer.c`
directly (`#include "ti_writer.c"` with `TI_WRITER_NO_MAIN` defined, which
compiles out the CLI's argv/file-based `main()`) and adds a small bridge
function, `wasm_build_ti_file()`, that takes input bytes + options and
returns output bytes — no filesystem involved, since browsers don't have
one. Verified against the same WordRider reference fixture and the CLI's
LaTeX substitution and error-message behavior.

**Install the toolchain** (macOS, via Homebrew — this is the whole install,
no separate `emsdk` clone/activate step needed):

```sh
brew install emscripten
emcc --version   # sanity check
```

**Compile:**

```sh
emcc ti_writer_wasm.c -O2 \
  -sMODULARIZE=1 -sEXPORT_ES6=1 -sEXPORT_NAME=TiWriterModule \
  -sEXPORTED_FUNCTIONS=_wasm_build_ti_file,_wasm_last_error,_wasm_free_buffer,_wasm_store_ram,_wasm_store_locked,_wasm_store_archive,_malloc,_free \
  -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPU32,ccall,cwrap,UTF8ToString \
  -sALLOW_MEMORY_GROWTH=1 -sFILESYSTEM=0 -sENVIRONMENT=web \
  -o docs/ti_writer.js
```

Run this from the repo root -- `-o docs/ti_writer.js` matters: `docs/` is what
GitHub Pages serves, and it's what `docs/index.html`/`docs/app.js` actually
load. Running with a bare `-o ti_writer.js` instead will build fine but drop
the output in the repo root, where it does nothing for the live site (and is
gitignored, so it won't even show up in `git status`).

This produces `ti_writer.js` (a loader/glue module) and `ti_writer.wasm`
(~29KB) inside `docs/`. The page loads it with:

```js
import TiWriterModule from "./ti_writer.js";
const Module = await TiWriterModule();
```

then calls `wasm_build_ti_file` via `Module.cwrap(...)`, passing the input
bytes and options and reading the resulting `.89t` bytes back out of
`Module.HEAPU8` to hand to the user as a downloadable `Blob` -- this is
exactly what `docs/app.js` does for the live page.

## Testing

There are three test suites, one per implementation, all covering the same
ground (byte-for-byte WordRider regression, hibView blank-line edge cases,
unsupported-character detection, the full LaTeX substitution table, ASCII
folding, and header field encoding) so a bug can't hide in whichever one
wasn't checked.
None of them need anything beyond what's already required to build the
implementation they test.

### Python

```sh
python3 -m unittest discover -s tests -v
```

No dependencies required — standard library only (also runs fine under
`pytest` if you have it installed). Also covers the CLI end-to-end (default
output naming, `--no-latex`, the unsupported-character error path).

### C

```sh
cc -O2 -Wall -Wextra -o tests/test_ti_writer tests/test_ti_writer.c
./tests/test_ti_writer
```

Run from the repo root (fixture paths are relative). `tests/test_ti_writer.c`
`#include`s `ti_writer.c` directly — same `TI_WRITER_NO_MAIN` trick
`ti_writer_wasm.c` uses — so it exercises the real internal functions with
plain `assert`-style checks, no test framework. 181 checks.

### WebAssembly

```sh
node tests/test_wasm.mjs
```

Tests the already-built `docs/ti_writer.wasm`/`.js` directly (Node built-ins
only — no npm packages). If you've changed `ti_writer.c` or
`ti_writer_wasm.c`, rebuild first (see [WebAssembly target](#webassembly-target))
or this suite will just be re-checking the old binary.

### Fixture provenance

`tests/fixtures/` also documents how the LaTeX byte table was derived:
`symbols.txt` is a plain-Unicode export of a document typed in WordRider's
own editor, and `symbols.89t` is WordRider's real `.89t` output for that same
document — comparing the two reveals exactly which raw TI byte WordRider's
editor uses for each symbol (see [LaTeX symbol substitution](#latex-symbol-substitution)
for why that byte isn't always trustworthy on its own).

## CI

`.github/workflows/ci.yml` runs on every push to `main` that touches
something outside `docs/` (a push that *only* changes the static web UI
skips CI entirely — none of it is exercised by these tests), two jobs:

1. **test** — runs all three test suites above (Python, C, and the WASM
   suite against whatever `docs/ti_writer.wasm` is currently committed).
2. **build-wasm** (only if `test` passes) — rebuilds `docs/ti_writer.wasm`/`.js`
   from `ti_writer_wasm.c` with Emscripten, re-runs the WASM test suite
   against that *fresh* build as a safety check, and — only if the compiled
   output actually differs from what's committed — commits and pushes it
   back to `main` as `github-actions[bot]`.

This keeps the live Pages site in sync with the C source automatically: you
can edit `ti_writer.c` or `ti_writer_wasm.c`, push, and the deployed WASM
updates itself within a couple of minutes, without a manual rebuild step.

A couple of things worth knowing:

- The bot's push uses the default `GITHUB_TOKEN`, which GitHub deliberately
  does **not** treat as a trigger for other workflow runs — so this doesn't
  create an infinite loop of CI runs pushing to itself.
- If two pushes to `main` land close together, both `build-wasm` runs could
  race to push and the second `git push` could fail on a non-fast-forward.
  Rare for a small repo; re-running the job (or pushing again) resolves it.
  Not worth solving with retry/rebase logic unless it actually comes up.

## Credits

The `.89t` binary format (header layout, checksum, and the Unicode→TI charset
table) was reverse-engineered from and ported from
[WordRider](https://wordrider.net) by Ladislav Vitasek, licensed under the
GPL-2.0. `ti_writer` is an independent, from-scratch Python implementation that
targets the same output format.
