# Process and choices

Running log of how this was built and why, in order. Mistakes included.

## Setup and the tutorial

Worked through the official write-your-first-wayland-compositor tutorial.
Six lines: `MirRunner` plus `MinimalWindowManager`. Ran it nested inside my
KDE Wayland session and connected a client to it.

Environment: Arch Linux, Mir 2.28 / miral 5.8.0 (AUR), CMake, C++23.

First real finding: the tutorial says to use `MinimalWindowManager`, but
the miral 5.8 header on my machine marks that class deprecated and points
at `FloatingWindowManager` instead. There is no compiler warning because
the deprecation is only in the doc comment, not a `[[deprecated]]`
attribute (libmiral promises a stable API, and the attribute would break
downstream `-Werror` builds). So the tutorial code compiles silently while
the header says "old road". I went with the header.

## Choosing the idea

Before committing to anything I looked at what already exists on Mir: the
independent libmiral projects on GitHub (there are only about fifteen), the
egmde / Miriway / miracle-wm write-ups, and the Mir team's own few-hours
workshop repo. Useful findings:

- Yeet (momentum windows with an animation thread) shows that timer-driven
  window motion is a good size for a short exercise.
- A drift/repulsion floating layout was proposed in the driftwm
  discussions but never built.
- Nobody on Mir has shipped a flow field.

The idea: **dérive**. Unfocused windows drift along an evolving vector
field. The focused window holds still. Interesting but not useful, which
the brief says is fine.

Why this one: my background is creative coding (I was a p5.js core
contributor), and the flow field is *the* classic creative-coding sketch.
This treats the window manager itself as the sketch, with windows as the
particles. I also recently built a Wayland kiosk compositor at a much lower
layer (Smithay, in Rust), where I hand-rolled the things Mir gives you for
free. Rebuilding a creative desktop behavior on Mir is a chance to see
which parts the policy model covers, which parts I own, and where the
abstractions differ.

Field construction: a 2D vector field derived from a scalar noise potential
using central finite differences. I tried to be precise with the wording
here. Sampling x and y noise independently gives jittery paths; deriving
both components from one potential gives smooth rotational structure,
swirls and currents, and it stays deterministic and testable.

Considered and cut:

- A "focus gravity well" (the focused window bending the field nearby).
  Too subtle. If a reviewer has to squint to notice a feature, it does not
  belong in a short submission. The pointer vortex idea (extension E1)
  expresses the same model in a way you can actually see.
- Custom rendering. The policy layer is the right altitude for the time
  box. Below it is where the unfinished hobby projects live.
- Window collisions. That is a physics engine, which is a different
  project.
- Wrapping at screen edges. Reflection is safer: a window should never be
  stranded off-screen.
- Multi-output. One output is enough for the demo.

## Checkpoint log

### C1, skeleton

Wrote the CMake file and a `DriftWindowManager` that subclasses
`FloatingWindowManager` and changes nothing. Built clean.

First run taught me more than expected. I started it with
`WAYLAND_DISPLAY=wayland-99 ./build/derive`, got a black window, and sat
there wondering what was broken. Nothing was. A compositor with no clients
has nothing to draw. I had not launched a client at it.

Second lesson from the same log: `WAYLAND_DISPLAY` means two different
things depending on who reads it. To a client it says which compositor to
connect to. To a Mir compositor it names the socket it will *create*. So
setting it to wayland-99 also hid my desktop's real socket from Mir, and
Mir quietly fell back to nesting via X11 (the log shows `mir:x11` being
selected). Fine for development, but worth knowing.

With derive running and `WAYLAND_DISPLAY=wayland-99 foot` in a second
terminal, foot appeared inside, and its startup warnings were a nice live
demo of Wayland capability negotiation: it noticed the compositor does not
advertise primary selection, server-side cursors, or toplevel icons, and
fell back gracefully on all three.

Verified by hand: typing goes to the focused window, Alt-drag moves a
window, a second foot gets placed sensibly, Alt-Tab switches focus. All of
that is inherited from `FloatingWindowManager`; I wrote none of it, which
is the point of C1.

### C2, heartbeat

A `std::jthread` that wakes every 33 ms and moves each unfocused window
one pixel right through `invoke_under_lock`. Ugly motion, but it proves
the one genuinely Mir-specific piece of the whole project: my thread is
not one of Mir's threads, so the only legal way to touch the window model
is that locked callback.

Two decisions worth recording:

- `sleep_until` on a steady clock instead of `sleep_for(33ms)`.
  sleep_for means "at least 33 ms", so every tick's scheduling delay
  would be added to all the ticks after it and the cadence drags.
  Targeting fixed points in time keeps the rhythm even when one tick is
  late.
- The jthread is the last member of the class. C++ destroys members in
  reverse declaration order, so the thread gets stopped and joined before
  the members its loop uses are torn down. Declared first, shutdown would
  be a use-after-destruction race.

Watching it run: the unfocused foot creeps right, clicking it freezes it
and the other one starts moving. Windows sail off the right edge forever
(boundaries are a C5 problem) and menus creep too, which made it obvious
that "which windows should drift at all" is a real question, answered in
C3.

### C3, particles

Split the simulation from Mir. Each drifting window is now backed by a
`Particle` with a floating point position and a velocity, in a file with
no Mir types in it, so the math can later be unit tested without a
compositor. On screen it still looks like C2; underneath, the motion goes
through the structure the flow field will drop into.

The part I find most satisfying is reconciliation. Every tick the sim
asks: is this window where I last put it? If not, someone else moved it
(in practice, me, Alt-dragging), and the particle adopts the window's
real position instead of fighting back. Dragging a window and watching it
drift onward from where I dropped it was the first moment this felt like
a system rather than a hack.

Also in this checkpoint: only visible, parentless, regular top-level
windows in the restored state drift (menus stopped creeping, maximized
windows stay put, dialogs ride along with their parent through Mir's own
child handling), and particles are erased in `advise_delete_window` so
closed windows do not leak simulation state.

### C4, the field

Wrote the noise and the field: hand-rolled 2D gradient noise (the thing
p5.js calls `noise()`, which I have used for years without ever building
it), then a flow field that samples the noise as a height map, takes the
slope with central finite differences, and rotates it 90 degrees so the
flow follows contour lines instead of running uphill. Contour-following
flow never converges anywhere, which is the whole reason windows ride
currents instead of collecting in a corner.

Velocity now comes from the field, sampled at each window's centre (the
centre is what visually rides the current; a corner sample makes wide
windows feel like they pivot). Three constants control the feel: speed,
spatial scale (0.0015 puts one noise hill at roughly 700 px, a couple of
swirls per laptop screen), and how fast the field itself evolves. They
become command line flags in C5.

First run with three foot windows: they actually swirl. Different parts
of the screen flow in different directions, windows slow down in flat
regions of the potential and speed up in steep ones, and after a minute
the currents themselves had rerouted. Each launch seeds a new field from
`random_device`, so every run is a different weather system.

Still on the C5 list: windows eventually wander off-screen (boundary
reflection), and a scheduling hiccup would jump them (dt clamp).

### C5, stable integration, options, tests

The finishing pass on the simulation, three pieces.

Integration: velocity now eases toward the field's target instead of
being set to it, so windows bank into turns rather than snapping when
the current changes. The timestep is measured rather than assumed, and
clamped at 100 ms, because the worst case is real: suspend the laptop
overnight and an unclamped dt would advance the simulation by hours in
one tick and teleport everything. Screen edges reflect with half the
energy lost per bounce, and the window-larger-than-screen case pins to
the near edge instead of oscillating.

Options: the tuning constants became `--drift-speed`, `--drift-scale`,
`--drift-evolve` and `--drift-seed` through miral::ConfigurationOption.
Getting `--help` output, env var support and config file support for
free from four small declarations is the nicest bit of miral I have
touched. Seed 0 means random per run; a fixed seed reproduces the exact
same field, which made the rest of the testing much easier.

Tests: fifteen GoogleTest cases over the pure math (the commit message
says sixteen; I miscounted, and history stays as written). The ones I care
about most: noise is exactly zero at lattice corners (a real property of
gradient noise, and a test that would catch a broken permutation table),
the field is continuous in space (one pixel over, nearly the same
current, which is the difference between drift and jitter), and reflect
survives a window bigger than the screen. None of the tests link Mir;
splitting the math into Mir-free files back in C3 paid off exactly here.

This is the gate from the roadmap: dérive is complete and submittable at
this commit. The pointer vortex and the field wallpaper stay on the
extensions list, designed but not built; with the submission planned for
tomorrow evening, a clean core beats a rushed extension.

### E1, pointer vortex

The first extension past the gate: the cursor stirs the current. Moving
the pointer adds a vortex to the field, so nearby unfocused windows
circle it and windows further out barely notice.

The vortex is one pure function in `vortex.h`, built from parts the
project already trusts. The velocity is the offset from the cursor
rotated 90 degrees, the same move that turned the noise gradient into
the flow field, so it circulates instead of attracting or repelling.
The magnitude is shaped so it is zero at the cursor itself (the cursor
usually sits over the focused window, and a window right beside it
should be stirred, not flung), peaks at exactly the configured strength
at a fixed radius, and fades smoothly beyond. Writing it as one fraction
with r squared in the denominator avoids both the square root and the
divide-by-zero at the centre, so there is no special case.

The Mir side is deliberately thin: `handle_pointer_event` records the
cursor position and forwards to the base class, because Alt-drag and
click-to-focus live in that same hook and swallowing the event would
break them. The hook runs under the model lock and the tick reads the
position inside `invoke_under_lock`, so two plain doubles are enough,
no atomics. Until the first pointer event arrives there is no vortex at
all, rather than a phantom one at (0,0).

The tests taught me something. I asserted that the vortex velocity is
exactly perpendicular to the offset from the cursor, since algebraically
the dot product cancels to zero. It failed: the two products round
independently in floating point, so the "zero" lands a few trillionths
off. The fix is a tolerance scaled by the magnitudes involved. A nice
concrete reminder that algebraic identities survive in doubles only
approximately.

The strength became `--drift-stir`; setting it to 0 turns the feature
off, which also keeps the core behavior reachable for comparison.

Watching it run: circling the cursor near an unfocused window pulls it
into a slow orbit, and stepping the flag through 0, the default 120 and
400 goes from plain field drift to a gentle stir to windows visibly
chasing the cursor. This is what the cut focus well wanted to be: the
same idea, but you can see it.
