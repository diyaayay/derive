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

