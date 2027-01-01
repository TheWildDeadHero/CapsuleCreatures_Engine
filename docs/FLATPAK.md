# Flatpaks of a game

`tools/flatpak_game.py` packs a game for Linux as [Flatpaks](https://docs.flatpak.org/), for x86_64 (Intel and AMD)
and aarch64 (ARM64) computers:

```
python3 tools/flatpak_game.py /path/to/MyGame --arch all
```

One Flatpak file can't hold two processor types, but one **repository** can: both builds are in it under the game's
one ID, and `flatpak install` (or the software centre) takes the one that fits the player's computer. Flathub works
the same way.

| In `MyGame/build/flatpak/` | What it is |
|---|---|
| `capsule_<name>-x86_64.flatpak`, `capsule_<name>-aarch64.flatpak` | files to hand out, one per processor type |
| `repo/` | the repository with both |
| `<ID>.json`, `package/` | the flatpak-builder manifest, and the files it installs |
| `stage-*`, `state-*` | the last build and the build cache; safe to delete |

A player installs a file with `flatpak install FILE` or by opening it. The runtime comes from Flathub. Saves are in
`~/.var/app/<ID>/data/`.

## What it needs

`flatpak` and `flatpak-builder` from the distribution, and the runtime and SDK of each processor type (the tool prints
the commands for what is missing):

```
flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
flatpak install --user flathub org.freedesktop.{Platform,Sdk}/{x86_64,aarch64}/26.08
```

Each processor type is built inside its own SDK, so there is no cross compiler to set up. For another processor type
than the computer's own, QEMU's user mode emulation has to be registered: the package `qemu-user-static` on Debian and
Ubuntu, `qemu-user-static` and `qemu-user-static-binfmt` on Arch-based systems. An emulated build is many times
slower; on a computer of that type it takes no longer than usual. The two can be built on different computers too.

`--out FOLDER` puts everything elsewhere, `--sdl2 FOLDER` uses an unpacked SDL2 source instead of the pinned download,
and `--manifest-only` stops before building.

## How the game appears

`reference/project.json` may have a `"flatpak"` object. Every key is optional:

```json
"flatpak": {
   "id": "io.github.someone.MyGame",
   "title": "My Game",
   "summary": "Catch them kindly",
   "developer": "Someone",
   "license": "MPL-2.0",
   "icon": "data/icon.png"
}
```

| Key | Meaning | Without it |
|---|---|---|
| `id` | the game's ID: three or more parts, from a domain or an account of yours | `org.capsulecreatures.game.<name>`, for trying it out |
| `title` | the name in menus and software centres | the project's `name`, as words |
| `summary` | one line about the game | a neutral line |
| `developer` | who made it | left out |
| `license` | the game's own licence, as an [SPDX](https://spdx.org/licenses/) expression | `LicenseRef-proprietary` |
| `icon` | a square PNG with a side of 64, 128, 256 or 512, relative to the game's folder | a drawn direction pad |

Choose the `id` before the first release: a later change makes it another game to Flatpak, and the players' saves stay
with the old one.

The game may open a window, play sound and use the graphics card. It has no network and sees none of the player's
files. A game whose data is outside its own folder can't be packed, as only the game's folder and the engine are
copied into the build (the engine's own apps may read data elsewhere in the engine).

## Publishing

- **Files**: offer one per processor type. They don't update themselves.
- **A repository of your own**: sign `repo/` with `flatpak build-sign` and `flatpak build-update-repo --gpg-sign=KEY`,
  and put it on any web server. Players then get updates.
- **Flathub**: it builds from a public source, so its manifest names the engine's and the game's repositories and
  commits instead of folders; the rest of the manifest made here can stay. It asks for screenshots, a release list and
  an `id` you can prove is yours.

RISC-V isn't offered: Flathub has no runtimes for it.
