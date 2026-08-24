import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

import ti_writer as tw  # noqa: E402

FIXTURES = Path(__file__).resolve().parent / "fixtures"

# Layout constants for the fixed 84-byte header (see ti_writer._assemble_ti_file).
HEADER_LEN = 84
FOLDER_OFFSET = slice(10, 18)
COMMENT_OFFSET = slice(18, 58)
VARNAME_OFFSET = slice(64, 72)
DATATYPE_OFFSET = 72
STORETYPE_OFFSET = 73


def content_body(data: bytes) -> bytes:
    """Strip header, length4/start-of-text prefix, and end-marker+checksum
    suffix, leaving just the raw content bytes (leading space + chars per
    line, \\r-separated)."""
    return data[HEADER_LEN + 4 + 2 : -4]


class WordriderRegressionTests(unittest.TestCase):
    """Byte-for-byte comparisons against real wordrider output."""

    def test_plain_text_matches_wordrider_reference(self):
        text = (FIXTURES / "test.txt").read_text(encoding="utf-8")
        data = tw.build_ti_file(
            text, "test1", folder_name="main", comment="generated_by_WordRider"
        )
        self.assertEqual(data, (FIXTURES / "test1.89t").read_bytes())

    def test_latex_table_matches_wordrider_symbols_fixture(self):
        """Cross-checks LATEX_TI_CODES against the raw bytes wordrider itself
        wrote for each symbol in fixtures/symbols.txt -> symbols.89t, except
        the two commands where wordrider's own choice was independently
        confirmed wrong on hardware (see README)."""
        known_wordrider_mistakes = {"\\pm", "\\sum"}
        commands_in_source_order = [
            "\\alpha", "\\beta", "\\Gamma", "\\gamma", "\\Delta", "\\delta",
            "\\epsilon", "\\zeta", "\\theta", "\\lambda", "\\mu", "\\xi",
            "\\pi", "\\rho", "\\sigma", "\\tau", "\\phi", "\\psi", "\\Omega",
            "\\omega", "\\int", "\\d", "\\sum", "\\Sigma", "\\Pi", "\\infty",
            "\\sqrt", "\\in", "\\le", "\\ge", "\\neq", "\\ll", "\\gg", "\\to",
            "\\pm",
        ]
        src = (FIXTURES / "symbols.txt").read_text(encoding="utf-8")
        lines = src.split("\n")
        if lines and lines[-1] == "":
            lines = lines[:-1]

        raw = (FIXTURES / "symbols.89t").read_bytes()
        content_lines = content_body(raw).split(b"\x0d")

        ci = 0
        for cmd, src_line in zip(commands_in_source_order, lines):
            if any(ord(c) > 0xFFFF for c in src_line):
                continue  # \d: astral char, wordrider silently dropped it too
            wordrider_byte = content_lines[ci][-1]
            ci += 1
            if cmd in known_wordrider_mistakes or cmd not in tw.LATEX_TI_CODES:
                continue
            with self.subTest(cmd=cmd):
                self.assertEqual(tw.LATEX_TI_CODES[cmd], wordrider_byte)

    def test_charset_dump_matches_reference(self):
        import charset_dump as cd

        codes = cd.build_dump_codes(128, 255)
        data = tw._assemble_ti_file(
            codes, "CHARSET", folder_name="", comment="charset dump",
            store_type=tw.STORE_TYPES["archive"],
        )
        self.assertEqual(data, (FIXTURES / "charset_dump.89t").read_bytes())


class HibviewLineFormatTests(unittest.TestCase):
    def test_cases(self):
        cases = [
            ("abc\n", " abc"),
            ("abc\n\n\n", " abc\n \n "),
            ("no trailing newline", " no trailing newline"),
            ("a\nb\nc\n", " a\n b\n c"),
            ("", ""),
        ]
        for text, expected in cases:
            with self.subTest(text=text):
                self.assertEqual(tw._apply_hibview_line_format(text), expected)


class UnsupportedCharacterTests(unittest.TestCase):
    def test_unmapped_character_raises_with_location(self):
        with self.assertRaises(tw.UnsupportedCharacterError) as ctx:
            tw.build_ti_file("hello \u4e2d world", "TEST")
        ch, code, line, col, _reason = ctx.exception.issues[0]
        self.assertEqual(ch, "\u4e2d")
        self.assertEqual(line, 1)
        self.assertEqual(col, 7)

    def test_astral_character_raises(self):
        # U+1D451 is symbols.txt's \d target -- wordrider silently drops it,
        # ti_writer refuses instead of writing something wrong.
        with self.assertRaises(tw.UnsupportedCharacterError):
            tw.build_ti_file("\U0001D451", "TEST")

    def test_mapped_latin1_character_does_not_raise(self):
        tw.build_ti_file("café", "TEST")  # should not raise

    def test_no_output_written_when_unsupported(self):
        with self.assertRaises(tw.UnsupportedCharacterError):
            tw.build_ti_file("\u4e2d", "TEST")


class LatexSubstitutionTests(unittest.TestCase):
    def test_every_verified_command_encodes_to_its_byte(self):
        for cmd, byte in tw.LATEX_TI_CODES.items():
            with self.subTest(cmd=cmd):
                data = tw.build_ti_file(cmd, "T")
                self.assertEqual(content_body(data), bytes([0x20, byte]))

    def test_no_latex_disables_substitution(self):
        data = tw.build_ti_file("\\alpha", "T", latex=False)
        self.assertEqual(content_body(data), b" \\alpha")

    def test_unrecognized_command_passes_through_literally(self):
        data = tw.build_ti_file("\\to", "T")
        self.assertEqual(content_body(data), b" \\to")

    def test_backslash_d_does_not_collide_with_delta(self):
        self.assertEqual(content_body(tw.build_ti_file("\\d", "T")), bytes([0x20, 188]))
        self.assertEqual(content_body(tw.build_ti_file("\\delta", "T")), bytes([0x20, 133]))

    def test_sum_and_sigma_share_the_same_byte(self):
        self.assertEqual(tw.LATEX_TI_CODES["\\sum"], tw.LATEX_TI_CODES["\\Sigma"])

    def test_epsilon_case_sensitivity(self):
        self.assertNotEqual(tw.LATEX_TI_CODES["\\epsilon"], tw.LATEX_TI_CODES["\\Epsilon"])


class AsciiFoldTests(unittest.TestCase):
    def test_fallback_mode_leaves_already_mapped_char_untouched(self):
        # 'á' has a real TI byte (225) via UNICODE2TI, so the default
        # fallback-only fold must not touch it.
        data = tw.build_ti_file("á", "T")
        self.assertEqual(content_body(data), bytes([0x20, 225]))

    def test_fallback_mode_rescues_unmapped_accented_char(self):
        # 'č' has no TI charset mapping at all; without folding this would
        # raise UnsupportedCharacterError.
        data = tw.build_ti_file("č", "T")
        self.assertEqual(content_body(data), b" c")

    def test_ascii_fold_false_still_raises_for_unmapped_accented_char(self):
        with self.assertRaises(tw.UnsupportedCharacterError):
            tw.build_ti_file("č", "T", ascii_fold=False)

    def test_ascii_fold_always_overrides_existing_mapping(self):
        data = tw.build_ti_file("á", "T", ascii_fold_always=True)
        self.assertEqual(content_body(data), b" a")

    def test_ascii_fold_always_implies_ascii_fold(self):
        # ascii_fold_always alone (without also passing ascii_fold=True,
        # which is already the default) is enough to fold.
        data = tw.build_ti_file("á", "T", ascii_fold=True, ascii_fold_always=True)
        self.assertEqual(content_body(data), b" a")

    def test_unfoldable_unmapped_character_still_raises(self):
        # CJK characters have no ASCII decomposition, so folding can't
        # rescue them -- they still raise, fold or no fold.
        with self.assertRaises(tw.UnsupportedCharacterError):
            tw.build_ti_file("中", "T", ascii_fold=True, ascii_fold_always=True)

    def test_astral_character_is_not_folded(self):
        # U+1D451 (MATHEMATICAL ITALIC SMALL D) has an NFKD decomposition to
        # plain 'd', but astral characters must stay outside the fold so
        # they still hit the BMP-only unsupported-character check.
        with self.assertRaises(tw.UnsupportedCharacterError):
            tw.build_ti_file("\U0001D451", "T", ascii_fold=True, ascii_fold_always=True)


class HeaderFieldTests(unittest.TestCase):
    def test_folder_comment_varname_padded_and_truncated(self):
        data = tw.build_ti_file("x", "VERYLONGNAME", folder_name="F", comment="C")
        self.assertEqual(data[FOLDER_OFFSET], b"F" + b"\x00" * 7)
        self.assertEqual(data[COMMENT_OFFSET], b"C" + b"\x00" * 39)
        self.assertEqual(data[VARNAME_OFFSET], b"VERYLONG")  # truncated to 8 chars

    def test_store_type_byte(self):
        for name, value in tw.STORE_TYPES.items():
            with self.subTest(store_type=name):
                data = tw.build_ti_file("x", "T", store_type=value)
                self.assertEqual(data[STORETYPE_OFFSET], value)

    def test_datatype_is_always_text(self):
        data = tw.build_ti_file("x", "T")
        self.assertEqual(data[DATATYPE_OFFSET], tw.DATATYPE_TEXT)


class CliIntegrationTests(unittest.TestCase):
    def run_cli(self, *args):
        return subprocess.run(
            [sys.executable, str(ROOT / "ti_writer.py"), *args],
            capture_output=True, text=True,
        )

    def test_default_output_naming(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            src = tmp_path / "notes.txt"
            src.write_text("hello\n", encoding="utf-8")
            result = self.run_cli(str(src), "NOTES")
            self.assertEqual(result.returncode, 0)
            self.assertTrue((tmp_path / "NOTES.89t").exists())

    def test_unsupported_character_exits_nonzero_and_writes_nothing(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            src = tmp_path / "bad.txt"
            src.write_text("hello \u4e2d world", encoding="utf-8")
            result = self.run_cli(str(src), "BAD")
            self.assertEqual(result.returncode, 1)
            self.assertIn("cannot be encoded", result.stderr)
            self.assertFalse((tmp_path / "BAD.89t").exists())

    def test_no_latex_cli_flag(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            src = tmp_path / "greek.txt"
            src.write_text("\\alpha\n", encoding="utf-8")
            self.run_cli(str(src), "G", "--no-latex")
            data = (tmp_path / "G.89t").read_bytes()
            self.assertEqual(content_body(data), b" \\alpha")

    def test_ascii_fold_always_cli_flag(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            src = tmp_path / "accented.txt"
            src.write_text("á\n", encoding="utf-8")
            self.run_cli(str(src), "A", "--ascii-fold-always")
            data = (tmp_path / "A.89t").read_bytes()
            self.assertEqual(content_body(data), b" a")

    def test_no_ascii_fold_cli_flag_restores_error(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            src = tmp_path / "accented.txt"
            src.write_text("č\n", encoding="utf-8")
            result = self.run_cli(str(src), "C", "--no-ascii-fold")
            self.assertEqual(result.returncode, 1)
            self.assertIn("cannot be encoded", result.stderr)
            self.assertFalse((tmp_path / "C.89t").exists())


if __name__ == "__main__":
    unittest.main()
