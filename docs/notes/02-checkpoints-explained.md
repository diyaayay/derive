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

Fifteen tests in three files, covering the properties the whole effect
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

## E1: the pointer vortex

**What it achieved:** the cursor stirs the current. Circling the mouse
near an unfocused window pulls it into a slow orbit; windows far from
the cursor barely notice. The first extension past the gate, and the
visible replacement for the focus-well idea that was cut during
planning.

### vortex.h, the math

The entire feature's behavior is one pure function:

```cpp
constexpr Vec2 vortex(Vec2 position, Vec2 centre, double radius, double strength)
{
    auto const d = position - centre;
    auto const k =
        2.0 * radius * strength / (d.x * d.x + d.y * d.y + radius * radius);
    return Vec2{-d.y, d.x} * k;
}
```

Direction first. `d` is the offset from the cursor to the window centre.
`{-d.y, d.x}` is `d` rotated 90 degrees, the exact same move that turned
the noise gradient into the flow field back in C4. A velocity
perpendicular to the offset circulates: it neither pulls windows into
the cursor nor pushes them away, it swings them around it. (With screen
y pointing down, this rotation runs clockwise. Swap the signs to reverse
the spin.)

Magnitude next, and this is where the shape of the fraction earns its
keep. `{-d.y, d.x}` has length r (rotation preserves length), so the
speed comes out to

    |v| = 2 * radius * strength * r / (r^2 + radius^2)

Walk the curve: at r = 0 it is zero; it climbs, peaks at exactly
r = radius, and falls off toward zero far away. Two of those properties
were design requirements:

- Zero at the centre. The cursor spends most of its life over the
  focused window, and the window right beside the pointer should be
  stirred, not flung. A magnitude like `strength / r` would do the
  opposite: infinite speed at the centre.
- The peak value is exactly `strength`. Set r = radius in the formula:
  2 * radius * strength * radius / (2 * radius^2) = strength. That is
  what the leading `2.0 * radius` is for. Without it the peak would be
  `strength / (2 * radius)`, and the flag's number would mean nothing a
  human could reason about. With it, `--drift-stir 120` reads as "at the
  sweet-spot distance, windows are pushed at 120 px/s".

Also worth noticing what the formula avoids. The naive construction
normalizes the direction (divide by r, needing a sqrt and a special case
at r = 0) and then multiplies by a magnitude curve. Folding both into
one fraction with r^2 in the denominator means no square root, no
division by zero, no branch. The function is total: every input has a
sensible output.

### The Mir edge: handle_pointer_event

```cpp
bool DriftWindowManager::handle_pointer_event(MirPointerEvent const* event)
{
    using namespace miral::toolkit;
    pointer = Vec2{
        mir_pointer_event_axis_value(event, mir_pointer_axis_x),
        mir_pointer_event_axis_value(event, mir_pointer_axis_y)};

    return FloatingWindowManager::handle_pointer_event(event);
}
```

- `handle_*` is the family of hooks where the policy sees input and may
  act. This one fires on every pointer motion, button, and scroll.
- The axis accessors come from `<miral/toolkit_event.h>`, miral's stable
  wrapper over Mir's C event API. `mir_pointer_axis_x/y` are absolute
  compositor coordinates, the same space the windows live in, so the
  position can be compared with window centres directly.
- The return forwards to the base class, and this is load-bearing:
  Alt-drag and click-to-focus are implemented *in this same hook* in
  FloatingWindowManager. Returning `true` ("I consumed this") without
  forwarding would silently break both. The pattern mirrors
  advise_delete_window in C3: do the local bookkeeping, then let the
  base do its job.

The stored position is

```cpp
std::optional<Vec2> pointer;
```

`optional` instead of a plain Vec2 for one honest reason: before the
first pointer event there is no cursor position, and a default of
`{0, 0}` would put a phantom vortex in the top-left corner of the
screen. Empty means no vortex, which is the truthful default.

No atomics, no mutex of our own, even though the hook and the ticker are
different threads. Both touches of `pointer` happen under the same lock:
Mir calls handle_pointer_event with the model lock held, and the tick
runs inside invoke_under_lock. The lock we already pay for covers this
too. Knowing which invariant makes the shortcut safe (and writing it
down) is the difference between a data race and a design.

### Wiring into the tick

```cpp
auto target = field.at(centre, t) * options.speed;
if (pointer && options.stir != 0.0)
    target = target + vortex(centre, *pointer, stir_radius, options.stir);

particle.velocity = approach(particle.velocity, target, velocity_response, dt);
```

The vortex adds to the field's target velocity before easing, so both
influences pass through the same `approach` smoothing; the stir banks
and settles exactly like the field drift does, rather than being bolted
on after. Vector fields compose by addition, which is why this is one
`+` and not a blend mode.

The focused window is untouched for free: the tick skipped it before the
target is ever computed, so the dérive invariant (the window you are
using never moves) holds without any new code.

`stir_radius` stays a named constant (300 px) while `strength` became
the `--drift-stir` flag: strength is the knob people actually want to
turn, radius mostly trades against screen size. Promoting it later is a
three-line change in main.

### What the tests taught me

Four new cases in vortex_test.cpp: tangential everywhere, calm at the
centre, peak exactly at the radius then fading, linear in strength.

The tangential test failed on the first run, instructively. The claim
"velocity is perpendicular to the offset" means the dot product
`v.x * d.x + v.y * d.y` is zero, and algebraically it cancels exactly.
In doubles it does not: the two products are rounded independently
before the subtraction, so the result lands a few trillionths off zero
(about 4e-12 in the failing run). EXPECT_DOUBLE_EQ allows only 4 ulps
around zero, which is a spectacularly tiny window, so it failed on
values that are, for every physical purpose, zero.

The fix is a tolerance proportional to the magnitudes being multiplied
(`1e-12 * |v| * |d|`), which makes the test scale-free instead of
depending on how big the numbers happen to be. General lesson worth
keeping: algebraic identities survive floating point only approximately,
and a test of one should say "zero relative to the operands", never
"exactly zero".

## E2: the visible field

**What it achieved:** a wallpaper that draws the live flow field as
faint streamlines behind the windows. The mechanism the whole project
runs on becomes visible: you can see the current a window is about to
ride before it rides it.

### shared_field.h: one field, two readers

```cpp
struct SharedField
{
    std::atomic<std::shared_ptr<FlowField const>> field;
    std::chrono::steady_clock::time_point start;
    double t() const;
};
```

The policy integrates windows through the field; the wallpaper draws
it. The roadmap rule ("never a second copy of the math") is enforced by
there being exactly one FlowField object, created by the policy and
published through this holder.

Why atomic: the publish happens on Mir's startup path while the
wallpaper thread may already be polling for it. `atomic<shared_ptr>`
(C++20) makes the handoff race-free. There is also a subtler guarantee
riding on it: `start` is written *before* the store, and the wallpaper
reads it only *after* a successful load, so the atomic's ordering makes
the plain `start` field safe too, the same publish-then-read pattern
that made the pointer members safe in E1 (there the model lock provided
the ordering; here the atomic does).

Why the ctor cannot just own the field like before: the ticker thread
starts in the member initializer list, before the constructor body
runs. The body sets `start`, then stores the field; until that store
lands, `tick()` loads a null pointer and simply returns. Publishing in
dependency order replaces a lock.

Reading it needs care in only one place: `tick()` loads the shared_ptr
once per tick into a local, so the field cannot disappear mid-tick, and
`FlowField::at` is const with no mutable state, so concurrent reads
from two threads are safe by construction.

### The wallpaper is a Wayland client

`StartupInternalClient` runs the wallpaper on its own thread, handing
it a connected `wl_display*`. From there it is a textbook Wayland
client, the same code an external program would contain, which is the
point: notes 00 and 01 described this protocol from the client side,
and here the project contains both halves of the conversation.

The opening dance in wallpaper.cpp:

```cpp
auto* const registry = wl_display_get_registry(display);
wl_registry_add_listener(registry, &registry_listener, &c);
wl_display_roundtrip(display);
```

Ask the registry what globals exist; bind `wl_compositor` (makes
surfaces), `wl_shm` (shared-memory buffers), `xdg_wm_base` (real
windows). The roundtrip blocks until the server has answered, so after
it the three pointers are either set or genuinely absent.

Wayland's C API has no closures; every listener is a struct of function
pointers plus a `void* user_data`. The `Client` struct plays the role
of `this`, threaded through every callback.

Then surface, xdg_surface, toplevel, and the commit with no buffer
attached, which means "I exist, tell me my configuration". The server
answers with a toplevel configure (the size to be) and an xdg_surface
configure (a serial to ack). Only after ack may the client attach a
buffer of that size. This is the configure/ack contract from note 00,
now experienced from the client end.

### The policy's half: place_new_window

```cpp
if (requested_specification.name().is_set() &&
    requested_specification.name().value() == wallpaper_name)
{
    spec.state() = mir_window_state_fullscreen;
    spec.depth_layer() = mir_depth_layer_background;
    spec.focus_mode() = mir_focus_mode_disabled;
}
```

The client sets its title to `derive-wallpaper`; the policy watches for
that name in place_new_window and rewrites the placement: fullscreen
(so the configure the client receives carries the output size),
background depth layer (windows always composite above it), focus
disabled (clicking the desktop background must not defocus anything;
also, if the wallpaper could hold focus, "the focused window never
drifts" would exempt it, which happens to be harmless since fullscreen
windows never drift anyway, but the wallpaper simply should not be in
the focus chain at all).

The standard tool for wallpapers is the layer-shell protocol, and not
using it is a considered choice: layer shell exists so *external,
unprivileged* clients can request special placement. This client ships
inside the compositor and the policy is ours, so a title match and
three spec fields do the job with no extra protocol dependency. When
you are the window manager, you can just decide.

The `--window-management-trace` log confirms the whole exchange: the
requested spec arrives `state=restored`, leaves `state=fullscreen,
depth_layer=0`, a configure of 1280x1008 goes out, the resize comes
back, and `active_window` stays null afterward.

### Buffers: what "shared memory" concretely means

```cpp
auto const fd = memfd_create("derive-wallpaper", MFD_CLOEXEC);
ftruncate(fd, size);
mmap(...); wl_shm_create_pool(c.shm, fd, size);
```

An anonymous in-memory file, mapped by the client, its fd handed to the
compositor, which maps the same pages: both sides now look at the same
pixels, no copying. Two buffers live in one pool because the compositor
may still be reading the frame on screen while the next one is drawn;
`wl_buffer.release` events flip the `busy` flags. Skipping a frame when
both are busy is correct backpressure, not an error.

Pixel format `XRGB8888`: 4 bytes per pixel, no alpha needed for an
opaque background.

### The event loop and shutdown

```cpp
pollfd fds[] = {{wl_display_get_fd(display), POLLIN, 0},
                {wake_fd[0], POLLIN, 0}};
poll(fds, 2, redraw_ms);
```

One poll multiplexes three concerns: server events (dispatch them), the
stop signal, and a ~66 ms timeout that paces redraws. Fifteen frames a
second is deliberate: the field evolves over tens of seconds, and a
wallpaper should cost almost nothing.

stop() is the self-pipe trick: set an atomic flag, write one byte into
a pipe the loop polls. Without the pipe, a stop request would wait out
whatever remained of the current poll timeout; with it, the poll wakes
immediately. The runner calls stop through StartupInternalClient's
handle_stop callback, and the thread must actually return for the
compositor to finish shutting down (the header says so explicitly:
"this must exit").

### Drawing streamlines

Seeds sit on a grid, jittered by a hash of the cell coordinates rather
than by a random generator, so the seed positions are identical every
frame and the only motion on screen is the field's own evolution.
Random jitter would make the texture boil.

Each line integrates through the field with a fixed arc length per
step:

```cpp
pos = pos + v * (step_px / speed);
```

Dividing by the field's speed normalizes the step, so lines have even
texture in fast and slow regions (the windows, by contrast, do feel the
magnitude; the wallpaper shows direction, the windows show strength).
Brightness follows `sin(pi * i / steps)`, fading in and out so lines
have soft ends, and plotting is additive so crossings glow slightly.

### Build system

xdg-shell glue is not a library anyone links; every client generates it
from the protocol XML at build time with wayland-scanner. CMake gained
that custom command, a wayland-client dependency, and `C` next to `CXX`
in the project line because the generated file is C. This is the same
machinery every Wayland client's build contains, worth having done once
by hand.
