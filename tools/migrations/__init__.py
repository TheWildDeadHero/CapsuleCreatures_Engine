"""!Upgrade steps for game projects made with an older release (D-41).

A project made with an older engine and studio holds files in the formats of that release. Every data file says
which format it is in with its "schema" key, "capsule.<kind>/<version>" (capsule.map/2), so a project needs no
record of the release that made it: each file is upgraded from its own version to the current one, one step at a
time. A step turns version N of one kind into version N + 1; the steps live in the modules of the steps/ package,
one module per kind (steps/map.py holds every capsule.map step), and register themselves with @step.

Steps are written when a release is made, not while formats change between releases: the release workflow
(the umbrella's .github/scripts/release_changes.py) compares each kind's newest version with the previous
release's and refuses to publish a release whose raised version has no step from the previous release's version.

A step receives a copy of the document and returns the upgraded document; it never touches the disk. A step that
splits a file in two (or needs a sibling file) asks for it through the StepContext, and tools/migrate_project.py
writes every file of the upgrade all or nothing.

The studio uses the same modules (it imports the engine's tools/), so the studio's prompt, `./migrate` and the
build agree on what is outdated.
"""
from __future__ import annotations

import copy
import importlib
import pkgutil
import re
from collections.abc import Callable
from dataclasses import dataclass, field
from pathlib import PurePosixPath
from typing import Any

## A data file's JSON value.
Json = dict[str, Any]

## The key every data file names its format with.
SCHEMA_KEY = "schema"
## A schema text: the kind ("capsule.map") and its version (2).
SCHEMA_PATTERN = re.compile(r"(?P<kind>capsule\.[a-z_-]+)/(?P<version>[0-9]+)")
## Versions a step moves a document by (a step is always one version).
STEP_SIZE = 1
## The package the step modules live in, relative to this one.
STEPS_PACKAGE = __name__ + ".steps"


class MigrationError(ValueError):
   """!A document that cannot be upgraded (no step for its version, a version newer than this release knows)."""


@dataclass
class StepContext:
   """!What a step may know and ask for besides the document itself.

   @var path         the document's path inside the project, "/" between parts (data/maps/route1.json)
   @var extra_files  files the step adds beside the document: (path inside the project, JSON value) pairs
   @var notes        lines for the person upgrading (what the step could not decide and left as a default)
   """
   path: PurePosixPath
   extra_files: list[tuple[PurePosixPath, Json]] = field(default_factory=list)
   notes: list[str] = field(default_factory=list)

   def add_file(self, relative: str, data: Json) -> None:
      """!Asks for a new file next to the document (written together with it, all or nothing).
      @param relative  its path relative to the document's folder, "/" between parts
      @param data      its JSON value (with its own "schema")
      @return None
      """
      self.extra_files.append((self.path.parent / relative, data))

   def note(self, text: str) -> None:
      """!Records a line shown to the person upgrading.
      @param text  one sentence
      @return None
      """
      self.notes.append(f"{self.path}: {text}")


## A step's function: the document (a copy, free to change) and its context, returning the upgraded document.
StepFunction = Callable[[Json, StepContext], Json]


@dataclass(frozen=True)
class Step:
   """!One upgrade: kind `kind` from version `from_version` to the next.

   @var kind          the schema kind, "capsule.map"
   @var from_version  the version it upgrades from (to from_version + 1)
   @var release       the release that introduced from_version + 1 (YYYY.MM.DD.MMMM)
   @var summary       one sentence for the person upgrading: what changes in their files
   @var upgrade       the function
   """
   kind: str
   from_version: int
   release: str
   summary: str
   upgrade: StepFunction

   @property
   def to_version(self) -> int:
      """!The version the step produces."""
      return self.from_version + STEP_SIZE


## Every registered step, by (kind, from_version).
_steps: dict[tuple[str, int], Step] = {}
## Whether the steps package has been imported.
_loaded = False


def step(kind: str, from_version: int, release: str, summary: str) -> Callable[[StepFunction], StepFunction]:
   """!Decorator registering an upgrade step (used by the modules of the steps package).
   @param kind          the schema kind, "capsule.map"
   @param from_version  the version it upgrades from
   @param release       the release that introduced the next version
   @param summary       one sentence: what changes in the person's files
   @return the decorator (it returns the function unchanged)
   @throws MigrationError when that kind and version have a step already
   """
   def register(function: StepFunction) -> StepFunction:
      key = (kind, from_version)
      if key in _steps:
         raise MigrationError(f"{kind}/{from_version}: two upgrade steps ({_steps[key].upgrade.__name__}, "
                              f"{function.__name__})")
      _steps[key] = Step(kind, from_version, release, summary, function)
      return function
   return register


def load_steps() -> None:
   """!Imports every module of the steps package once (each registers its steps).
   @return None
   """
   global _loaded
   if _loaded:
      return
   package = importlib.import_module(STEPS_PACKAGE)
   for info in pkgutil.iter_modules(package.__path__):
      importlib.import_module(f"{STEPS_PACKAGE}.{info.name}")
   _loaded = True


def all_steps() -> list[Step]:
   """!Every registered step, by kind and version.
   @return the steps
   """
   load_steps()
   return [_steps[key] for key in sorted(_steps)]


def parse_schema(text: object) -> tuple[str, int] | None:
   """!Splits a schema text into its kind and version.
   @param text  the "schema" value of a document (any JSON value)
   @return (kind, version), or None when it is not a capsule schema
   """
   if not isinstance(text, str):
      return None
   match = SCHEMA_PATTERN.fullmatch(text)
   if match is None:
      return None
   return match.group("kind"), int(match.group("version"))


def schema_text(kind: str, version: int) -> str:
   """!The schema text of a kind and version.
   @param kind     "capsule.map"
   @param version  2
   @return "capsule.map/2"
   """
   return f"{kind}/{version}"


def chain(kind: str, from_version: int) -> list[Step]:
   """!The steps that take a kind from a version to the newest one: each step's result is upgraded again while a
   step from its version exists (the release check makes sure every raised version has one).
   @param kind          "capsule.map"
   @param from_version  the document's version
   @return the steps, in order (empty when the document is current)
   """
   load_steps()
   out = []
   version = from_version
   while (kind, version) in _steps:
      out.append(_steps[(kind, version)])
      version += STEP_SIZE
   return out


def missing_steps(kind: str, from_version: int, to_version: int) -> list[int]:
   """!The versions of a kind that have no step to the next (the release check's question).
   @param kind          "capsule.map"
   @param from_version  the previous release's version
   @param to_version    this release's version
   @return the versions without a step (empty when the chain is whole)
   """
   load_steps()
   return [v for v in range(from_version, to_version) if (kind, v) not in _steps]


@dataclass
class Upgrade:
   """!The result of upgrading one document.

   @var data         the upgraded document
   @var steps        the steps applied, in order (empty when it was current)
   @var extra_files  files the steps asked for, (path inside the project, value)
   @var notes        lines for the person upgrading
   """
   data: Json
   steps: list[Step]
   extra_files: list[tuple[PurePosixPath, Json]]
   notes: list[str]


def upgrade_document(data: Json, path: PurePosixPath) -> Upgrade:
   """!Upgrades one document to the newest version of its kind. The input is not changed.
   @param data  the document as read
   @param path  its path inside the project ("/" between parts)
   @return the Upgrade (no steps for a current document or one without a capsule schema)
   @throws MigrationError when a step fails
   """
   parsed = parse_schema(data.get(SCHEMA_KEY))
   if parsed is None:
      return Upgrade(data, [], [], [])
   kind, version = parsed
   steps = chain(kind, version)
   context = StepContext(path)
   out = copy.deepcopy(data)
   for one in steps:
      out = one.upgrade(out, context)
      # Each step's own result must carry the version it promised; a step that forgot is a bug in the step.
      if parse_schema(out.get(SCHEMA_KEY)) != (kind, one.to_version):
         raise MigrationError(f"{path}: the step from {schema_text(kind, one.from_version)} did not produce "
                              f"{schema_text(kind, one.to_version)}")
   return Upgrade(out, steps, context.extra_files, context.notes)
