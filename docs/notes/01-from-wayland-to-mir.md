# 01: From Wayland to Mir

What Mir is, how it thinks, and the mental model needed before writing a
policy. Builds on note 00.

## Where Mir sits

Three ways to build a Wayland compositor today:

1. By hand on a toolkit of parts: wlroots (C) or Smithay (Rust). You
   assemble the event loop, the backends, the protocol handlers, the
   renderer. Total control, total responsibility.
2. On Mir: a C++ library collection that ships the whole engine (backends,
   GL rendering, damage tracking, input, the Wayland frontend, XWayland)
   and asks you for one thing, policy. You describe how windows behave and
   Mir does the rest.
3. Fork a desktop compositor like KWin or Mutter. Heavyweight, rarely done.

Having built on Smithay before: everything I hand-assembled there (the
calloop event loop, winit/udev backends, seat handling, the xdg-shell
configure dance) already exists inside Mir. The 6-line tutorial compositor
is equivalent to a few thousand lines at the Smithay layer. That is Mir's
whole thesis: compositors for devices and shells should share one heavy
engine and differ only in policy.

## libmiral, the policy API

Raw libmirserver changes with Mir's internals, so the team tells everyone
to build against libmiral ("Mir Abstraction Layer"), which keeps a stable
API. Its shape:

- **`MirRunner`**: the compositor object. Owns startup and shutdown,
  backend selection (nested in a session, or DRM/KMS on a TTY, picked
  automatically), the Wayland socket, the internal threads.
  `runner.run_with({...})` starts everything and blocks.
- **Config components**: `run_with` takes a list of small objects that
  each add one capability: a window management policy, a keymap, external
  client launching, command line options, extra Wayland extensions.
- **`WindowManagementPolicy`**: the class you actually write. Mir calls
  its hooks on window lifecycle and input. Naming convention worth
  memorizing: `handle_*` are client requests you may act on or ignore,
  `advise_*` are notifications where you update your own state but do not
  touch the model, `confirm_*` are Mir proposing a placement and you
  returning the final answer.
- **Stock policies**: `FloatingWindowManager` gives normal floating
  behavior (placement, click to focus, Alt-drag, Alt-Tab). Subclass it and
  override only what should differ. `MinimalWindowManager` is the one the
  tutorial uses, deprecated in the 5.8 header.
- **`WindowManagerTools`**: the handle a policy uses to act.

  | Call | Meaning |
  |---|---|
  | `for_each_application(fn)` | visit every app; `.windows()` lists its windows |
  | `active_window()` | the focused window |
  | `info_for(window)` | the `WindowInfo`: state, type, parent |
  | `modify_window(info, spec)` | request changes via a `WindowSpecification` |
  | `invoke_under_lock(fn)` | run `fn` holding the model lock (see below) |

- **`WindowSpecification`**: a bag of optional fields. Set only what
  should change and Mir applies it. This is the C++ face of the xdg-shell
  configure idea: you request a new state, you do not mutate the window.

## Threading, the one big difference

A Smithay/calloop compositor is single threaded, so nothing races. Mir is
internally multi-threaded. Policy hooks are called with the window-model
lock already held. Any other thread (a timer, an animation loop) must go
through the one sanctioned door:

```cpp
tools.invoke_under_lock([&] { /* query and modify windows here */ });
```

Rules that follow:

- Do slow work outside the lock. Keep the locked section short.
- Never sleep inside it.
- Do not cache `Window` or `WindowInfo` references across ticks.
  Reconcile against the live set each tick instead.
- A thread owned by the policy must stop before the policy dies. C++
  destroys members in reverse declaration order, so a `std::jthread`
  declared last is stopped and joined first, before the members its loop
  uses disappear.

## Nested running, the dev loop

`WAYLAND_DISPLAY=wayland-99 ./derive` starts the compositor as a window
inside the desktop session. The same variable given to a client
(`WAYLAND_DISPLAY=wayland-99 foot`) makes it connect to derive instead of
the desktop. Note the double meaning: to a compositor the variable names
the socket it creates, to a client it names the socket to join.

## Reading

- Tutorial: canonical.com/mir/docs/stable/tutorial/write-your-first-wayland-compositor/
- Introducing the MirAL API: canonical.com/mir/docs/latest/reference/introducing_the_miral_api/
- The MirAL story (why policy is the abstraction): ubuntu.com/blog/the-miral-story
- egmde series, a shell built one blog post at a time:
  discourse.ubuntu.com/t/egmde-wayland-reboot/4911
- The Mir team's own short workshop, one feature per commit:
  github.com/canonical/mir-frankfurt-workshop
- The headers this project compiles against: /usr/include/miral/miral/
