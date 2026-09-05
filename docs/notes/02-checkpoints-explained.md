# 02: The build, checkpoint by checkpoint

What each checkpoint achieved and what every piece of the code is doing.
Grows as checkpoints land. Notes 00 and 01 cover the concepts; this one
covers the actual lines.

## C1: the skeleton

**What it achieved:** a compositor that builds, runs nested inside my
desktop, accepts clients, and behaves like a normal floating desktop. All
behavior inherited, none written. The point was to prove the plumbing so
that anything odd later is the fault of new code, not the setup.

### CMakeLists.txt

```cmake
pkg_check_modules(MIRAL miral REQUIRED IMPORTED_TARGET)
...
target_link_libraries(derive PkgConfig::MIRAL)
```

pkg-config is the system's phone book for installed libraries. The file
`miral.pc` on my machine records where miral's headers and shared library
live. `IMPORTED_TARGET` wraps all of that into one CMake target,
`PkgConfig::MIRAL`, so linking it gives the compiler the include path and
the linker the library in one line. `REQUIRED` makes configuration fail
loudly if miral is missing instead of failing weirdly at compile time.

C++23 with `CMAKE_CXX_STANDARD_REQUIRED ON`: fail if the compiler cannot
do C++23 rather than silently building as an older standard.

### main.cpp

```cpp
miral::MirRunner runner{argc, argv};

return runner.run_with({
    miral::set_window_management_policy<DriftWindowManager>(),
});
```

`MirRunner` is the compositor in a box. It takes argc/argv because Mir
owns command line parsing (that is how flags like
`--window-management-trace` work without me writing a parser).

`run_with` takes a list of configuration pieces and then blocks: inside
it Mir picks a backend (nested here, since I am inside a desktop
session), opens its Wayland socket, starts its threads, and runs until
quit.

The subtle line is `set_window_management_policy<DriftWindowManager>()`.
It does not create my class. It registers a factory. When the window
manager starts up, Mir calls the factory, constructs one
DriftWindowManager, and hands it the freshly made WindowManagerTools.
main never sees the object; Mir owns its whole lifetime. The template
also checks at compile time that my constructor accepts
`WindowManagerTools const&`, so getting the signature wrong is a compile
error, not a runtime surprise.

### drift_window_manager.h / .cpp (as of C1)

```cpp
class DriftWindowManager : public miral::FloatingWindowManager
```

Public inheritance: dérive is a floating window manager, plus overrides
to come. The base gives placement, click to focus, Alt-drag, Alt-Tab, and
the whole configure dance with clients. This one line is why C1 works
while being nearly empty.

The tutorial uses MinimalWindowManager instead. The miral 5.8 header on
my machine marks that class deprecated in its doc comment and points at
FloatingWindowManager. No compiler warning appears because it is not a
`[[deprecated]]` attribute; libmiral keeps a stable API and the attribute
would break downstream builds that use -Werror. Lesson: the tutorial
describes the past, the installed header describes the present.

```cpp
DriftWindowManager::DriftWindowManager(miral::WindowManagerTools const& tools) :
    FloatingWindowManager{tools},
    tools{tools}
{
}
```

The part after the colon is the member initializer list: base class
first, then members in declaration order, all initialized before the
constructor body runs. The same handle goes to two places because the
base keeps its copy private and my ticker needs one of its own.
WindowManagerTools is a thin handle over the real window manager, so the
copy costs nothing.

### What running it taught me

A compositor with no clients is a black window; nothing was broken, no
client had connected. And WAYLAND_DISPLAY means two things: to a client,
"which compositor to join"; to a Mir compositor, "the name of the socket
to create". Details in the process doc.

## C2: the heartbeat

**What it achieved:** a timer thread that moves every unfocused window
one pixel right, thirty times a second. Deliberately crude. It proves the
threading and locking path that every later feature (field drift, vortex)
will run through. After this checkpoint, the hard Mir-specific part of
the project is done.

### The thread

```cpp
std::jthread ticker;   // declared LAST in the class
```

`std::jthread` is C++20's self-cleaning thread: its destructor requests
stop and then joins. Combined with C++'s rule that members are destroyed
in reverse declaration order, declaring it last means the thread is
stopped first at shutdown, while everything its loop touches (like
`tools`) still exists. Declared first instead, the thread could still be
running while the rest of the object is being demolished under it. That
is a use-after-destruction race, the classic C++ lifetime bug, avoided
by declaration order alone.

```cpp
ticker{[this](std::stop_token stop)
{
    auto next = std::chrono::steady_clock::now();
    while (!stop.stop_requested())
    {
        next += tick_period;
        std::this_thread::sleep_until(next);
        this->tools.invoke_under_lock([this] { tick(); });
    }
}}
```

Piece by piece:

- The lambda gets a `stop_token`. When the jthread destructor requests
  stop, `stop.stop_requested()` turns true and the loop ends on its own.
- `steady_clock`, not the wall clock: the wall clock can jump (NTP sync,
  timezone). A clock that jumps would make windows lurch.
- `sleep_until(next)` with `next += tick_period` each round, instead of
  `sleep_for(33ms)`. sleep_for means "at least 33ms", so every tick's
  scheduling delay would be added to all the following ticks and the
  rhythm drags. sleep_until targets fixed points in time, like a
  metronome: one late beat does not delay the rest.
- `invoke_under_lock` is the only legal door into the window model from a
  thread that is not one of Mir's own. Mir is internally multi-threaded;
  the window data is shared paperwork, and this call takes the one key to
  the meeting room, runs my callback, and gives the key back. House
  rules: get in, be quick, get out. Never sleep or do slow work while
  holding it, because Mir's own threads are waiting for that key.

### The tick

```cpp
void DriftWindowManager::tick()
{
    auto const still = tools.active_window();

    tools.for_each_application([&](miral::ApplicationInfo& app)
    {
        auto const windows = app.windows();
        for (auto const& window : windows)
        {
            if (!window || window == still)
                continue;

            miral::WindowSpecification spec;
            spec.top_left() = window.top_left() + mir::geometry::Displacement{1, 0};
            tools.modify_window(tools.info_for(window), spec);
        }
    });
}
```

- `active_window()` read once per tick; the focused window is skipped.
  That is the core dérive rule: the window you are using never moves
  under you. Costs two lines.
- `auto const windows = app.windows();` iterates a copy. Moving windows
  can reorder the live list while I am walking it, the classic iterator
  invalidation problem. Photocopy the list, walk the photocopy, act on
  the originals.
- `if (!window ...)`: Window converts to bool because it wraps a weak
  reference to the underlying surface; a window can die between being
  listed and being touched.
- The move itself is a request, not a command. WindowSpecification is a
  form where you fill in only the fields you want changed; here just
  `top_left`. `modify_window` files the form through the proper channel
  so every part of Mir that tracks window state hears about the change.
  A raw `window.move_to()` exists but skips those notifications.
- Mir's geometry types are strongly typed: Point plus Displacement gives
  Point, and adding two Points does not compile. Hence
  `Displacement{1, 0}` rather than a bare +1. This catches real bugs at
  compile time.
- A pure position change needs no round trip to the client (the client's
  buffer is unchanged, it just gets composited somewhere else), which is
  exactly why drift is cheap.

### Known crudeness, on purpose

Windows creep off the right edge forever (boundaries come in C5) and
menus creep too (window type filtering comes with the particle layer).
C2's only job was proving the seam, and it did.

## C3: particles

**What it achieved:** the simulation now has its own state, separate from
Mir. Each drifting window is backed by a `Particle` with a floating point
position and a velocity. On screen it still looks like C2 (a constant
rightward current), but the motion now flows through the architecture the
field will plug into: pure math state on one side, a thin Mir adapter on
the other. Plus the filter for which windows drift at all, and cleanup
when windows close.

### particle.h

```cpp
struct Vec2 { double x, y; };   // plus +, -, * operators
struct Particle { Vec2 position; Vec2 velocity; };
```

Deliberately free of Mir types. This is the file unit tests will include
later without needing a compositor. Position is floating point because
per-tick motion is around a pixel; integer positions would round slow
drift down to zero movement forever.

### Which windows drift

```cpp
bool drifts(miral::WindowInfo const& info)
```

Only visible, parentless, regular top-level windows in the restored
state. Reasoning per rule:

- menus and tooltips (`mir_window_type_menu`, `tip`...) must stay glued
  to what spawned them, so only `normal`, `freestyle` and `utility` types
  qualify;
- anything with a parent (dialogs) is excluded; Mir moves children along
  with their parent through its own machinery, so a dialog rides its
  drifting owner for free;
- a maximized or fullscreen window drifting would just look broken, so
  only `mir_window_state_restored` drifts.

### Reconciliation, the interesting part

```cpp
auto [it, inserted] = particles.try_emplace(window);
```

`std::map<miral::Window, Particle>` works because Window defines
operator< (it is a thin handle over the surface). `try_emplace` either
finds the existing particle or creates one in place; `inserted` says
which happened. New windows get a particle seeded from their real
position.

```cpp
else if (as_point(particle.position) != actual)
{
    particle.position = as_vec(actual);
}
```

Every tick the simulation asks: is the window where I last put it? If
not, someone else moved it, most likely the user with an Alt-drag (the
inherited drag still works while a window is focused, and focused windows
are skipped here). In that case reality wins and the particle adopts the
window's real position instead of fighting the user or snapping the
window back. One comparison buys peaceful coexistence with every other
source of movement.

The comparison uses the rounded simulation position exactly so the
fractional part does not trigger false "someone moved it" hits: after our
own move, the window sits at the rounded position while the particle
keeps its fraction, and the two agree by construction.

```cpp
void advise_delete_window(miral::WindowInfo const& window_info) override
```

The advise_* family is Mir notifying the policy. When a window dies its
particle is erased, then the base class gets its turn. Without this the
map would slowly fill with entries for dead windows.

### The integration step

```cpp
particle.position = particle.position + particle.velocity * dt;
```

Velocity times timestep added to position: the simplest possible
integrator (explicit Euler). `dt` is the tick period in seconds, so
velocity is in honest pixels per second, not pixels per tick; if the tick
rate changes, apparent speed does not. C5 upgrades this with damping and
a clamp on dt.

## C4: the field

**What it achieved:** the drift became dérive. Window velocity now comes
from a flow field derived from Perlin noise, sampled at each window's
centre every tick. Windows follow curving, swirling currents that slowly
reroute over time, and every run gets a fresh field (seeded from
`random_device`).

### noise.h / noise.cpp

Classic 2D gradient noise, the thing p5.js calls `noise()`. The mental
model: a grid over the plane, a seeded random gradient direction at every
integer corner, and between corners you blend the corners' dot products
with a quintic smoothstep. Properties that matter here:

- deterministic for a seed (the permutation table is just 0..255 shuffled
  by a seeded mt19937, duplicated so index arithmetic never needs a
  bounds check);
- exactly zero at every lattice corner (the offset dotted with the
  gradient is zero there), which will make a nice unit test;
- smooth everywhere, no seams, because the fade curve has zero first and
  second derivative at cell edges;
- bounded, roughly [-1, 1].

The `grad` switch is the standard trick: use three bits of the hashed
corner to pick one of 8 fixed directions, return its dot product with the
offset. Cheaper than storing real vectors and looks identical.

### flow_field.h / flow_field.cpp

The important idea in the whole project. Treat noise as altitude, a
landscape of hills. The gradient points uphill. Rotate it 90 degrees:

```cpp
return {dy, -dx};
```

and you get a vector along the contour line instead. Anything that
follows contour lines swirls around hills and valleys and never piles up
anywhere, because contour-following flow does not converge. That is the
precise reason windows drift in currents instead of all collecting in one
corner. (The formal wording: a field derived from a scalar potential this
way is rotational and divergence free. The contour picture is the same
statement without the vocabulary.)

The derivatives are central finite differences:

```cpp
auto const dx = (noise.at(x + e, y) - noise.at(x - e, y)) / (2 * e);
```

No algebraic derivative needed; sample both sides and divide, like a
surveyor reading two altimeters. Central (both sides) is more accurate
than one-sided for the same two samples.

Time evolution: the sampling coordinates slide through noise space as t
grows, at different rates per axis so it never reads as a simple slide.
The landscape morphs, the currents reroute, nothing orbits forever.

### Wiring it in

Three constants in the .cpp for now (they become command line options in
C5): `drift_speed` scales field strength to px/s, `field_scale` maps
screen pixels to noise space (0.0015 makes one hill roughly 700 px, so a
laptop screen holds a couple of swirls), `field_time_scale` keeps the
field's own evolution down at tens-of-seconds pace.

The field is sampled at the window's centre, not its top-left corner,
because the centre is what visually rides the current; a corner sample
would make wide windows feel like they pivot around their corner. Field
magnitude varies with the local steepness of the potential, so some
currents genuinely run faster than others; windows can slow down in flat
regions and pick up speed in steep ones, which reads as organic rather
than broken.

## C5: stable integration, options, tests

**What it achieved:** the rough edges of the simulation, filed off. Three
features: (1) velocity easing, a real timestep with a clamp, and screen
edge reflection; (2) the tuning constants promoted to command line
options; (3) a GoogleTest suite over all the pure math. This is the gate:
dérive is complete here.

### Easing (approach)

```cpp
particle.velocity = approach(velocity, field * speed, response, dt);
```

Instead of setting velocity to the field's value directly, each tick it
covers `rate * dt` of the remaining distance to the target (capped at
arriving). When the field changes direction, a window banks into the turn
instead of snapping. The visible difference is enormous for four lines of
math. `velocity_response = 2.0` means a window covers most of the gap to
a new target inside a second.

### Real dt, clamped

C4 integrated with a constant dt equal to the tick period. C5 measures
the actual time since the last tick and clamps it:

```cpp
auto const dt = std::min(t - last_t, max_dt);
```

Two failure modes closed at once. Using measured time means a late tick
does not slow the world down (speed stays honest px/s). Clamping means a
*very* late tick (laptop suspend is the extreme case: dt would be hours)
advances the simulation by at most 100 ms instead of teleporting every
window through kilometres of noise space.

### Reflection

```cpp
reflect(particle, out_lo, hi, bounce);
```

`hi` is the largest allowed top-left, output size minus window size, so
the whole window stays on screen. Crossing an edge clamps position and
flips that velocity component, multiplied by `bounce = 0.5` so half the
energy is lost per hit and nothing ping-pongs forever. A window larger
than the screen collapses the box (`hi < lo`); reflect pins to the near
edge instead of oscillating, and there is a test proving it.

Both `approach` and `reflect` live in particle.h with no Mir types,
which is what makes them unit-testable.

### Command line options

`--drift-speed`, `--drift-scale`, `--drift-evolve`, `--drift-seed`, via
`miral::ConfigurationOption`. Mir parses options during startup, before
the window manager exists; the lambdas write into a DriftOptions struct
in main, and `set_window_management_policy` forwards that struct into
the policy constructor by reference. Seed 0 (the default) draws a random
seed per run; any other value makes the field fully reproducible, which
is useful for demos and debugging (`./derive --drift-seed 7` always
produces the same weather).

Free bonus from Mir: `--help` lists these options with their
descriptions, and each also works as an env var or config file line.

### Tests

Sixteen tests in three files, covering the properties the whole effect
depends on:

- noise: deterministic per seed, differs across seeds, exactly zero on
  lattice corners (a property of gradient noise worth pinning), bounded,
  continuous;
- flow field: deterministic, actually evolves with time, continuous in
  space (one pixel over, nearly the same current, or motion would
  jitter), bounded;
- particle: approach converges without overshoot and arrives instantly
  at high rate; reflect clamps and flips with damping, leaves interior
  particles alone, and survives the window-bigger-than-screen case.

The test binary compiles noise.cpp and flow_field.cpp but never links
Mir; the CMake block only builds it if GoogleTest is installed, so the
compositor itself builds fine on a machine without gtest.
