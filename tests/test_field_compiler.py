#!/usr/bin/env python3
"""!Tests for tools/field_compiler.py (D-36 §3.2 F1, the field profile): the engine's default profile, the generated
code of a small profile with hooks and choices, and each refusal."""
from __future__ import annotations

import copy
import io
import json
import sys
import tempfile
import unittest
from contextlib import redirect_stderr
from pathlib import Path
from typing import Any

## The engine's root.
ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import field_compiler as fc  # noqa: E402

## The engine's default profile.
DEFAULT = ROOT / "src" / "overworld" / "field_default.json"
## A small profile: a game condition that ends the frame, a hook, the field and its event.
SMALL: dict[str, Any] = {
   "schema": fc.SCHEMA,
   "frame": [
      {"first": [{"when": "hook_if:paused", "do": ["end"]},
                 {"when": "!script_running", "do": ["hook:tick", "field", "take_event"]},
                 {"else": ["script"]}]},
      "text_layer",
   ],
}


def with_frame(frame: list[Any]) -> dict[str, Any]:
   """!A profile with another frame.
   @param frame  its items
   @return the profile"""
   data = copy.deepcopy(SMALL)
   data["frame"] = frame
   return data


class FieldCompilerTests(unittest.TestCase):
   """!The profile's checks and its generated code."""

   def test_default(self) -> None:
      """!The engine's default reads, names no hook, and its frame is weak."""
      profile = fc.load(DEFAULT)
      self.assertEqual(profile.hooks, {})
      self.assertTrue(profile.uses_intent)
      code = fc.emit_cpp(DEFAULT.name, profile, weak=True, hooks_header=None)
      self.assertIn("[[gnu::weak]] void run_frame(const capsule::field::Intent& intent)", code)
      self.assertIn("stage::field(intent);", code)
      self.assertNotIn("CAPSULE_FIELD_MARK(\"take_event\")", code)   # it marks its own outcome

   def test_small(self) -> None:
      """!Choices, a negated condition, a game condition, a hook and an end."""
      profile = fc.check_profile(SMALL, "small")
      self.assertEqual(profile.hooks, {"paused": True, "tick": False})
      code = fc.emit_cpp("small.json", profile, weak=False, hooks_header="small_hooks.h")
      self.assertIn("#include \"small_hooks.h\"", code)
      self.assertIn("if (hooks::paused())", code)
      self.assertIn("else if (!stage::script_running())", code)
      self.assertIn("CAPSULE_FIELD_MARK(\"tick\");\n      hooks::tick();", code)
      self.assertIn("CAPSULE_FIELD_END_FRAME();\n      return;", code)
      self.assertNotIn("weak", code)
      hooks = fc.emit_hooks("small.json", profile)
      self.assertIn("bool paused();", hooks)
      self.assertIn("void tick();", hooks)
      no_intent = fc.check_profile(with_frame(["text_layer"]), "plain")
      self.assertIn("(void)intent;", fc.emit_cpp("plain.json", no_intent, weak=False, hooks_header=None))

   def test_refusals(self) -> None:
      """!Each rule is refused with its place."""
      cases = [
         (with_frame(["walk"]), "unknown stage 'walk'"),
         (with_frame(["end", "text_layer"]), "\"end\" is the last item"),
         (with_frame([{"first": [{"else": []}, {"when": "previewing", "do": []}]}]), "\"else\" is the last"),
         (with_frame([{"first": []}]), "a non-empty list of branches"),
         (with_frame([{"first": [{"when": "sunny", "do": []}]}]), "unknown condition 'sunny'"),
         (with_frame(["release"]), "\"release\" runs only inside"),
         (with_frame([{"first": [{"when": "!script_running", "do": ["release"]}]}]), "\"release\" runs only"),
         (with_frame(["hook:Bad"]), "not a lower-case identifier"),
         (with_frame(["hook:x", {"first": [{"when": "hook_if:x", "do": []}]}]), "both as a hook and as a condition"),
         (with_frame([{"first": [{"when": "previewing"}]}]), "{\"when\": ..., \"do\": [...]}"),
         (with_frame([3]), "a stage, \"hook:NAME\""),
         ({"schema": "other", "frame": []}, "schema is not"),
         ({"schema": fc.SCHEMA}, "no \"frame\""),
         ({"schema": fc.SCHEMA, "frame": [], "order": []}, "unknown keys"),
      ]
      for data, message in cases:
         with self.subTest(message=message):
            with self.assertRaises(fc.FieldError) as caught:
               fc.check_profile(data, "test")
            self.assertIn(message, str(caught.exception))
      released = with_frame([{"first": [{"when": "script_running", "do": [
         {"first": [{"when": "!script_running", "do": ["release"]}]}]}]}])
      fc.check_profile(released, "nested")   # an outer script branch allows it

   def test_fade_and_warp(self) -> None:
      """!D-36 §3.2 F2: the fade style and the warp's phases: defaults, the generated functions, the script fade
      op's definition, and each refusal."""
      default = fc.check_profile(SMALL, "small")
      self.assertIsNone(default.fade)
      code = fc.emit_cpp("small.json", default, weak=True, hooks_header="small_hooks.h")
      self.assertIn("static constexpr Style kStyle{Kind::Linear, 0, 0, false, 0, false, false};", code)
      self.assertIn("static constexpr Warp kWarp{false, false, false, false, false, 0, 0};", code)
      self.assertIn("[[gnu::weak]] bool profile::warp_covered_ready()", code)
      self.assertNotIn("script::world::fade", code)
      data = copy.deepcopy(SMALL)
      data["frame"].append("fade")
      data["fade"] = {"style": "stepped", "delta": 2, "alternate": True, "hold": 4, "from_shown": True,
                      "first_at_once": True}
      data["warp"] = {"door_enter": "walk_up", "leave": ["hook:music_out"], "covered_until": ["hook_if:stopped"],
                      "load_frames": 5, "on_load_frame": {"4": "hook:lag"}, "arrive_with": "hook:load",
                      "arrive": ["hook:music_in"], "fade_in": {"when": "hook_if:weather", "step": 1},
                      "exit_door": "walk_down", "exit_hook": "hook_if:spinning", "field_runs": True}
      profile = fc.check_profile(data, "full")
      self.assertTrue(profile.steps_fade)
      self.assertEqual(set(profile.hooks), {"paused", "tick", "music_out", "stopped", "lag", "load", "music_in",
                                            "weather", "spinning"})
      code = fc.emit_cpp("full.json", profile, weak=False, hooks_header="full_hooks.h")
      self.assertIn("kStyle{Kind::Stepped, 0, 2, true, 4, true, true}", code)
      self.assertIn("kWarp{true, true, true, true, true, 5, 1}", code)
      self.assertIn("return hooks::stopped();", code)
      self.assertIn("   if (frame == 4)\n   {\n      CAPSULE_FIELD_MARK(\"lag\");\n      hooks::lag();", code)
      self.assertIn("return hooks::weather();", code)
      self.assertIn("return hooks::spinning();", code)
      self.assertIn("void capsule::script::world::fade(FadeOp kind, uint8_t speed, uint8_t flags)", code)
      linear = with_frame(["text_layer"])
      linear["fade"] = {"style": "linear", "frames": 12}
      self.assertIn("kStyle{Kind::Linear, 12,", fc.emit_cpp("l.json", fc.check_profile(linear, "l"), False, None))
      cases = [
         ({"style": "slow"}, None, "style is one of"),
         ({"style": "linear", "delta": 2}, None, "unknown keys ['delta'] for a linear fade"),
         ({"style": "stepped"}, None, "needs \"delta\""),
         ({"style": "stepped", "delta": 17}, None, "delta: a whole number from 1 to 16"),
         ({"style": "stepped", "delta": 2, "alternate": 1}, None, "alternate: true or false"),
         (None, {"door_enter": "jump"}, "\"toward\" or \"walk_up\""),
         (None, {"speed": 1}, "unknown keys ['speed']"),
         (None, {"leave": ["music"]}, "\"hook:NAME\""),
         (None, {"covered_until": ["hook:x"]}, "\"hook_if:NAME\""),
         (None, {"load_frames": 2, "on_load_frame": {"3": "hook:x"}}, "a covered frame, 1 to load_frames (2)"),
         (None, {"fade_in": {"when": "hook_if:x"}}, "fade_in"),
         (None, {"arrive_with": "hook_if:x"}, "\"hook:NAME\""),
         (None, {"field_runs": 1}, "field_runs: true or false"),
      ]
      for fade, warp, message in cases:
         bad = copy.deepcopy(SMALL)
         if fade is not None:
            bad["fade"] = fade
         if warp is not None:
            bad["warp"] = warp
         with self.subTest(message=message):
            with self.assertRaises(fc.FieldError) as caught:
               fc.check_profile(bad, "test")
            self.assertIn(message, str(caught.exception))

   def test_step_events(self) -> None:
      """!D-36 §3.2 F3: the step events (the default order, every item, the locked branch, the no-step kinds), the
      scripts' hooks and their declarations, and each refusal."""
      default = fc.emit_cpp("d.json", fc.check_profile(SMALL, "small"), False, None)
      self.assertIn("step::begin(0u);", default)
      self.assertIn("   switch (step::event())", default)
      self.assertIn("case step::Taken::Warp:\n      CAPSULE_FIELD_MARK(\"event_warp\");", default)
      self.assertIn("   if (step::expiry())\n   {\n      CAPSULE_FIELD_MARK(\"expiry\");", default)
      self.assertLess(default.index("step::expiry()"), default.index("step::trigger()"))
      self.assertIn("bool profile::spotters_stop()\n{\n   return false;", default)
      data = copy.deepcopy(SMALL)
      data["step_events"] = {"order": ["spotter", "on_frame", {"on_step": "hook_script:took"},
                                       {"check": "hook:wild"}, {"event": "hook_event:request"}, "frame_trigger"],
                             "no_step_on": ["push", "slide"]}
      data["scripts"] = {"start": "hook_start:began", "end": "hook:ended", "spotters_stop": True}
      profile = fc.check_profile(data, "full")
      self.assertEqual(profile.no_step_on, ["slide", "push"])
      code = fc.emit_cpp("full.json", profile, False, "full_hooks.h")
      self.assertIn("BehaviorKind::Slide)) | (1u << static_cast<unsigned>(capsule::map::BehaviorKind::Push))", code)
      self.assertIn("if (step::step_script(hooks::took(step::info())))", code)
      self.assertIn("hooks::wild(step::stepped());", code)
      self.assertIn("hooks::request(step::field_event());", code)
      locked = code[code.index("if (step::locked())"):code.index("if (step::spotter())")]
      self.assertIn("hooks::request(step::field_event());", locked)   # the event and frame_trigger run locked
      self.assertIn("if (step::frame_trigger())", locked)
      self.assertIn("hooks::began(start);", code)
      self.assertIn("CAPSULE_FIELD_MARK(\"ended\");\n   hooks::ended();", code)
      hooks = fc.emit_hooks("full.json", profile)
      self.assertIn("uint16_t took(const capsule::overworld::step::Info& step);", hooks)
      self.assertIn("void wild(bool stepped);", hooks)
      self.assertIn("void request(const capsule::field::FieldEvent& event);", hooks)
      self.assertIn("void began(const capsule::overworld::ScriptStart& start);", hooks)
      self.assertIn("void ended();", hooks)
      for steps, scripts, message in [
         ({"order": ["spotter"]}, None, "\"event\" exactly once"),
         ({"order": ["event", "event"]}, None, "more than once"),
         ({"order": ["event", "walk"]}, None, "one of spotter"),
         ({"order": ["event"], "no_step_on": ["ice"]}, None, "no_step_on: a list of"),
         ({"order": ["event", {"on_step": "hook:took"}]}, None, "\"hook_script:NAME\""),
         ({"order": ["event", {"check": "hook:tick"}]}, None, "already used as another kind"),
         ({"events": []}, None, "{\"order\""),
         ({"order": ["event"]}, {"begin": "hook:x"}, "an object of"),
      ]:
         bad = copy.deepcopy(SMALL)
         bad["step_events"] = steps
         if scripts is not None:
            bad["scripts"] = scripts
         with self.subTest(message=message):
            with self.assertRaises(fc.FieldError) as caught:
               fc.check_profile(bad, "test")
            self.assertIn(message, str(caught.exception))

   def test_runner_keys(self) -> None:
      """!D-36 §3.2 F4a: the sprites and map stages, the intent hook, the scripts' stop condition, the parts, their
      declarations and defaults, and each refusal; F4b: the warp's starting hook; F4c: the release and map edits'
      hooks."""
      default = fc.emit_cpp("d.json", fc.check_profile(SMALL, "small"), False, None)
      self.assertIn("bool profile::script_stop()\n{\n   return false;", default)
      self.assertIn("profile::field_intent(const capsule::field::Intent& given)\n{\n   return given;", default)
      self.assertIn("void profile::warp_starting(WarpStart& warp)\n{\n   (void)warp;", default)   # F4b
      # F4c: the release hook and the map edits' translation hooks, their defaults and refusals
      self.assertIn("void profile::script_release()\n{\n   // no release hook", default)
      self.assertIn("return capsule::overworld::Translated::Default;", default)
      edits = copy.deepcopy(SMALL)
      edits["scripts"] = {"release": "hook:close_box"}
      edits["field_cells"] = {"metatile": "hook_metatile:game_tile", "movement": "hook_movement:game_move"}
      profile = fc.check_profile(edits, "edits")
      code = fc.emit_cpp("e.json", profile, False, "e_hooks.h")
      self.assertIn("hooks::close_box();", code)
      self.assertIn("return hooks::game_tile(x, y, tile, solid, cell, layers) ? capsule::overworld::Translated::Done : "
                    "capsule::overworld::Translated::Refused;", code)
      self.assertIn("return hooks::game_move(type, movement, arg, flags, facing) ?", code)
      hooks = fc.emit_hooks("e.json", profile)
      self.assertIn("bool game_tile(int x, int y, int32_t tile, bool solid, capsule::map::MapCell& cell, "
                    "capsule::map::MetatileId* layers);", hooks)
      self.assertIn("void close_box();", hooks)
      for key, value, message in [
         ("field_cells", {"metatile": "hook:game_tile"}, "\"hook_metatile:NAME\""),
         ("field_cells", {"movement": "hook_metatile:x"}, "\"hook_movement:NAME\""),
         ("field_cells", {"tiles": "hook_metatile:x"}, "an object of metatile, movement"),
         ("scripts", {"release": "hook_if:x"}, "\"hook:NAME\""),
      ]:
         bad = copy.deepcopy(SMALL)
         bad[key] = value
         with self.subTest(message=message):
            with self.assertRaises(fc.FieldError) as caught:
               fc.check_profile(bad, "test")
            self.assertIn(message, str(caught.exception))
      started = copy.deepcopy(SMALL)
      started["warp"] = {"starting": "hook_warp:begin_warp"}
      profile = fc.check_profile(started, "starting")
      self.assertIn("hooks::begin_warp(warp);", fc.emit_cpp("s.json", profile, False, "s_hooks.h"))
      self.assertIn("void begin_warp(capsule::overworld::WarpStart& warp);", fc.emit_hooks("s.json", profile))
      started["warp"] = {"starting": "hook:begin_warp"}
      with self.assertRaises(fc.FieldError) as caught:
         fc.check_profile(started, "starting")
      self.assertIn("\"hook_warp:NAME\"", str(caught.exception))
      data = with_frame(["hook:tick", "field", "take_event", "sprites", "map"])
      data["scripts"] = {"stop": "hook_if:native_stop"}
      data["intent"] = "hook_intent:keys"
      profile = fc.check_profile(data, "runner")
      code = fc.emit_cpp("runner.json", profile, False, "runner_hooks.h")
      self.assertIn("CAPSULE_FIELD_MARK(\"sprites\");\n   stage::sprites();", code)
      self.assertIn("CAPSULE_FIELD_MARK(\"map\");\n   stage::map();", code)
      self.assertIn("return hooks::native_stop();", code)
      self.assertIn("return hooks::keys(given);", code)
      hooks = fc.emit_hooks("runner.json", profile)
      self.assertIn("bool native_stop();", hooks)
      self.assertIn("capsule::field::Intent keys(const capsule::field::Intent& given);", hooks)
      parted = with_frame([{"first": [{"when": "hook_if:paused", "do": ["end"]}, {"else": ["part:walk"]}]},
                           "part:tail"])
      parted["parts"] = {"walk": ["field", "take_event"], "tail": ["hook:tick", "map"]}
      profile = fc.check_profile(parted, "parts")
      code = fc.emit_cpp("parts.json", profile, False, "parts_hooks.h")
      self.assertIn("namespace parts\n{\n\nvoid walk(const capsule::field::Intent& intent)\n{\n"
                    "   CAPSULE_FIELD_MARK(\"field\");\n   stage::field(intent);", code)
      self.assertIn("void tail(const capsule::field::Intent& intent)\n{\n   (void)intent;", code)
      self.assertIn("   else\n   {\n      parts::walk(intent);", code)
      self.assertLess(code.index("namespace parts"), code.index("void run_frame("))
      self.assertNotIn("(void)intent;   // no stage of this profile", code)
      hooks = fc.emit_hooks("parts.json", profile)
      self.assertIn("namespace capsule::overworld::parts\n{\n\nvoid walk(const capsule::field::Intent& intent);",
                    hooks)
      for parts, frame, message in [
         ({"walk": ["field", "end"]}, ["part:walk"], "a part does not end the frame"),
         ({"walk": ["part:walk"]}, ["part:walk"], "a part runs no part"),
         ({}, ["part:walk"], "no part 'walk'"),
         ({"Walk": ["field"]}, ["field"], "is not a lower-case identifier"),
         ([], ["field"], "an object of named lists"),
      ]:
         bad = with_frame(frame)
         bad["parts"] = parts
         with self.subTest(message=message):
            with self.assertRaises(fc.FieldError) as caught:
               fc.check_profile(bad, "test")
            self.assertIn(message, str(caught.exception))
      for key, value, message in [
         ("intent", "hook:keys", "\"hook_intent:NAME\""),
         ("intent", "hook_intent:tick", "already used as another kind"),
         ("scripts", {"stop": "hook:native_stop"}, "\"hook_if:NAME\""),
         ("scripts", {"stop": "hook_if:tick"}, "used both as a hook and as a condition"),
      ]:
         bad = copy.deepcopy(SMALL)
         bad[key] = value
         with self.subTest(message=message):
            with self.assertRaises(fc.FieldError) as caught:
               fc.check_profile(bad, "test")
            self.assertIn(message, str(caught.exception))

   def test_command(self) -> None:
      """!The command writes both files, and refuses hooks without --hooks."""
      with tempfile.TemporaryDirectory() as folder:
         root = Path(folder)
         source = root / "small.json"
         source.write_text(json.dumps(SMALL), encoding="utf-8")
         err = io.StringIO()
         with redirect_stderr(err):
            self.assertEqual(fc.main([str(source), str(root / "out.cpp")]), fc.EXIT_ERROR)
         self.assertIn("pass --hooks", err.getvalue())
         self.assertEqual(fc.main([str(source), str(root / "out.cpp"), "--hooks", str(root / "hooks.h")]),
                          fc.EXIT_OK)
         self.assertIn("run_frame", (root / "out.cpp").read_text(encoding="utf-8"))
         self.assertIn("paused", (root / "hooks.h").read_text(encoding="utf-8"))


if __name__ == "__main__":
   unittest.main()
