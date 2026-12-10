#!/usr/bin/env python3
"""!Tests for tools/field_trace.py (D-36 §3.2 step F0, the field's stage trace): expanding runs and sections, the
first difference between two traces, and the check command on a small invented program."""
from __future__ import annotations

import io
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

## The engine's root.
ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import field_trace as ft  # noqa: E402

## A trace: two frames before any section, then a section of three frames.
TRACE = "2 field text_layer\n# doors\n1 transition\n2 script field_held\n"
## A program that writes TRACE to the file the variable names.
WRITER = ("import os, sys\n"
          f"open(os.environ[{ft.FILE_VARIABLE!r}], 'w').write({TRACE!r})\n")


class FieldTraceTests(unittest.TestCase):
   """!The trace's reading and the check command."""

   def test_expand(self) -> None:
      """!Runs become frames, numbered within their section."""
      frames = ft.expand(TRACE)
      self.assertEqual(len(frames), 5)
      self.assertEqual(frames[0], ft.Frame(ft.NO_SECTION, 1, ("field", "text_layer")))
      self.assertEqual(frames[2], ft.Frame("doors", 1, ("transition",)))
      self.assertEqual(frames[4], ft.Frame("doors", 3, ("script", "field_held")))
      with self.assertRaises(ValueError):
         ft.expand("field text_layer\n")

   def test_first_difference(self) -> None:
      """!The same frames written as other runs are the same; a changed frame is found by section and number."""
      same = "1 field text_layer\n1 field text_layer\n# doors\n1 transition\n1 script field_held\n" \
               "1 script field_held\n"
      self.assertIsNone(ft.first_difference(TRACE, same))
      changed = TRACE.replace("2 script field_held", "1 script field_held\n1 field_held script")
      difference = ft.first_difference(TRACE, changed)
      self.assertIsNotNone(difference)
      self.assertIn("'doors' frame 3", difference)
      self.assertIn("expected 5 frames, recorded 4", ft.first_difference(TRACE, TRACE.replace("2 script", "1 script")))

   def test_check(self) -> None:
      """!The check records, compares and updates."""
      program = [sys.executable, "-c", WRITER]
      with tempfile.TemporaryDirectory() as folder:
         expected = Path(folder) / "expected.txt"
         out = io.StringIO()
         with redirect_stdout(out), redirect_stderr(out):
            self.assertEqual(ft.check(expected, program, update=False), ft.FAILED)   # missing
            self.assertEqual(ft.main(["check", str(expected), "--update", "--", *program]), 0)
            self.assertEqual(expected.read_text(encoding="utf-8"), TRACE)
            self.assertEqual(ft.check(expected, program, update=False), 0)
            expected.write_text(TRACE.replace("transition", "fade"), encoding="utf-8")
            self.assertEqual(ft.check(expected, program, update=False), ft.FAILED)
            silent = [sys.executable, "-c", "pass"]
            self.assertEqual(ft.check(expected, silent, update=False), ft.FAILED)   # no trace
            failing = [sys.executable, "-c", "raise SystemExit(3)"]
            self.assertEqual(ft.check(expected, failing, update=False), ft.FAILED)
         self.assertIn("'doors' frame 1", out.getvalue())


if __name__ == "__main__":
   unittest.main()
