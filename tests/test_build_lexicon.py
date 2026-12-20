"""Unit tests for tools/build_lexicon.py.

These tests build tiny synthetic Rime dictionaries and extra TSV files in a
temporary directory; they never touch the real data/*.dict.yaml files.
"""

from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

import build_lexicon as bl  # noqa: E402


class BuildLexiconTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.tmp = Path(self._tmp.name)

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def write(self, name: str, content: str) -> Path:
        path = self.tmp / name
        path.write_text(content, encoding="utf-8")
        return path

    def build(self, inputs, extras=()):
        output = self.tmp / "lexicon.tsv"
        count = bl.build(list(inputs), output, list(extras))
        text = "".join("\t".join(line.split("\t")[:3])+"\n" for line in output.read_text(encoding="utf-8").splitlines())
        return count, text

    # -- header ---------------------------------------------------------
    def test_header_ends_at_ellipsis_and_is_never_parsed(self) -> None:
        src = self.write(
            "demo.dict.yaml",
            "# Rime dictionary\n"
            "name: demo\n"
            "sort: by_weight\n"
            "...\n"
            "你好\tni hao\t10\n",
        )
        count, text = self.build([src])
        self.assertEqual(count, 1)
        self.assertEqual(text, "nihao\t你好\t10\n")

    def test_data_like_lines_in_header_are_ignored(self) -> None:
        src = self.write(
            "demo.dict.yaml",
            "啊啊\ta a\t5\n"
            "name: demo\n"
            "...\n"
            "好\thao\t7\n",
        )
        count, text = self.build([src])
        self.assertEqual(count, 1)
        self.assertEqual(text, "hao\t好\t7\n")

    def test_file_without_header_terminator_yields_nothing(self) -> None:
        src = self.write("demo.dict.yaml", "好\thao\t7\n")
        count, text = self.build([src])
        self.assertEqual(count, 0)
        self.assertEqual(text, "")

    def test_preserves_syllable_boundaries(self):
        src=self.write("boundaries.dict.yaml","...\n西安\txi an\t8\n先\txian\t9\n")
        output=self.tmp/"boundaries.tsv"
        bl.build([src],output)
        self.assertEqual(output.read_text("utf-8"),"xian\t先\t9\txian\nxian\t西安\t8\txi an\n")

    # -- frequency ------------------------------------------------------
    def test_missing_frequency_defaults_to_100(self) -> None:
        src = self.write(
            "demo.dict.yaml",
            "...\n的\tde\n好\thao\t\n",
        )
        _, text = self.build([src])
        self.assertEqual(text, "de\t的\t100\nhao\t好\t100\n")

    def test_frequency_is_at_least_one_and_garbage_is_default(self) -> None:
        src = self.write(
            "demo.dict.yaml",
            "...\n零\tling\t0\n负\tfu\t-9\n怪\tguai\tabc\n",
        )
        _, text = self.build([src])
        self.assertEqual(
            text,
            "fu\t负\t1\nguai\t怪\t100\nling\t零\t1\n",
        )

    # -- dedup ----------------------------------------------------------
    def test_dedupe_keeps_max_frequency(self) -> None:
        first = self.write("a.dict.yaml", "...\n词\tci\t5\n")
        second = self.write("b.dict.yaml", "...\n词\tci\t50\n")
        count, text = self.build([first, second])
        self.assertEqual(count, 1)
        self.assertEqual(text, "ci\t词\t50\n")

    def test_same_pinyin_different_text_is_kept(self) -> None:
        src = self.write("a.dict.yaml", "...\n次\tci\t7\n词\tci\t5\n")
        count, text = self.build([src])
        self.assertEqual(count, 2)
        self.assertEqual(text, "ci\t次\t7\nci\t词\t5\n")

    # -- pinyin normalization ------------------------------------------
    def test_umlaut_and_v_and_apostrophe_and_case(self) -> None:
        src = self.write(
            "a.dict.yaml",
            "...\n"
            "女\tnv\t3\n"
            "略\tlüe\t4\n"
            "虐\tnüe\t5\n"
            "吕\tlu:\t6\n"
            "吁\tV\t2\n"
            "西安\txi'an\t8\n"
            "吕\tLÜ\t9\n",
        )
        _, text = self.build([src])
        self.assertEqual(
            text,
            "lv\t吕\t9\n"
            "lve\t略\t4\n"
            "nv\t女\t3\n"
            "nve\t虐\t5\n"
            "v\t吁\t2\n"
            "xian\t西安\t8\n",
        )

    # -- invalid lines --------------------------------------------------
    def test_invalid_lines_comments_and_blanks_are_skipped(self) -> None:
        src = self.write(
            "a.dict.yaml",
            "...\n"
            "# 这是一条注释\n"
            "\n"
            "   \n"
            "没有制表符\n"
            "字\tni3 hao3\t5\n"
            "词\tni-hao\t5\n"
            "字\t\t5\n"
            "\t\t\t\n"
            "好\thao\t5\n",
        )
        count, text = self.build([src])
        self.assertEqual(count, 1)
        self.assertEqual(text, "hao\t好\t5\n")

    # -- ordering -------------------------------------------------------
    def test_output_sorted_by_pinyin_asc_then_frequency_desc_stable(self) -> None:
        src = self.write(
            "a.dict.yaml",
            "...\n"
            "啊\ta\t1\n"
            "八\tba\t3\n"
            "阿\ta\t9\n"
            "爸\tba\t3\n",
        )
        _, text = self.build([src])
        self.assertEqual(
            text,
            "a\t阿\t9\n"
            "a\t啊\t1\n"
            "ba\t八\t3\n"
            "ba\t爸\t3\n",
        )

    # -- extras ---------------------------------------------------------
    def test_extra_tsv_overlays_with_max_frequency(self) -> None:
        src = self.write("a.dict.yaml", "...\n好\thao\t10\n")
        extra = self.write(
            "extra.tsv",
            "# overlay\n"
            "\n"
            "hao\t好\t99\n"
            "hao\t浩\t5\n"
            "hao\t坏\tx\n"
            "hao\t豪\n",
        )
        count, text = self.build([src], [extra])
        self.assertEqual(count, 4)
        self.assertEqual(
            text,
            "hao\t坏\t100\n"
            "hao\t豪\t100\n"
            "hao\t好\t99\n"
            "hao\t浩\t5\n",
        )

    def test_extras_default_is_optional(self) -> None:
        src = self.write("a.dict.yaml", "...\n好\thao\t10\n")
        output = self.tmp / "sub" / "lexicon.tsv"
        count = bl.build([src], output)
        self.assertEqual(count, 1)
        self.assertEqual(output.read_text(encoding="utf-8"), "hao\t好\t10\thao\n")

    # -- CLI ------------------------------------------------------------
    def test_cli_rejects_empty_dictionary(self) -> None:
        src = self.write("empty.dict.yaml", "...\n")
        self.assertNotEqual(bl.main([str(src), "--output", str(self.tmp / "empty.tsv")]), 0)

    def test_cli_writes_output_and_returns_zero(self) -> None:
        src = self.write("a.dict.yaml", "...\n好\thao\t10\n")
        extra = self.write("extra.tsv", "hao\t豪\t20\n")
        output = self.tmp / "cli.tsv"
        code = bl.main(
            [
                str(src),
                "--output",
                str(output),
                "--extra",
                str(extra),
            ]
        )
        self.assertEqual(code, 0)
        self.assertEqual(
            output.read_text(encoding="utf-8"),
            "hao\t豪\t20\thao\nhao\t好\t10\thao\n",
        )

    def test_cli_requires_output(self) -> None:
        src = self.write("a.dict.yaml", "...\n好\thao\t10\n")
        with self.assertRaises(SystemExit):
            bl.main([str(src)])


if __name__ == "__main__":
    unittest.main()
