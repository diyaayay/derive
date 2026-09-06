# dérive

A Wayland compositor built on [Mir](https://github.com/canonical/mir) where
windows slowly drift across the screen along an evolving vector field, like
leaves on water. The focused window stays put, so the thing you are actually
using never moves under you. The field itself is drawn as faint streamlines
behind the windows, and the cursor stirs it.

"Dérive" is French for drift. It is also the Situationist word for wandering
through a city with no destination and letting the streets pull you along.
Same idea here: the desktop is the city and the windows are the wanderers.

**Status: complete.** [`ROADMAP.md`](ROADMAP.md) is the build plan, fully
ticked. [`PROCESS_AND_CHOICES.md`](PROCESS_AND_CHOICES.md) is the running
log of decisions and mistakes, kept as it happened. `docs/notes/` are the
study notes written along the way; note 02 walks through every piece of
the code.

## Design in short

The simulation is plain C++ with no compositor types in it: particles with
a position and a velocity, pushed around by a vector field derived from a
scalar noise potential, stirred by a vortex at the cursor. Mir appears at
the edges. A `WindowManagementPolicy` maps live windows onto particles and
a short locked section writes the integrated positions back through
`modify_window`. The wallpaper is a second Wayland client running inside
the compositor process, drawing the same field object the windows feel.
The behavior is useless on purpose, which the brief explicitly allows.

## Building

Dependencies: a C++23 compiler, CMake, pkg-config, and

- `miral` 5.x or later (the Mir abstraction layer; built here against
  miral 5.8 / Mir 2.28, from the Arch AUR `mir` package; Ubuntu's stock
  `libmiral-dev` is too old, use the Mir team PPA, `ppa:mir-team/release`)
- `wayland-client` and `wayland-protocols` with `wayland-scanner` (for
  the wallpaper's xdg-shell glue; Ubuntu: `libwayland-dev`,
  `wayland-protocols`) and `libxkbcommon-dev`; to run on Ubuntu, also
  install `mir-graphics-drivers-desktop`
- GoogleTest, optional; without it the tests are skipped and the
  compositor still builds (Ubuntu: `libgtest-dev`)

```bash
cmake -B build
cmake --build build -j
ctest --test-dir build        # 19 tests over the pure simulation math
```

## Running

Easiest nested inside an existing desktop session:

```bash
WAYLAND_DISPLAY=wayland-99 ./build/derive
```

That opens the compositor as a window. Point clients at it from another
terminal with the same variable:

```bash
WAYLAND_DISPLAY=wayland-99 foot &
WAYLAND_DISPLAY=wayland-99 foot &
```

Click a window to focus it: the focused window never drifts. Drag with
Alt to reposition anything; the simulation adopts the new position and
drifts on from there. Move the cursor near an unfocused window and it
curves into orbit around it.

Tuning flags (also available as env vars and config entries, see
`--help`):

| Flag | Default | Meaning |
|---|---|---|
| `--drift-speed` | 40 | drift speed in px/s |
| `--drift-scale` | 0.0015 | field scale; smaller means broader currents |
| `--drift-evolve` | 0.03 | how fast the field itself changes |
| `--drift-stir` | 120 | peak speed of the pointer vortex; 0 disables |
| `--drift-seed` | 0 | field seed; 0 picks a random one per run |

`--drift-seed 7` (any fixed number) reproduces the same field every run.
On a TTY, Mir's DRM backend drives real hardware with the same binary,
though the nested window is the intended demo.
