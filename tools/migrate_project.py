#!/usr/bin/env python3
"""!Upgrades a game project made with an older release to this release's formats (D-41).

    migrate_project.py GAME [--check] [--no-backup]

GAME is the game's folder (the one holding reference/project.json, as `./build --game` takes it) or its
project.json. Every JSON file in it that names a capsule schema is upgraded from its own version, step by step
(tools/migrations), so it does not matter which release made the project. Before anything is written, the files
that change are copied to a folder named for the UTC time in the game's upgrade-backups/, keeping their paths; then
every changed and added file is written all or nothing. Nothing is written when one file cannot be upgraded.

--check only reports what would change (the build and the studio use it to tell that a project is outdated).

Exit status: 0 when the project is current (or was upgraded), 1 when a file was refused, 2 for a command line
that is not understood, 3 with --check when an upgrade is pending.

The studio calls plan_project() and apply_plan() itself, so its prompt and this command do the same.
"""
from __future__ import annotations

import argparse
import json
import shutil
import sys
from collections.abc import Sequence
from dataclasses import dataclass, field
from datetime import datetime, timezone
from pathlib import Path, PurePosixPath

sys.path.insert(0, str(Path(__file__).resolve().parent))
from battle_split import dump, write_all  # noqa: E402
from battlec.common import ManifestError  # noqa: E402
from migrations import Json, MigrationError, Upgrade, upgrade_document  # noqa: E402

## The project file a game folder holds, relative to it.
PROJECT_FILE = PurePosixPath("reference") / "project.json"
## The folder, inside the game folder, the originals are copied to before an upgrade.
BACKUP_DIR = "upgrade-backups"
## Folders never searched: build output, backups, environments and hidden folders (a leading dot).
SKIPPED_DIRS = {BACKUP_DIR, "build", ".venv", "node_modules", "__pycache__"}
## Files searched.
DATA_SUFFIX = ".json"
## The backup folder's name: the UTC time of the upgrade (sorts by time; no characters Windows refuses).
BACKUP_STAMP = "%Y%m%dT%H%M%SZ"

## Exit status: current, or upgraded.
EXIT_OK = 0
## Exit status: a file was refused; nothing written.
EXIT_REFUSED = 1
## Exit status: a command line that is not understood (argparse's own).
EXIT_USAGE = 2
## Exit status with --check: an upgrade is pending.
EXIT_PENDING = 3


@dataclass
class FilePlan:
   """!One file's upgrade."""

   ## Its path inside the game folder ("/" between parts).
   path: PurePosixPath
   ## The upgraded document and the steps applied.
   upgrade: Upgrade


@dataclass
class Plan:
   """!What an upgrade of a game folder does."""

   ## The game folder.
   game: Path
   ## The files that change (only those with steps).
   files: list[FilePlan] = field(default_factory=list)
   ## "path: reason" for each file that cannot be read or upgraded.
   refused: list[str] = field(default_factory=list)

   @property
   def pending(self) -> bool:
      """!Whether any file would change.
      @return True when one would
      """
      changed = self.files   # a local name: Doxygen misreads some uses of self.files as a new member
      return bool(changed)

   def notes(self) -> list[str]:
      """!The steps' lines for the person upgrading.
      @return the lines, in file order
      """
      changed = self.files   # a local name, as in pending
      return [line for f in changed for line in f.upgrade.notes]

   def lines(self) -> list[str]:
      """!One line per changed file and step, as the command and the studio show them.
      @return the lines
      """
      out = []
      changed = self.files   # a local name, as in pending
      for f in changed:
         for one in f.upgrade.steps:
            out.append(f"{f.path}: {one.kind}/{one.from_version} -> {one.to_version} ({one.release}): "
                       f"{one.summary}")
         for extra, _data in f.upgrade.extra_files:
            out.append(f"{extra}: new file")
      return out


def game_folder(path: Path) -> Path:
   """!The game folder of a path given as the folder, its reference/ folder or its project.json.
   @param path  the folder, reference/ or reference/project.json
   @return the folder (the one reference/ is in)
   """
   if path.is_file():
      path = path.parent
   if path.name == PROJECT_FILE.parent.name and (path / PROJECT_FILE.name).is_file():
      return path.parent
   return path


def find_documents(game: Path) -> list[Path]:
   """!The JSON files of a game folder, in a stable order (build output, backups and hidden folders left out).
   @param game  the game folder
   @return the files
   """
   out = []
   for path in sorted(game.rglob("*" + DATA_SUFFIX)):
      parts = path.relative_to(game).parts[:-1]
      if any(p in SKIPPED_DIRS or p.startswith(".") for p in parts):
         continue
      out.append(path)
   return out


def plan_project(game: Path) -> Plan:
   """!Works out the upgrade of a game folder without writing anything.
   @param game  the game folder (or its project.json)
   @return the Plan
   """
   game = game_folder(game)
   plan = Plan(game)
   for path in find_documents(game):
      relative = PurePosixPath(path.relative_to(game).as_posix())
      try:
         data = json.loads(path.read_text(encoding="utf-8"))
      except (OSError, UnicodeDecodeError) as e:
         plan.refused.append(f"{relative}: cannot read ({e})")
         continue
      except json.JSONDecodeError:
         # Not every JSON-named file is a data file of ours (an editor's settings); only valid ones are upgraded.
         continue
      if not isinstance(data, dict):
         continue
      try:
         upgrade = upgrade_document(data, relative)
      except MigrationError as e:
         plan.refused.append(f"{relative}: {e}")
         continue
      if upgrade.steps:
         plan.files.append(FilePlan(relative, upgrade))
   return plan


def _target(game: Path, relative: PurePosixPath) -> Path:
   """!A path inside the game folder as a file system path.
   @param game      the game folder
   @param relative  the path inside it
   @return the path
   """
   return game.joinpath(*relative.parts)


def apply_plan(plan: Plan, backup: bool = True) -> Path | None:
   """!Writes an upgrade: the originals copied to the backup folder first, then every file all or nothing.
   @param plan    from plan_project() (with no refused file)
   @param backup  false: no copies (the project is under version control, say)
   @return the backup folder, or None when nothing was copied
   @throws MigrationError when the plan has refused files, a step's new file exists already, or a write fails
   """
   if plan.refused:
      raise MigrationError("refused files: " + "; ".join(plan.refused))
   writes: list[tuple[Path, str]] = []
   for f in plan.files:
      for extra, data in f.upgrade.extra_files:
         target = _target(plan.game, extra)
         if target.exists():
            raise MigrationError(f"{f.path}: the upgrade adds {extra}, which exists already; nothing written")
         writes.append((target, dump(data)))
   # the changed files after the added ones: a failed rename leaves the old documents, which still upgrade again
   writes += [(_target(plan.game, f.path), dump(f.upgrade.data)) for f in plan.files]
   if not writes:
      return None
   folder = None
   if backup:
      folder = plan.game / BACKUP_DIR / datetime.now(timezone.utc).strftime(BACKUP_STAMP)
      for f in plan.files:
         copy = _target(folder, f.path)
         copy.parent.mkdir(parents=True, exist_ok=True)
         shutil.copy2(_target(plan.game, f.path), copy)
   for target, _text in writes:
      target.parent.mkdir(parents=True, exist_ok=True)
   try:
      write_all(writes)
   except ManifestError as e:
      raise MigrationError(str(e)) from None
   return folder


def main(argv: Sequence[str]) -> int:
   """!Command-line entry point; see the module docstring.
   @param argv  sys.argv
   @return process exit status
   """
   parser = argparse.ArgumentParser(prog="migrate_project.py", description=__doc__.splitlines()[0])
   parser.add_argument("game", type=Path, help="the game's folder, or its project.json")
   parser.add_argument("--check", action="store_true", help="report only, write nothing")
   parser.add_argument("--no-backup", action="store_true", help="do not copy the originals first")
   args = parser.parse_args(argv[1:])
   game = game_folder(args.game)
   if not game.joinpath(*PROJECT_FILE.parts).is_file():
      print(f"error: {game} has no {PROJECT_FILE}; give the game's folder", file=sys.stderr)
      return EXIT_REFUSED
   plan = plan_project(game)
   for line in plan.refused:
      print(f"error: {line}", file=sys.stderr)
   for line in plan.lines():
      print(line)
   for line in plan.notes():
      print(f"note: {line}")
   if plan.refused:
      print("nothing written", file=sys.stderr)
      return EXIT_REFUSED
   if not plan.pending:
      print(f"{game}: current, nothing to upgrade")
      return EXIT_OK
   if args.check:
      print(f"{game}: {len(plan.files)} file(s) to upgrade; run it without --check")
      return EXIT_PENDING
   try:
      folder = apply_plan(plan, backup=not args.no_backup)
   except MigrationError as e:
      print(f"error: {e}", file=sys.stderr)
      return EXIT_REFUSED
   print(f"{game}: {len(plan.files)} file(s) upgraded" + (f"; originals in {folder}" if folder else ""))
   return EXIT_OK


if __name__ == "__main__":
   sys.exit(main(sys.argv))
