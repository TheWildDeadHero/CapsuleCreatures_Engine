#!/usr/bin/env python3
"""!Packs a game as Flatpaks for Linux: one `.flatpak` file per processor type (docs/FLATPAK.md).

    flatpak_game.py GAME [--arch ARCH ...] [--out FOLDER] [--sdl2 FOLDER] [--manifest-only]

GAME is the game's folder (the one holding reference/project.json, as CAPSULE_GAMES takes it) or its project.json.
ARCH is x86_64 or aarch64 (ARM64), or `all`; this computer's own when none is given. flatpak-builder builds the
desktop release inside each processor type's SDK, so no cross compiler is needed; for another processor type than
this computer's own, QEMU's user mode emulation has to be registered with the kernel (binfmt_misc).

Everything goes to FOLDER (GAME/build/flatpak): the manifest and the files it installs (package/), a Flatpak
repository holding every processor type under the game's one ID (repo/), and the files to hand out
(capsule_NAME-ARCH.flatpak). `flatpak install` picks the right build from a repository by itself; a `.flatpak`
file holds one processor type.

The project's optional "flatpak" object says how the game appears on a Linux desktop:

    "flatpak": {"id": "io.github.someone.MyGame", "title": "My Game", "summary": "Catch them kindly",
                "developer": "Someone", "license": "MPL-2.0", "icon": "data/icon.png"}

Every key is optional. "icon" is a square PNG, relative to the game's folder, with a side of ICON_SIDES; without one
the game gets a plain picture of a direction pad, as software centres refuse a game that has no icon. Without "id"
the game gets one under DEFAULT_ID_PREFIX, which is fine for trying it out; a published game needs its own, because
the ID can't change later without the players' saves staying behind.

Exit status: 0 when everything was built, 1 with a message on stderr otherwise.
"""
from __future__ import annotations

import argparse
import json
import os
import platform
import re
import shlex
import shutil
import subprocess
import sys
from collections.abc import Sequence
from dataclasses import dataclass
from pathlib import Path
from typing import Any
from xml.sax.saxutils import escape

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bitmap import BitmapError, read_png, write_png  # noqa: E402

## A parsed JSON object.
JsonObject = dict[str, Any]

## The engine's root folder.
ENGINE = Path(__file__).resolve().parents[1]
## The project file a game folder holds, relative to it.
PROJECT_FILE = Path("reference") / "project.json"
## The project's key with the settings read here.
SETTINGS_KEY = "flatpak"
## The settings' keys; all are texts.
SETTINGS = ("id", "title", "summary", "developer", "license", "icon")

## Processor types, as Flatpak names them.
ARCHES = ("x86_64", "aarch64")
## The word for every processor type on the command line.
ALL_ARCHES = "all"
## Other names `uname -m` has for them.
ARCH_ALIASES = {"amd64": "x86_64", "arm64": "aarch64"}
## Where the kernel lists the emulators of other processor types.
BINFMT_FOLDER = Path("/proc/sys/fs/binfmt_misc")
## The programs packing needs, and the package each is in. flatpak-builder only runs eu-strip once all is compiled, and
## a distribution may leave it out (Debian and Ubuntu: when recommended packages aren't installed).
PROGRAMS = {"flatpak": "flatpak", "flatpak-builder": "flatpak-builder", "eu-strip": "elfutils"}

## The runtime a game needs: C and C++ libraries, windows, sound and graphics drivers, nothing of a desktop.
RUNTIME = "org.freedesktop.Platform"
## What it is built with.
SDK = "org.freedesktop.Sdk"
## The runtime's version.
RUNTIME_VERSION = "26.08"
## Where a handed out file gets the runtime from when the player's computer lacks it.
RUNTIME_REPOSITORY = "https://dl.flathub.org/repo/flathub.flatpakrepo"

## What the game may use of the player's computer: a window, sound, and the graphics card. Saves go to the game's own
## folder, which needs no permission.
PERMISSIONS = ("--socket=wayland", "--socket=fallback-x11", "--share=ipc", "--socket=pulseaudio", "--device=dri")

## Before the name in an ID the project doesn't give.
DEFAULT_ID_PREFIX = "org.capsulecreatures.game."
## The longest ID D-Bus takes.
MAX_ID_LENGTH = 255
## An ID: three or more parts, each of letters, digits and underscores, none starting with a digit.
ID_PATTERN = re.compile(r"[A-Za-z_][A-Za-z0-9_]*(?:\.[A-Za-z_][A-Za-z0-9_-]*){2,}")
## The summary of a game whose project gives none.
DEFAULT_SUMMARY = "A game made with the CapsuleCreatures Engine"
## The licence of a game whose project names none.
DEFAULT_LICENSE = "LicenseRef-proprietary"
## Sides of an icon that desktops look for.
ICON_SIDES = (64, 128, 256, 512)
## The icon of a game that has none: a direction pad on a tile, each letter a square of DEFAULT_ICON_SCALE pixels.
DEFAULT_ICON = (".tttttttttttttt.",
                "tttttttttttttttt",
                "tttttttttttttttt",
                "ttttttpppptttttt",
                "ttttttpppptttttt",
                "ttttttpppptttttt",
                "tttppppppppppttt",
                "tttppppppppppttt",
                "tttppppppppppttt",
                "tttppppppppppttt",
                "ttttttpppptttttt",
                "ttttttpppptttttt",
                "ttttttpppptttttt",
                "tttttttttttttttt",
                "tttttttttttttttt",
                ".tttttttttttttt.")
## Its colours (red, green, blue, opacity).
DEFAULT_ICON_COLORS = {".": bytes(4), "t": bytes((0x2F, 0x5D, 0x62, 0xFF)), "p": bytes((0xF2, 0xE9, 0xD8, 0xFF))}
## Pixels per square of it.
DEFAULT_ICON_SCALE = 8

## Spaces per level in the manifest.
JSON_INDENT = 3

## Folders of a game or the engine that are never copied into the build.
SKIPPED_FOLDERS = ("build", ".git", ".venv", "upgrade-backups")
## The folders inside the build that hold the engine, the game, SDL2's source and the files made here.
BUILD_ENGINE, BUILD_GAME, BUILD_SDL2, BUILD_PACKAGE = "engine", "game", "sdl2", "package"
## The CMake build's folder there.
BUILD_BINARY = "build-game"
## The CMake preset a player's build uses.
PRESET = "desktop-release"

## The pinned SDL2 version and archive hash in cmake/sdl2.cmake.
SDL2_PIN = re.compile(r"set\(CAPSULE_SDL2_(VERSION|SHA256)\s+([0-9a-f.]+)\)")
## Where SDL publishes its release archives (the address cmake/sdl2.cmake uses).
SDL2_URL = "https://github.com/libsdl-org/SDL/releases/download/release-{v}/SDL2-{v}.tar.gz"

## Starts the game: its saves go to the player's folder for this game, and its window carries the ID, by which the
## desktop finds the game's name and icon.
LAUNCHER = """#!/bin/sh
export CAPSULE_SAVE_DIR="${{CAPSULE_SAVE_DIR:-$XDG_DATA_HOME}}"
export SDL_VIDEO_WAYLAND_WMCLASS={app_id} SDL_VIDEO_X11_WMCLASS={app_id}
exec /app/libexec/{binary} "$@"
"""

## The entry in the desktop's menu.
DESKTOP_ENTRY = """[Desktop Entry]
Type=Application
Name={title}
Comment={summary}
Exec={command}
Icon={app_id}
Categories=Game;
StartupWMClass={app_id}
"""

## What software centres show.
METAINFO = """<?xml version="1.0" encoding="UTF-8"?>
<component type="desktop-application">
   <id>{app_id}</id>
   <metadata_license>CC0-1.0</metadata_license>
   <project_license>{license}</project_license>
   <name>{title}</name>
   <summary>{summary}</summary>
{developer}   <description><p>{summary}</p></description>
   <launchable type="desktop-id">{app_id}.desktop</launchable>
   <content_rating type="oars-1.1"/>
</component>
"""


class FlatpakError(Exception):
   """!Something that stops the packing, told to the user."""


@dataclass(frozen=True)
class Game:
   """!What is packed."""

   ## The game's folder.
   folder: Path
   ## The project's name, which its program and files are named for.
   name: str
   ## The Flatpak ID.
   app_id: str
   ## Whether the project gave the ID.
   has_own_id: bool
   ## The name players see.
   title: str
   ## One line about the game.
   summary: str
   ## Who made it; empty when the project doesn't say.
   developer: str
   ## Its licence, as SPDX writes it.
   license: str
   ## The icon's file, or None for the default one.
   icon: Path | None
   ## The icon's side.
   icon_side: int

   @property
   def binary(self) -> str:
      """!The program's file name.
      @return capsule_<name>
      """
      return f"capsule_{self.name}"


def one_line(value: object, key: str) -> str:
   """!A setting's text, which goes into files that hold one value per line.
   @param value  the value in the project
   @param key    its key, for the message
   @return the text
   """
   if not isinstance(value, str) or not value.strip() or not value.isprintable():
      raise FlatpakError(f'"{SETTINGS_KEY}": "{key}" must be a text of one line')
   return value.strip()


def checked_id(app_id: str) -> str:
   """!An ID Flatpak takes.
   @param app_id  the ID
   @return the same
   """
   # only the last part may hold a hyphen
   if not ID_PATTERN.fullmatch(app_id) or "-" in app_id.rpartition(".")[0] or len(app_id) > MAX_ID_LENGTH:
      raise FlatpakError(f'{app_id!r} is no Flatpak ID: it needs three or more parts such as io.github.someone.MyGame, '
                         "of letters, digits and underscores, none starting with a digit")
   return app_id


def read_icon(folder: Path, name: str) -> tuple[Path, int]:
   """!The icon a project names.
   @param folder  the game's folder
   @param name    the picture, relative to it
   @return (the file, its side)
   """
   path = folder / name
   try:
      width, height, _ = read_png(path)
   except (OSError, BitmapError) as problem:
      raise FlatpakError(f"cannot read the icon {path}: {problem}") from problem
   if width != height or width not in ICON_SIDES:
      sides = ", ".join(str(side) for side in ICON_SIDES)
      raise FlatpakError(f"the icon {name} is {width}x{height}; it must be square with a side of {sides}")
   return path, width


def draw_default_icon(path: Path) -> None:
   """!Writes DEFAULT_ICON as a PNG.
   @param path  the file
   @return None
   """
   rows = [b"".join(DEFAULT_ICON_COLORS[letter] * DEFAULT_ICON_SCALE for letter in row) for row in DEFAULT_ICON]
   pixels = b"".join(row * DEFAULT_ICON_SCALE for row in rows)
   write_png(path, len(DEFAULT_ICON[0]) * DEFAULT_ICON_SCALE, len(DEFAULT_ICON) * DEFAULT_ICON_SCALE, pixels)


def read_game(given: str) -> Game:
   """!Reads a game's project.
   @param given  the game's folder or its project.json
   @return what is packed
   """
   path = Path(given).resolve()
   folder = path.parents[1] if path.is_file() else path
   try:
      project = json.loads((folder / PROJECT_FILE).read_text(encoding="utf-8"))
   except (OSError, ValueError) as problem:
      raise FlatpakError(f"{given} is no game folder: {problem}") from problem
   name = project.get("name") if isinstance(project, dict) else None
   if not isinstance(name, str) or not re.fullmatch(r"\w+", name, re.ASCII):
      raise FlatpakError(f"{folder / PROJECT_FILE} has no usable name")
   settings = project.get(SETTINGS_KEY, {})
   if not isinstance(settings, dict) or not set(settings) <= set(SETTINGS):
      raise FlatpakError(f'"{SETTINGS_KEY}" must be an object with the keys {", ".join(SETTINGS)}')
   texts = {key: one_line(value, key) for key, value in settings.items()}
   icon, icon_side = None, len(DEFAULT_ICON) * DEFAULT_ICON_SCALE
   if "icon" in texts:
      icon, icon_side = read_icon(folder, texts["icon"])
   title = texts.get("title", name.replace("_", " ").title())
   return Game(folder=folder, name=name, app_id=checked_id(texts.get("id", DEFAULT_ID_PREFIX + name)),
               has_own_id="id" in texts, title=title, summary=texts.get("summary", DEFAULT_SUMMARY),
               developer=texts.get("developer", ""), license=texts.get("license", DEFAULT_LICENSE),
               icon=icon, icon_side=icon_side)


def sdl2_source(unpacked: Path | None, out: Path) -> JsonObject:
   """!SDL2's source for the manifest: the pinned archive, which flatpak-builder downloads and checks.
   @param unpacked  an unpacked copy to use instead, or None
   @param out       the output folder, where the manifest is
   @return the manifest's source
   """
   if unpacked is not None:
      if not (unpacked / "CMakeLists.txt").is_file():
         raise FlatpakError(f"{unpacked} holds no SDL2 source")
      return {"type": "dir", "path": os.path.relpath(unpacked.resolve(), out), "dest": BUILD_SDL2}
   pin = dict(SDL2_PIN.findall((ENGINE / "cmake" / "sdl2.cmake").read_text(encoding="utf-8")))
   return {"type": "archive", "url": SDL2_URL.format(v=pin["VERSION"]), "sha256": pin["SHA256"], "dest": BUILD_SDL2}


def tree_source(folder: Path, dest: str, out: Path) -> JsonObject:
   """!A folder of this computer as a source for the manifest.
   @param folder  the folder
   @param dest    its folder inside the build
   @param out     the output folder, left out when it is inside
   @return the manifest's source
   """
   skip = list(SKIPPED_FOLDERS)
   if out.is_relative_to(folder):
      skip.append(out.relative_to(folder).as_posix())
   return {"type": "dir", "path": os.path.relpath(folder, out), "dest": dest, "skip": skip}


def manifest(game: Game, out: Path, sdl2: Path | None) -> JsonObject:
   """!The flatpak-builder manifest. It is the same for every processor type.
   @param game  what is packed
   @param out   the output folder
   @param sdl2  an unpacked SDL2 source, or None for the pinned archive
   @return the manifest
   """
   sources = [tree_source(ENGINE, BUILD_ENGINE, out), sdl2_source(sdl2, out),
              {"type": "dir", "path": BUILD_PACKAGE, "dest": BUILD_PACKAGE}]
   if game.folder.is_relative_to(ENGINE):
      # one of the engine's own apps, whose data may be elsewhere in the engine
      game_folder = f"{BUILD_ENGINE}/{game.folder.relative_to(ENGINE).as_posix()}"
   else:
      game_folder = BUILD_GAME
      sources.append(tree_source(game.folder, BUILD_GAME, out))
   icons = f"/app/share/icons/hicolor/{game.icon_side}x{game.icon_side}/apps"
   install = [f"install -Dm755 {BUILD_BINARY}/{game.binary} /app/libexec/{game.binary}",
              f"install -Dm755 {BUILD_PACKAGE}/launcher /app/bin/{game.binary}",
              f"install -Dm644 -t /app/share/applications {BUILD_PACKAGE}/{game.app_id}.desktop",
              f"install -Dm644 -t /app/share/metainfo {BUILD_PACKAGE}/{game.app_id}.metainfo.xml",
              f"install -Dm644 -t {icons} {BUILD_PACKAGE}/{game.app_id}.png",
              f"install -Dm644 -t /app/share/licenses/{game.app_id}/engine {BUILD_ENGINE}/LICENSE "
              f"{BUILD_ENGINE}/THIRD_PARTY_NOTICES.md",
              f"install -Dm644 -t /app/share/licenses/{game.app_id}/sdl2 {BUILD_SDL2}/LICENSE.txt"]
   # the preset is looked for in the current folder, so CMake runs in the engine's
   configure = (f'cd {BUILD_ENGINE} && cmake --preset {PRESET} -G Ninja -B ../{BUILD_BINARY} '
                f'-DCAPSULE_GAMES="$PWD/../{game_folder}" -DCAPSULE_ENGINE_TESTS=OFF '
                f'-DFETCHCONTENT_SOURCE_DIR_SDL2="$PWD/../{BUILD_SDL2}"')
   build = f"cmake --build {BUILD_BINARY} -j $FLATPAK_BUILDER_N_JOBS"
   return {"id": game.app_id, "runtime": RUNTIME, "runtime-version": RUNTIME_VERSION, "sdk": SDK,
           "command": game.binary, "finish-args": list(PERMISSIONS),
           "modules": [{"name": game.name.replace("_", "-"), "buildsystem": "simple",
                        "build-commands": [configure, build, *install], "sources": sources}]}


def package_files(game: Game) -> dict[str, str]:
   """!The text files the package installs besides the program.
   @param game  what is packed
   @return each file's name and text
   """
   developer = escape(game.developer)
   # a developer's ID is the game's without its last part
   developer_id = game.app_id.rpartition(".")[0].lower()
   developer = f'   <developer id="{developer_id}"><name>{developer}</name></developer>\n' if developer else ""
   # a backslash starts an escape in a desktop entry
   plain = {"title": game.title.replace("\\", r"\\"), "summary": game.summary.replace("\\", r"\\")}
   return {
      "launcher": LAUNCHER.format(app_id=game.app_id, binary=game.binary),
      f"{game.app_id}.desktop": DESKTOP_ENTRY.format(
         app_id=game.app_id, command=game.binary, **plain),
      f"{game.app_id}.metainfo.xml": METAINFO.format(
         app_id=game.app_id, title=escape(game.title), summary=escape(game.summary), developer=developer,
         license=escape(game.license)),
   }


def write_package(game: Game, out: Path, sdl2: Path | None) -> Path:
   """!Writes the manifest and the files it installs.
   @param game  what is packed
   @param out   the output folder
   @param sdl2  an unpacked SDL2 source, or None
   @return the manifest's file
   """
   package = out / BUILD_PACKAGE
   package.mkdir(parents=True, exist_ok=True)
   for name, text in package_files(game).items():
      (package / name).write_text(text, encoding="utf-8")
   icon = package / f"{game.app_id}.png"
   if game.icon is None:
      draw_default_icon(icon)
   else:
      shutil.copyfile(game.icon, icon)
   path = out / f"{game.app_id}.json"
   path.write_text(json.dumps(manifest(game, out, sdl2), indent=JSON_INDENT) + "\n", encoding="utf-8")
   return path


def own_arch() -> str:
   """!This computer's processor type.
   @return its name in Flatpak
   """
   machine = platform.machine().lower()
   return ARCH_ALIASES.get(machine, machine)


def missing(arches: Sequence[str], parts: Sequence[str]) -> list[str]:
   """!What this computer lacks to build for processor types. The toolkit's packaging/build_flatpak.py uses it too.
   @param arches  the processor types
   @param parts   the runtime's parts, each as name//version
   @return one line for each thing
   """
   lacks = [f"{program} (install your distribution's package {package})" for program, package in PROGRAMS.items()
            if shutil.which(program) is None]
   if lacks:
      return lacks
   for arch in arches:
      if arch != own_arch() and not (BINFMT_FOLDER / f"qemu-{arch}").exists():
         lacks.append(f"QEMU's user mode emulation of {arch}, registered with binfmt_misc "
                      "(qemu-user-static and qemu-user-static-binfmt on Arch, qemu-user-static on Debian)")
      for part in parts:
         ref = part.replace("//", f"/{arch}/")
         found = subprocess.run(["flatpak", "info", ref], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                check=False)
         if found.returncode != 0:
            lacks.append(f"{ref} (flatpak install {ref})")
   return lacks


def run(command: Sequence[str | Path], folder: Path) -> None:
   """!Runs a program and shows what it prints.
   @param command  the program and its arguments
   @param folder   the folder it runs in
   @return None
   """
   words = [str(word) for word in command]
   print(f"$ {shlex.join(words)}", flush=True)
   try:
      subprocess.run(words, cwd=folder, check=True)
   except (OSError, subprocess.CalledProcessError) as problem:
      raise FlatpakError(str(problem)) from problem


def build(path: Path, name: str, arch: str) -> Path:
   """!Builds one processor type into the repository, and the file to hand out. The toolkit's
   packaging/build_flatpak.py uses it too.
   @param path  the manifest's file, named for the ID
   @param name  what the file to hand out is called, before the processor type
   @param arch  the processor type
   @return the `.flatpak` file
   """
   out = path.parent
   # rofiles-fuse only protects the build cache, and isn't there in most containers
   run(["flatpak-builder", "--force-clean", "--disable-rofiles-fuse", f"--arch={arch}", f"--state-dir=state-{arch}",
        "--repo=repo", f"stage-{arch}", path.name], out)
   file = out / f"{name}-{arch}.flatpak"
   run(["flatpak", "build-bundle", f"--arch={arch}", f"--runtime-repo={RUNTIME_REPOSITORY}", "repo", file.name,
        path.stem], out)
   return file


def arguments() -> argparse.ArgumentParser:
   """!The command line.
   @return its parser
   """
   parser = argparse.ArgumentParser(description="Pack a game as Flatpaks for Linux.")
   parser.add_argument("game", help="the game's folder or its reference/project.json")
   parser.add_argument("--arch", action="append", choices=(*ARCHES, ALL_ARCHES),
                       help="a processor type (may be given again; default: this computer's own)")
   parser.add_argument("--out", type=Path, help="the output folder (default: build/flatpak in the game's folder)")
   parser.add_argument("--sdl2", type=Path, help="an unpacked SDL2 source, used instead of the pinned download")
   parser.add_argument("--manifest-only", action="store_true", help="write the manifest and its files, build nothing")
   return parser


def chosen_arches(given: Sequence[str] | None) -> list[str]:
   """!The processor types to build, each once.
   @param given  the command line's, or None
   @return them
   """
   names = list(given or [own_arch()])
   if ALL_ARCHES in names:
      return list(ARCHES)
   return list(dict.fromkeys(names))


def main(argv: Sequence[str] | None = None) -> int:
   """!Command-line entry point; see the module's text.
   @param argv  arguments without the program name, or None for sys.argv
   @return exit status
   """
   options = arguments().parse_args(argv)
   arches = chosen_arches(options.arch)
   try:
      game = read_game(options.game)
      out = (options.out or game.folder / "build" / "flatpak").resolve()
      path = write_package(game, out, options.sdl2)
      print(f"wrote {path}")
      if not game.has_own_id:
         print(f'note: the project gives no "{SETTINGS_KEY}" "id", so the game is {game.app_id}; '
               "give it its own before publishing it")
      if options.manifest_only:
         return 0
      lacks = missing(arches, (f"{RUNTIME}//{RUNTIME_VERSION}", f"{SDK}//{RUNTIME_VERSION}"))
      if lacks:
         raise FlatpakError("\n   ".join(["this computer lacks:", *lacks]))
      files = [build(path, game.binary, arch) for arch in arches]
   except FlatpakError as problem:
      print(f"error: {problem}", file=sys.stderr)
      return 1
   for file in files:
      print(f"made {file}")
   return 0


if __name__ == "__main__":
   sys.exit(main())
