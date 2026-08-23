#!/usr/bin/env python3
"""
ti_writer - convert a .txt file into a .89t TI text-variable file.

Produces byte-for-byte identical output to wordrider's
net.wordrider.files.ti68kformat.TITextFileWriter, without the rest of the
word processor. See wordrider_example/ for the original Java source this
was ported from.
"""
import argparse
import struct
import sys
from pathlib import Path

FILE_HEADER = b"**TI92P*"
DATATYPE_TEXT = 0x0B

STORE_RAM = 0
STORE_RAM_LOCKED = 1
STORE_ARCHIVE = 2

STORE_TYPES = {"ram": STORE_RAM, "locked": STORE_RAM_LOCKED, "archive": STORE_ARCHIVE}

# Ported from TITextFileWriter's UNICODE2TI HashMap, same insertion order so
# duplicate keys resolve to the same final value (last write wins in both
# Java's HashMap.put and a Python dict literal).
UNICODE2TI = {}
UNICODE2TI['Ð'] = 18
UNICODE2TI['»'] = 22
UNICODE2TI['¼'] = 28
UNICODE2TI['½'] = 29
UNICODE2TI['¾'] = 30
UNICODE2TI['¿'] = 31
UNICODE2TI['€'] = 128
UNICODE2TI[''] = 129
UNICODE2TI['‚'] = 130
UNICODE2TI['ƒ'] = 131
UNICODE2TI['„'] = 132
UNICODE2TI['…'] = 133
UNICODE2TI['†'] = 134
UNICODE2TI['‡'] = 135
UNICODE2TI['ˆ'] = 136
UNICODE2TI['‰'] = 137
UNICODE2TI['Š'] = 138
UNICODE2TI['‹'] = 139
UNICODE2TI['Œ'] = 140
UNICODE2TI[''] = 141
UNICODE2TI['Ž'] = 142
UNICODE2TI[''] = 143
UNICODE2TI[''] = 144
UNICODE2TI['‘'] = 145
UNICODE2TI['’'] = 146
UNICODE2TI['“'] = 147
UNICODE2TI[''] = 129
UNICODE2TI['”'] = 148
UNICODE2TI['–'] = 149
UNICODE2TI['—'] = 150
UNICODE2TI['Æ'] = 151
UNICODE2TI['˜'] = 152
UNICODE2TI['™'] = 153
UNICODE2TI['š'] = 154
UNICODE2TI['›'] = 155
UNICODE2TI['œ'] = 156
UNICODE2TI[''] = 157
UNICODE2TI['ž'] = 158
UNICODE2TI['Ÿ'] = 159
UNICODE2TI['¡'] = 160
UNICODE2TI['¢'] = 161
UNICODE2TI['£'] = 162
UNICODE2TI['¤'] = 163
UNICODE2TI['¥'] = 164
UNICODE2TI['¦'] = 165
UNICODE2TI['|'] = 166
UNICODE2TI['§'] = 167
UNICODE2TI['§'] = 168
UNICODE2TI['¨'] = 169
UNICODE2TI['ª'] = 170
UNICODE2TI['×'] = 171
UNICODE2TI['©'] = 172
UNICODE2TI['ª'] = 173
UNICODE2TI['¨'] = 174
UNICODE2TI['«'] = 175
UNICODE2TI['¬'] = 176
UNICODE2TI['­'] = 177
UNICODE2TI['®'] = 178
UNICODE2TI['¯'] = 179
UNICODE2TI['°'] = 180
UNICODE2TI['±'] = 181
UNICODE2TI['¶'] = 182
UNICODE2TI['²'] = 183
UNICODE2TI['³'] = 184
UNICODE2TI['´'] = 185
UNICODE2TI['µ'] = 186
UNICODE2TI['Þ'] = 187
UNICODE2TI['¶'] = 188
UNICODE2TI['·'] = 189
UNICODE2TI['¸'] = 190
UNICODE2TI['¹'] = 191
UNICODE2TI['À'] = 192
UNICODE2TI['Á'] = 193
UNICODE2TI['Â'] = 194
UNICODE2TI['Ã'] = 195
UNICODE2TI['Ä'] = 196
UNICODE2TI['Å'] = 197
UNICODE2TI['æ'] = 198
UNICODE2TI['Ç'] = 199
UNICODE2TI['È'] = 200
UNICODE2TI['É'] = 201
UNICODE2TI['Ê'] = 202
UNICODE2TI['Ë'] = 203
UNICODE2TI['Í'] = 204
UNICODE2TI['Ì'] = 205
UNICODE2TI['Í'] = 206
UNICODE2TI['Ï'] = 207
UNICODE2TI['Ð'] = 18
UNICODE2TI['Ñ'] = 209
UNICODE2TI['Ò'] = 210
UNICODE2TI['Ó'] = 211
UNICODE2TI['Ô'] = 212
UNICODE2TI['Õ'] = 213
UNICODE2TI['Ö'] = 214
UNICODE2TI['x'] = 215
UNICODE2TI['Ø'] = 216
UNICODE2TI['Ù'] = 217
UNICODE2TI['Ú'] = 218
UNICODE2TI['Û'] = 219
UNICODE2TI['Ü'] = 220
UNICODE2TI['Ý'] = 221
UNICODE2TI['þ'] = 222
UNICODE2TI['ß'] = 223
UNICODE2TI['à'] = 224
UNICODE2TI['á'] = 225
UNICODE2TI['â'] = 226
UNICODE2TI['ã'] = 227
UNICODE2TI['ä'] = 228
UNICODE2TI['å'] = 229
UNICODE2TI['æ'] = 230
UNICODE2TI['ç'] = 231
UNICODE2TI['è'] = 232
UNICODE2TI['é'] = 233
UNICODE2TI['ê'] = 234
UNICODE2TI['ë'] = 235
UNICODE2TI['ì'] = 236
UNICODE2TI['í'] = 237
UNICODE2TI['î'] = 238
UNICODE2TI['ï'] = 239
UNICODE2TI['ð'] = 240
UNICODE2TI['ñ'] = 241
UNICODE2TI['ò'] = 242
UNICODE2TI['ó'] = 243
UNICODE2TI['ô'] = 244
UNICODE2TI['õ'] = 245
UNICODE2TI['ö'] = 246
UNICODE2TI['÷'] = 247
UNICODE2TI['ø'] = 248
UNICODE2TI['ù'] = 249
UNICODE2TI['ú'] = 250
UNICODE2TI['û'] = 251
UNICODE2TI['ü'] = 252
UNICODE2TI['ý'] = 253
UNICODE2TI['þ'] = 254
UNICODE2TI['ÿ'] = 255


class UnsupportedCharacterError(ValueError):
    """Raised when the input text contains characters ti_writer cannot encode
    into the TI charset (i.e. wordrider's UNICODE2TI table has no entry, or
    the character lies outside the Basic Multilingual Plane)."""

    def __init__(self, issues):
        self.issues = issues
        shown = issues[:20]
        lines = [
            f"  line {line}, col {col}: {ch!r} (U+{code:04X}) - {reason}"
            for ch, code, line, col, reason in shown
        ]
        omitted = len(issues) - len(shown)
        if omitted:
            lines.append(f"  ... and {omitted} more")
        message = (
            f"input contains {len(issues)} character(s) that cannot be encoded "
            "for the TI charset:\n" + "\n".join(lines)
        )
        super().__init__(message)


def _find_unsupported_chars(text: str):
    """Scan `text` for characters that _encode_content would mishandle.

    Any character >= U+0080 without an entry in UNICODE2TI would silently
    fall through to having its raw (wrong) low byte written. Characters
    beyond the Basic Multilingual Plane are also flagged, since wordrider
    (Java, UTF-16) would see them as a surrogate pair rather than the single
    character Python does.
    """
    issues = []
    line = 1
    col = 0
    for ch in text:
        col += 1
        code = ord(ch)
        if code > 0xFFFF:
            issues.append((ch, code, line, col, "outside the Basic Multilingual Plane"))
        elif code >= 128 and ch not in UNICODE2TI:
            issues.append((ch, code, line, col, "no TI charset mapping for this character"))
        if ch == "\n":
            line += 1
            col = 0
    return issues


def _write_string(buf: bytearray, text: str, length: int) -> None:
    """Port of TIFileWriter.writeString: ASCII-encode, truncate/zero-pad to `length` bytes."""
    data = text.encode("ascii", errors="replace")
    n = min(len(data), length)
    buf.extend(data[:n])
    buf.extend(b"\x00" * (length - n))


def _apply_hibview_line_format(text: str) -> str:
    """Reproduce wordrider's plain-text import: every line (including blank
    ones) gets a leading space, and a trailing '\\n' at EOF does not produce
    an extra empty line.

    This isn't part of TITextFileWriter itself -- it happens upstream in
    wordrider's document/import layer, which wasn't in the provided Java
    sources. Reverse-engineered by diffing ti_writer's output against a
    real wordrider-generated .t89 file (see t89_examples/).
    """
    lines = text.split("\n")
    if lines and lines[-1] == "":
        lines = lines[:-1]
    return "\n".join(" " + line for line in lines)


def _encode_content(text: str):
    """Port of the char-mapping loop in TITextFileWriter.writeContent.

    Returns (ti_codes, checksum_partial) where ti_codes is the list of
    TI charset codes (one per input character) and checksum_partial is the
    running sum contribution from those characters (full code, pre-truncation).
    """
    ti_codes = []
    checksum = 0
    for ch in text:
        code = ord(ch)
        if code >= 128:
            code = UNICODE2TI.get(ch, code)
        elif ch == "\n":
            code = ord("\r")
        checksum += code
        ti_codes.append(code)
    return ti_codes, checksum


def build_ti_file(
    text: str,
    var_name: str,
    folder_name: str = "",
    comment: str = "",
    store_type: int = STORE_RAM,
) -> bytes:
    """Build a complete .t89 file, byte-for-byte matching wordrider's TITextFileWriter."""
    issues = _find_unsupported_chars(text)
    if issues:
        raise UnsupportedCharacterError(issues)

    ti_codes, char_checksum = _encode_content(_apply_hibview_line_format(text))
    length = len(ti_codes)
    length4 = length + 4

    content = bytearray()
    content += struct.pack(">I", length4)
    content.append(0x00)
    content.append(0x01)  # start of text
    for code in ti_codes:
        content.append(code & 0xFF)
    content += struct.pack(">H", 0x00E0)  # end marker

    checksum = ((length4 & 0xFF) + ((length4 >> 8) & 0xFF) + char_checksum + 0xE0 + 0x1) & 0xFFFF

    content_file_size = 0x12 + length

    header = bytearray()
    header += FILE_HEADER
    header += struct.pack(">H", 0x0100)
    _write_string(header, folder_name, 8)
    _write_string(header, comment, 40)
    header += struct.pack(">H", 0x0100)  # number of vars = 1
    header += struct.pack(">I", 0x52000000)  # data address
    _write_string(header, var_name, 8)
    header.append(DATATYPE_TEXT)
    header.append(store_type)
    header += struct.pack(">H", 0xFF00)

    filesize = len(header) + content_file_size
    # Matches wordrider's (seemingly non-standard) byte order exactly.
    header.append(filesize & 0xFF)
    header.append((filesize >> 8) & 0xFF)
    header.append((filesize >> 24) & 0xFF)
    header.append((filesize >> 16) & 0xFF)
    header += struct.pack(">H", 0xA55A)  # separator
    header += struct.pack(">H", 0x0000)

    checksum_bytes = bytes([checksum & 0xFF, (checksum >> 8) & 0xFF])

    return bytes(header) + bytes(content) + checksum_bytes


def main() -> None:
    parser = argparse.ArgumentParser(
        description="Convert a .txt file into a TI-89/92 .89t variable file "
        "(byte-for-byte compatible with wordrider)."
    )
    parser.add_argument("input", type=Path, help="path to the input .txt file")
    parser.add_argument(
        "varname", help="TI variable name (max 8 ASCII chars; longer names are truncated)"
    )
    parser.add_argument(
        "-o",
        "--output",
        type=Path,
        default=None,
        help="output .89t path (default: <varname>.89t next to the input file)",
    )
    parser.add_argument("--folder", default="", help="TI folder name (default: none)")
    parser.add_argument(
        "--comment", default="", help="comment stored in the file header (default: none)"
    )
    parser.add_argument(
        "--store-type",
        choices=sorted(STORE_TYPES),
        default="ram",
        help="variable storage type (default: ram)",
    )
    parser.add_argument(
        "--encoding",
        default="utf-8",
        help="text encoding to read the input file with (default: utf-8)",
    )
    args = parser.parse_args()

    text = args.input.read_text(encoding=args.encoding)
    output_path = args.output or args.input.with_name(f"{args.varname}.89t")

    try:
        data = build_ti_file(
            text,
            args.varname,
            folder_name=args.folder,
            comment=args.comment,
            store_type=STORE_TYPES[args.store_type],
        )
    except UnsupportedCharacterError as e:
        print(f"error: {e}", file=sys.stderr)
        raise SystemExit(1)

    output_path.write_bytes(data)
    print(f"Wrote {output_path} ({len(data)} bytes)")


if __name__ == "__main__":
    main()
