#!/usr/bin/env python3
"""Test platform boundary checks without requiring a compiler."""

import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import check_platform_rules as rules


class PlatformRulesTests(unittest.TestCase):
    """Exercise directive tokenization and diagnostics in a temporary tree."""

    def setUp(self):
        """Create matching backends and use a fixed system macro set."""
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        for directory in ("src/platform/posix", "src/platform/win32", "apps", "include"):
            (self.root / directory).mkdir(parents=True)
        macros = patch.object(rules, "compiler_macros", return_value={"__linux__", "X"})
        macros.start()
        self.addCleanup(macros.stop)
        exceptions = patch.object(rules, "EXCEPTIONS", {})
        exceptions.start()
        self.addCleanup(exceptions.stop)

    def check_source(self, source, file="src/example.c"):
        """Write a source fixture and return its boundary violations."""
        (self.root / file).write_text(source)
        return rules.check(self.root, ["unused-compiler"])

    def test_ifdef(self):
        """Report a plain platform conditional."""
        self.assertEqual(
            self.check_source("#ifdef __linux__\n#endif\n"),
            [("src/example.c", 1, "conditional uses system macro __linux__")],
        )

    def test_short_list_without_probe(self):
        """Report Windows compiler names even when no probed compiler defines them."""
        self.assertEqual(
            self.check_source("#if defined(__MINGW32__) || defined(_WIN32)\n#endif\n"),
            [
                ("src/example.c", 1, "conditional uses system macro _WIN32"),
                ("src/example.c", 1, "conditional uses system macro __MINGW32__"),
            ],
        )

    def test_defined(self):
        """Recognize both forms of the defined operator."""
        self.assertEqual(
            self.check_source("#if defined X\n#elif defined(X)\n#endif\n"),
            [
                ("src/example.c", 1, "conditional uses system macro X"),
                ("src/example.c", 2, "conditional uses system macro X"),
            ],
        )

    def test_backslash_continuation(self):
        """Report the physical line after a backslash continuation."""
        self.assertEqual(
            self.check_source("#if ENABLED && \\\n    defined(__linux__)\n#endif\n"),
            [("src/example.c", 2, "conditional uses system macro __linux__")],
        )

    def test_multiline_comment(self):
        """Continue directives through block comments and retain line numbers."""
        self.assertEqual(
            self.check_source(
                "#if defined X /* platform choice\n"
                "   another line\n"
                "   */ && defined(__linux__)\n"
                "#endif\n"
                "#ifdef X\n#endif\n"
            ),
            [
                ("src/example.c", 1, "conditional uses system macro X"),
                ("src/example.c", 3, "conditional uses system macro __linux__"),
                ("src/example.c", 5, "conditional uses system macro X"),
            ],
        )

    def test_comment_and_backslash_continuations(self):
        """Combine splices inside and after a multiline comment."""
        self.assertEqual(
            self.check_source(
                "#if /* comment \\\n   still comment\n   */ \\\n   defined(__linux__)\n#endif\n"
            ),
            [("src/example.c", 4, "conditional uses system macro __linux__")],
        )

    def test_identifier_between_comment_and_backslash(self):
        """Order comment newlines and later splices before locating identifiers."""
        self.assertEqual(
            self.check_source("#if /* a\n   */ defined(__linux__) \\\n   || defined(X)\n#endif\n"),
            [
                ("src/example.c", 2, "conditional uses system macro __linux__"),
                ("src/example.c", 3, "conditional uses system macro X"),
            ],
        )

    def test_literals(self):
        """Ignore identifiers and comment markers in string and character literals."""
        self.assertEqual(
            self.check_source(
                '#if ENABLED("__linux__") || ENABLED(\'X\') || ENABLED("/* X */")\n'
                '#elif ENABLED("escaped \\" __linux__")\n'
                "#endif\n"
            ),
            [],
        )

    def test_identifier_after_literal(self):
        """Keep diagnostics after masked literals on their physical line."""
        self.assertEqual(
            self.check_source('#if ENABLED("X") && \\\n    defined(__linux__)\n#endif\n'),
            [("src/example.c", 2, "conditional uses system macro __linux__")],
        )

    def test_stale_exception(self):
        """Reject an exception whose identifier only occurs inside a literal."""
        with patch.object(rules, "EXCEPTIONS", {("src/example.c", "__linux__"): "test"}):
            for source in (
                '#if ENABLED("__linux__")\n#endif\n',
                "#if ENABLED('__linux__')\n#endif\n",
                "#if ENABLED\n#endif\n",
            ):
                with self.subTest(source=source):
                    self.assertEqual(
                        self.check_source(source),
                        [("src/example.c", 1, "stale conditional exception for __linux__")],
                    )

    def test_matching_exception(self):
        """Keep an exception when its identifier follows a multiline comment."""
        with patch.object(rules, "EXCEPTIONS", {("src/example.c", "__linux__"): "test"}):
            self.assertEqual(
                self.check_source("#if /* choice\n */ defined(__linux__)\n#endif\n"), []
            )

    def test_public_nonstandard_include(self):
        """Reject nonstandard public includes in angle brackets and quotes."""
        self.assertEqual(
            self.check_source(
                '#include <stdio.h>\n#include <sys/select.h>\n#include "windows.h"\n',
                "include/example.h",
            ),
            [
                ("include/example.h", 2, "public header includes nonstandard header sys/select.h"),
                ("include/example.h", 3, "public header includes nonstandard header windows.h"),
            ],
        )


if __name__ == "__main__":
    unittest.main()
