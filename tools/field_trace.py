#!/usr/bin/env python3
"""!The field's stage trace (D-36 §3.2 step F0; capsule/overworld/trace.h): runs a traced test program and compares
the stages it recorded with a committed trace.

A program compiled with CAPSULE_FIELD_TRACE writes, to the file the environment variable CAPSULE_FIELD_TRACE names,
one line per run of identical frames (`<frames> <stage> <stage> ...`) and a line `# <name>` where a scenario starts.

   field_trace.py check EXPECTED [--update] -- PROGRAM [ARG ...]

runs the program with the variable set to a temporary file. The program must succeed. Its trace must equal EXPECTED;
on a difference the first differing frame is reported by its section and frame number. `--update` writes the trace
to EXPECTED instead (re-recording, for a reviewed change).
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
import tempfile
from collections.abc import Sequence
from dataclasses import dataclass
from pathlib import Path

## The environment variable the program's recorder reads.
FILE_VARIABLE = "CAPSULE_FIELD_TRACE"
## Starts a section's line.
SECTION_MARK = "#"
## The section of frames before any section line.
NO_SECTION = "(start)"
## Exit status of a failed check.
FAILED = 1


@dataclass(frozen=True)
class Frame:
   """!One frame of a trace."""

   ## The scenario it belongs to.
   section: str
   ## Its number within the section, from 1.
   number: int
   ## Its stages in order.
   stages: tuple[str, ...]


def expand(text: str) -> list[Frame]:
   """!Expands a trace's runs into its frames.
   @param text  the trace
   @return every frame, in order
   @throws ValueError on a line that is neither a section nor a run"""
   frames: list[Frame] = []
   section = NO_SECTION
   number = 0
   for line_no, line in enumerate(text.splitlines(), start=1):
      if not line:
         continue
      if line.startswith(SECTION_MARK):
         section = line[len(SECTION_MARK):].strip()
         number = 0
         continue
      words = line.split()
      if not words[0].isdigit():
         raise ValueError(f"line {line_no}: not a run of frames: {line!r}")
      stages = tuple(words[1:])
      for _ in range(int(words[0])):
         number += 1
         frames.append(Frame(section, number, stages))
   return frames


def first_difference(expected: str, actual: str) -> str | None:
   """!Describes where two traces first differ.
   @param expected  the committed trace
   @param actual    the recorded one
   @return a description, or None when they are the same"""
   want = expand(expected)
   got = expand(actual)
   for a, b in zip(want, got):
      if a != b:
         return (f"section {a.section!r} frame {a.number}: expected {' '.join(a.stages) or '(no stages)'}; "
               f"section {b.section!r} frame {b.number}: recorded {' '.join(b.stages) or '(no stages)'}")
   if len(want) != len(got):
      return f"expected {len(want)} frames, recorded {len(got)}"
   return None


def record(program: Sequence[str]) -> tuple[int, str]:
   """!Runs a traced program and reads its trace.
   @param program  the program and its arguments
   @return its exit status and its trace"""
   with tempfile.TemporaryDirectory() as folder:
      path = Path(folder) / "trace.txt"
      env = dict(os.environ)
      env[FILE_VARIABLE] = str(path)
      status = subprocess.run(list(program), env=env, check=False).returncode
      text = path.read_text(encoding="utf-8") if path.exists() else ""
   return status, text


def check(expected: Path, program: Sequence[str], update: bool) -> int:
   """!The `check` command.
   @param expected  the committed trace
   @param program   the traced program and its arguments
   @param update    write the recorded trace to @p expected instead of comparing
   @return the exit status"""
   status, text = record(program)
   if status != 0:
      print(f"field_trace: {program[0]} failed ({status})", file=sys.stderr)
      return FAILED
   if not text:
      print(f"field_trace: {program[0]} recorded no trace (built without CAPSULE_FIELD_TRACE?)", file=sys.stderr)
      return FAILED
   frames = len(expand(text))
   lines = len(text.splitlines())
   if update:
      expected.write_text(text, encoding="utf-8")
      print(f"field_trace: wrote {expected.name}: {frames} frames in {lines} lines")
      return 0
   if not expected.exists():
      print(f"field_trace: {expected} is missing (record it with --update)", file=sys.stderr)
      return FAILED
   difference = first_difference(expected.read_text(encoding="utf-8"), text)
   if difference is not None:
      print(f"field_trace: {expected.name} differs: {difference}", file=sys.stderr)
      return FAILED
   print(f"field_trace: {expected.name}: {frames} frames in {lines} lines, the same")
   return 0


def main(argv: Sequence[str] | None = None) -> int:
   """!The command line.
   @param argv  the arguments (default: sys.argv[1:])
   @return the exit status"""
   args_in = list(sys.argv[1:] if argv is None else argv)
   program: list[str] = []
   if "--" in args_in:
      split = args_in.index("--")
      program = args_in[split + 1:]
      args_in = args_in[:split]
   parser = argparse.ArgumentParser(description=__doc__.splitlines()[0].lstrip("!"))
   commands = parser.add_subparsers(dest="command", required=True)
   check_cmd = commands.add_parser("check", help="run a traced program and compare its trace")
   check_cmd.add_argument("expected", type=Path, help="the committed trace")
   check_cmd.add_argument("--update", action="store_true", help="re-record the committed trace")
   args = parser.parse_args(args_in)
   if not program:
      parser.error("name the traced program after --")
   return check(args.expected, program, args.update)


if __name__ == "__main__":
   sys.exit(main())
