#!/usr/bin/env python3
"""!Tests for upgrading projects made with an older release (D-41): the step registry (tools/migrations) and
tools/migrate_project.py, with steps of an invented kind (capsule.widget) registered by the tests themselves, on
game folders written into a temporary directory (run by CTest, or directly).
"""
from __future__ import annotations

import io
import json
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path, PurePosixPath

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import migrate_project  # noqa: E402
import migrations  # noqa: E402
from migrations import Json, MigrationError, StepContext, step  # noqa: E402

## The invented kind the tests register steps for.
KIND = "capsule.widget"
## The release the test steps claim.
RELEASE = "2026.12.01.0600"


def widget_1_to_2(data: Json, context: StepContext) -> Json:
   """!Test step: renames "size" to "width"."""
   data["width"] = data.pop("size")
   data["schema"] = KIND + "/2"
   return data


def widget_2_to_3(data: Json, context: StepContext) -> Json:
   """!Test step: moves "colors" to a new file beside the document."""
   context.add_file("palette.json", {"schema": "capsule.palette/1", "colors": data.pop("colors", [])})
   context.note("palette moved to palette.json")
   data["palette"] = "palette.json"
   data["schema"] = KIND + "/3"
   return data


class RegistryCase(unittest.TestCase):
   """!Registers the test steps, and restores the registry afterwards."""

   def setUp(self) -> None:
      migrations.load_steps()
      self.saved = dict(migrations._steps)
      step(KIND, 1, RELEASE, "size is now width")(widget_1_to_2)
      step(KIND, 2, RELEASE, "the palette has its own file")(widget_2_to_3)

   def tearDown(self) -> None:
      migrations._steps.clear()
      migrations._steps.update(self.saved)


class RegistryTests(RegistryCase):

   def test_parse_schema(self) -> None:
      self.assertEqual(migrations.parse_schema("capsule.map/2"), ("capsule.map", 2))
      self.assertEqual(migrations.parse_schema("capsule.vm-ext/1"), ("capsule.vm-ext", 1))
      self.assertIsNone(migrations.parse_schema("capsule.map"))
      self.assertIsNone(migrations.parse_schema("other.map/2"))
      self.assertIsNone(migrations.parse_schema(2))

   def test_chain_from_any_version(self) -> None:
      self.assertEqual([s.from_version for s in migrations.chain(KIND, 1)], [1, 2])
      self.assertEqual([s.from_version for s in migrations.chain(KIND, 2)], [2])
      self.assertEqual(migrations.chain(KIND, 3), [])

   def test_missing_steps(self) -> None:
      self.assertEqual(migrations.missing_steps(KIND, 1, 3), [])
      self.assertEqual(migrations.missing_steps(KIND, 1, 5), [3, 4])

   def test_two_steps_for_one_version_refused(self) -> None:
      with self.assertRaises(MigrationError):
         step(KIND, 1, RELEASE, "again")(widget_1_to_2)

   def test_upgrade_leaves_the_input(self) -> None:
      data = {"schema": KIND + "/1", "size": 4, "colors": ["red"]}
      out = migrations.upgrade_document(data, PurePosixPath("data/w.json"))
      self.assertEqual(data, {"schema": KIND + "/1", "size": 4, "colors": ["red"]})
      self.assertEqual(out.data, {"schema": KIND + "/3", "width": 4, "palette": "palette.json"})
      self.assertEqual(out.extra_files, [(PurePosixPath("data/palette.json"),
                                          {"schema": "capsule.palette/1", "colors": ["red"]})])
      self.assertEqual(out.notes, ["data/w.json: palette moved to palette.json"])

   def test_step_must_raise_the_version(self) -> None:
      def lazy(data: Json, context: StepContext) -> Json:
         return data
      step(KIND, 3, RELEASE, "forgets the version")(lazy)
      with self.assertRaises(MigrationError):
         migrations.upgrade_document({"schema": KIND + "/3"}, PurePosixPath("w.json"))

   def test_unknown_or_missing_schema_untouched(self) -> None:
      for data in ({"name": "x"}, {"schema": "capsule.map/2"}, {"schema": "other/1"}):
         self.assertEqual(migrations.upgrade_document(data, PurePosixPath("x.json")).steps, [])


class ProjectTests(RegistryCase):

   def setUp(self) -> None:
      super().setUp()
      self.tmp = tempfile.TemporaryDirectory()
      self.game = Path(self.tmp.name) / "game"
      self.write("reference/project.json", {"schema": "capsule.project/1", "name": "game"})
      self.write("data/w.json", {"schema": KIND + "/1", "size": 4, "colors": ["red"]})
      self.write("data/current.json", {"schema": KIND + "/3", "width": 2})
      # never searched: build output, backups, hidden folders
      self.write("build/gba/w.json", {"schema": KIND + "/1", "size": 1})
      self.write(".vscode/w.json", {"schema": KIND + "/1", "size": 1})

   def tearDown(self) -> None:
      self.tmp.cleanup()
      super().tearDown()

   def write(self, relative: str, data: Json | str) -> None:
      path = self.game / relative
      path.parent.mkdir(parents=True, exist_ok=True)
      path.write_text(data if isinstance(data, str) else json.dumps(data), encoding="utf-8")

   def read(self, relative: str) -> Json:
      return json.loads((self.game / relative).read_text(encoding="utf-8"))

   def run_main(self, *args: str) -> tuple[int, str]:
      out = io.StringIO()
      with redirect_stdout(out), redirect_stderr(out):
         status = migrate_project.main(["migrate_project.py", str(self.game), *args])
      return status, out.getvalue()

   def test_plan(self) -> None:
      plan = migrate_project.plan_project(self.game / "reference" / "project.json")
      self.assertEqual([str(f.path) for f in plan.files], ["data/w.json"])
      self.assertEqual(plan.refused, [])
      self.assertIn("data/palette.json: new file", plan.lines())

   def test_check_writes_nothing(self) -> None:
      status, text = self.run_main("--check")
      self.assertEqual(status, migrate_project.EXIT_PENDING)
      self.assertIn("size is now width", text)
      self.assertEqual(self.read("data/w.json")["schema"], KIND + "/1")
      self.assertFalse((self.game / "data/palette.json").exists())

   def test_upgrade_with_backup(self) -> None:
      status, _text = self.run_main()
      self.assertEqual(status, migrate_project.EXIT_OK)
      self.assertEqual(self.read("data/w.json"), {"schema": KIND + "/3", "width": 4, "palette": "palette.json"})
      self.assertEqual(self.read("data/palette.json")["colors"], ["red"])
      backups = list((self.game / migrate_project.BACKUP_DIR).iterdir())
      self.assertEqual(len(backups), 1)
      self.assertEqual(json.loads((backups[0] / "data/w.json").read_text(encoding="utf-8"))["size"], 4)
      self.assertEqual(self.read("build/gba/w.json")["schema"], KIND + "/1")
      # a second run finds the project current (and does not search the backups)
      status, text = self.run_main("--check")
      self.assertEqual(status, migrate_project.EXIT_OK)
      self.assertIn("current", text)

   def test_no_backup(self) -> None:
      status, _text = self.run_main("--no-backup")
      self.assertEqual(status, migrate_project.EXIT_OK)
      self.assertFalse((self.game / migrate_project.BACKUP_DIR).exists())

   def test_refused_file_writes_nothing(self) -> None:
      def broken(data: Json, context: StepContext) -> Json:
         raise MigrationError("cannot decide")
      step("capsule.gadget", 1, RELEASE, "breaks")(broken)
      self.write("data/g.json", {"schema": "capsule.gadget/1"})
      status, text = self.run_main()
      self.assertEqual(status, migrate_project.EXIT_REFUSED)
      self.assertIn("data/g.json", text)
      self.assertEqual(self.read("data/w.json")["schema"], KIND + "/1")
      self.assertFalse((self.game / migrate_project.BACKUP_DIR).exists())

   def test_added_file_that_exists_refused(self) -> None:
      self.write("data/palette.json", {"schema": "capsule.palette/1", "colors": []})
      status, _text = self.run_main()
      self.assertEqual(status, migrate_project.EXIT_REFUSED)
      self.assertEqual(self.read("data/w.json")["schema"], KIND + "/1")

   def test_not_a_game_folder(self) -> None:
      (self.game / "reference" / "project.json").unlink()
      status, _text = self.run_main()
      self.assertEqual(status, migrate_project.EXIT_REFUSED)

   def test_game_folder_forms(self) -> None:
      for given in (self.game, self.game / "reference", self.game / "reference" / "project.json"):
         self.assertEqual(migrate_project.game_folder(given), self.game)

   def test_invalid_json_ignored(self) -> None:
      self.write("data/notes.json", "{ not json")
      self.assertEqual(migrate_project.plan_project(self.game).refused, [])


if __name__ == "__main__":
   unittest.main()
