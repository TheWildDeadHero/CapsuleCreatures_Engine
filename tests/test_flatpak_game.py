#!/usr/bin/env python3
"""Tests for tools/flatpak_game.py: the settings it reads, and the manifest and files it writes (nothing is built)."""
from __future__ import annotations

import contextlib
import io
import json
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ElementTree
from pathlib import Path
from typing import Any
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

import flatpak_game as fg  # noqa: E402
from bitmap import read_png, write_png  # noqa: E402


class FlatpakGame(unittest.TestCase):
   """A small game folder, packed up to the point where flatpak-builder would start."""

   def setUp(self) -> None:
      """Makes the game's folder."""
      temporary = tempfile.TemporaryDirectory()
      self.addCleanup(temporary.cleanup)
      self.game = Path(temporary.name).resolve() / "My Game"
      (self.game / "reference").mkdir(parents=True)

   def write(self, settings: object = None, name: str = "my_game") -> None:
      """Writes the project.
      @param settings  its "flatpak" value, or None for none
      @param name      its name
      """
      project: dict[str, Any] = {"schema": "capsule.project/1", "name": name}
      if settings is not None:
         project["flatpak"] = settings
      (self.game / "reference" / "project.json").write_text(json.dumps(project), encoding="utf-8")

   def packed(self, *more: str) -> tuple[Path, dict[str, Any]]:
      """Writes the manifest with the command line.
      @param more  more arguments
      @return the output folder and the manifest
      """
      with contextlib.redirect_stdout(io.StringIO()):
         self.assertEqual(fg.main([str(self.game), "--manifest-only", *more]), 0)
      out = self.game / "build" / "flatpak"
      (manifest,) = out.glob("*.json")
      return out, json.loads(manifest.read_text(encoding="utf-8"))

   def refused(self, settings: object, name: str = "my_game") -> str:
      """Checks that a project is refused.
      @param settings  its "flatpak" value
      @param name      its name
      @return the message
      """
      self.write(settings, name)
      errors = io.StringIO()
      with contextlib.redirect_stderr(errors):
         self.assertEqual(fg.main([str(self.game), "--manifest-only"]), 1, settings)
      return errors.getvalue()

   def test_a_project_without_settings(self) -> None:
      """Every setting has a default, the icon included."""
      self.write()
      out, manifest = self.packed()
      app_id = "org.capsulecreatures.game.my_game"
      self.assertEqual(manifest["id"], app_id)
      self.assertEqual(manifest["command"], "capsule_my_game")
      desktop = (out / "package" / f"{app_id}.desktop").read_text(encoding="utf-8")
      self.assertIn("Name=My Game\n", desktop)
      self.assertIn(f"Icon={app_id}\n", desktop)
      width, height, _ = read_png(out / "package" / f"{app_id}.png")
      self.assertEqual((width, height), (128, 128))

   def test_settings_reach_the_files(self) -> None:
      """The ID, the texts (escaped for each file) and the icon are the project's."""
      write_png(self.game / "icon.png", 64, 64, bytes(64 * 64 * 4))
      self.write({"id": "io.github.someone.My-Game", "title": "Cats & <Dogs>", "summary": "Back\\slash",
                  "developer": "A & B", "license": "MPL-2.0", "icon": "icon.png"})
      out, manifest = self.packed()
      package = out / "package"
      self.assertEqual(manifest["id"], "io.github.someone.My-Game")
      self.assertIn("Comment=Back\\\\slash\n", (package / "io.github.someone.My-Game.desktop").read_text())
      info = ElementTree.parse(package / "io.github.someone.My-Game.metainfo.xml").getroot()
      self.assertEqual(info.findtext("name"), "Cats & <Dogs>")
      self.assertEqual(info.findtext("developer/name"), "A & B")
      self.assertEqual(info.findtext("project_license"), "MPL-2.0")
      self.assertTrue(any("/hicolor/64x64/apps " in step for step in manifest["modules"][0]["build-commands"]))

   def test_wrong_settings_are_refused(self) -> None:
      """Each message names what is wrong."""
      write_png(self.game / "wide.png", 64, 32, bytes(64 * 32 * 4))
      for settings, part in (({"id": "MyGame"}, "no Flatpak ID"), ({"id": "a.b-c.d"}, "no Flatpak ID"),
                             ({"id": "a.b.1c"}, "no Flatpak ID"), ({"title": "two\nlines"}, '"title"'),
                             ({"title": ""}, '"title"'), ({"summary": 3}, '"summary"'), ({"naem": "x"}, "keys"),
                             ([], "keys"), ({"icon": "none.png"}, "cannot read the icon"),
                             ({"icon": "wide.png"}, "64x32")):
         self.assertIn(part, self.refused(settings), settings)
      self.assertIn("usable name", self.refused(None, "../x"))

   def test_sources_are_relative_and_leave_builds_out(self) -> None:
      """The manifest names folders from its own, and never copies what a build made."""
      self.write()
      out, manifest = self.packed()
      sources = {source["dest"]: source for source in manifest["modules"][0]["sources"]}
      self.assertEqual((out / sources["game"]["path"]).resolve(), self.game)
      self.assertEqual((out / sources["engine"]["path"]).resolve(), ROOT)
      self.assertFalse(Path(sources["game"]["path"]).is_absolute())
      self.assertIn("build", sources["game"]["skip"])
      self.assertRegex(sources["sdl2"]["sha256"], "^[0-9a-f]{64}$")

   def test_an_output_folder_inside_the_game_is_left_out(self) -> None:
      """A folder given with --out isn't copied into the next build."""
      self.write()
      game = fg.read_game(str(self.game))
      manifest = fg.manifest(game, self.game / "packages", None)
      self.assertIn("packages", manifest["modules"][0]["sources"][-1]["skip"])

   def test_an_app_of_the_engine_keeps_its_place(self) -> None:
      """An app may read data elsewhere in the engine, so it is built inside the engine's copy."""
      game = fg.read_game(str(ROOT / "apps" / "starter_battle"))
      module = fg.manifest(game, self.game, None)["modules"][0]
      self.assertIn("engine/apps/starter_battle", module["build-commands"][0])
      self.assertNotIn("game", [source["dest"] for source in module["sources"]])

   def test_processor_types(self) -> None:
      """One, several or all; each once."""
      self.assertEqual(fg.chosen_arches(None), [fg.own_arch()])
      self.assertEqual(fg.chosen_arches(["aarch64", "x86_64", "aarch64"]), ["aarch64", "x86_64"])
      self.assertEqual(fg.chosen_arches(["all"]), ["x86_64", "aarch64"])

   def test_missing_programs_are_named_before_building(self) -> None:
      """A computer without eu-strip is told its package at once, not after everything is compiled."""
      with mock.patch.object(fg.shutil, "which", lambda program: None if program == "eu-strip" else program):
         self.assertEqual(fg.missing([], []), ["eu-strip (install your distribution's package elfutils)"])


if __name__ == "__main__":
   unittest.main()
