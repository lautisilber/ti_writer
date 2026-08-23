# ti_writer

Convert a plain `.txt` file into a `.89t` TI text variable, ready to transfer to a
TI-89 (Titanium)/TI-92 Plus calculator with a tool like
[webtilp](https://tiplanet.org/scripts/webtilibs/webtilp.html) or
[TiLP](https://github.com/debrouxl/tilp_and_gfm).

No text editor, no GUI, no dependencies — just a single Python script that produces
files byte-for-byte identical to [WordRider](https://wordrider.net)'s output.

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

### Example

```sh
python3 ti_writer.py notes.txt NOTES --folder main --comment "my notes"
# -> Wrote notes/NOTES.89t (183 bytes)
```

Then upload the resulting `.89t` file to your calculator with webtilp/TiLP.

## Unsupported characters

The TI-89/92 charset only covers a specific set of Latin-1/Windows-1252-ish
characters (plus the usual ASCII range). If the input file contains a character
`ti_writer` can't map to that charset, it fails loudly instead of silently writing
a corrupted variable:

```
error: input contains 1 character(s) that cannot be encoded for the TI charset:
  line 1, col 7: '中' (U+4E2D) - no TI charset mapping for this character
```

## Credits

The `.89t` binary format (header layout, checksum, and the Unicode→TI charset
table) was reverse-engineered from and ported from
[WordRider](https://wordrider.net) by Ladislav Vitasek, licensed under the
GPL-2.0. `ti_writer` is an independent, from-scratch Python implementation that
targets the same output format.
