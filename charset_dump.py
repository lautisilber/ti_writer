#!/usr/bin/env python3
"""
charset_dump - generate a .89t file listing every TI charset byte code in a
range, one per line labeled with its decimal value, so it can be uploaded to
a real calculator to record what glyph each code actually displays as.

Why this exists: wordrider's UNICODE2TI table has at least one confirmed
mapping bug -- Unicode U+00B1 '±' (PLUS-MINUS SIGN) maps to TI code 181,
but on real TI-89 Titanium hardware that code renders as '÷' (DIVISION SIGN)
instead. Before trusting the inherited table for new symbol mappings (e.g.
the LaTeX-command feature), we need ground truth for each byte code rather
than assuming the Unicode table is correct.

Usage:
    python3 charset_dump.py [--start N] [--end N] [-o OUTPUT] [VARNAME]

Upload the resulting file with webtilp/TiLP, open it on the calculator, and
note which glyph each numbered line shows.
"""
import argparse
from pathlib import Path

from ti_writer import STORE_TYPES, _assemble_ti_file


def build_dump_codes(start: int, end: int) -> list:
    codes = []
    for i, byte in enumerate(range(start, end + 1)):
        if i > 0:
            codes.append(0x0D)  # line separator, matches hibView convention
        codes.append(0x20)  # leading space, matches hibView per-line convention
        for ch in f"{byte}: ":
            codes.append(ord(ch))
        codes.append(byte)
    return codes


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "varname", nargs="?", default="CHARSET", help="TI variable name (default: CHARSET)"
    )
    parser.add_argument("-o", "--output", type=Path, default=None, help="output .89t path")
    parser.add_argument("--folder", default="", help="TI folder name (default: none)")
    parser.add_argument("--comment", default="charset dump", help="comment stored in the header")
    parser.add_argument(
        "--store-type",
        choices=sorted(STORE_TYPES),
        default="archive",
        help="variable storage type (default: archive, since some calculators reject "
        "RAM-stored text variables)",
    )
    parser.add_argument("--start", type=int, default=128, help="first byte code (default: 128)")
    parser.add_argument("--end", type=int, default=255, help="last byte code, inclusive (default: 255)")
    args = parser.parse_args()

    if not (0 <= args.start <= args.end <= 255):
        parser.error("--start/--end must satisfy 0 <= start <= end <= 255")

    codes = build_dump_codes(args.start, args.end)
    data = _assemble_ti_file(
        codes,
        args.varname,
        folder_name=args.folder,
        comment=args.comment,
        store_type=STORE_TYPES[args.store_type],
    )

    output_path = args.output or Path(f"{args.varname}.89t")
    output_path.write_bytes(data)
    print(f"Wrote {output_path} ({len(data)} bytes) covering codes {args.start}-{args.end}")


if __name__ == "__main__":
    main()
