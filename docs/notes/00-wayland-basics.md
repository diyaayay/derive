# 00: Wayland from first principles

My ground-floor notes: what a display server is, what Wayland actually
specifies, and the handful of concepts everything else here builds on.

## The problem

Many applications, one screen, one keyboard, one mouse. Someone has to:

1. decide which pixels from which app end up where (compositing),
2. decide which app receives each keystroke and pointer event (input
   routing),
3. decide where windows go and which one is focused (window management),
4. talk to the hardware: GPU, displays, input devices (display server).

That someone is the compositor. X11 split these jobs across the X server
and a separate window manager, and every client could snoop on every
other's windows and input. Wayland merges all four roles into one process
and makes isolation the default: a client sees only its own windows and
only the input meant for it.

## What Wayland actually is

Not a library and not a server. It is a protocol: a spec for messages over
a Unix socket between clients and the compositor.

- Everything is an object with an id, an interface (its type, like
  `wl_surface` or `wl_seat`), requests (client to compositor) and events
  (compositor to client). Structurally it is RPC, very close in spirit to
  JSON-RPC/LSP, just binary.
- At connect time the client binds the registry and the compositor lists
  its globals, meaning the interfaces it supports. This is capability
  negotiation. Whatever the compositor does not advertise, clients have to
  live without.
- The core protocol is tiny on purpose. Everything real is an extension:
  xdg-shell for desktop windows, layer-shell for panels and wallpapers,
  and dozens more. The compositor picks which ones to speak. Mir handles
  the important set for us.

## The pixel path: surfaces and buffers

- A `wl_surface` is a client's canvas.
- The client renders into a buffer (shared memory, or a GPU buffer passed
  zero-copy as a dmabuf), attaches it to the surface, and commits. The
  commit is atomic. The compositor never shows half an update; "every
  frame is perfect" is the Wayland slogan for this.
- The compositor composites all visible surfaces into the screen image,
  tracking damage so unchanged pixels are not redrawn.
- Frame callbacks pace clients: "your frame was shown, good time to draw
  the next one". Clients that are not visible do not burn CPU.

## From surface to window: xdg-shell

A raw surface has no idea of "window": no title, no maximize, no close.
xdg-shell adds the desktop vocabulary.

- An xdg_toplevel is a normal window. An xdg_popup is a menu or tooltip,
  always anchored to a parent.
- Sizing is a negotiation, not a command. The compositor sends a configure
  event ("be 800x600, you are active"), the client acks and commits a
  matching buffer. The compositor requests, the client complies. This is
  exactly why Mir's policy API is phrased as "request a change"
  (`WindowSpecification`, `modify_window`) rather than "set the window".
- Windows have states (maximized, fullscreen, activated, restored...).
  These show up in Mir as `MirWindowState`. dérive will only drift windows
  in the restored, free-floating state.

## Input: the seat

A `wl_seat` groups keyboard, pointer, and touch as one logical user. The
compositor alone decides which surface has keyboard focus and where the
pointer is. Clients never see input meant for someone else. Focus policy
is invisible to the protocol, which is why "the focused window is the one
that stands still" needs no protocol work at all. It is purely our
decision.

## Where the compositor meets hardware

On real hardware the compositor opens the GPU through DRM/KMS, input
through libinput, and gets device access without root through a session
broker (libseat or logind). Nested inside another desktop it just runs as
a window of the host compositor. Mir ships both paths and picks one at
startup. Policy code never notices the difference.

## Quick vocabulary

| Term | Meaning |
|---|---|
| compositor | the one process doing display server + WM + compositing + input |
| registry / globals | capability advertisement at connect time |
| `wl_surface` | a client's canvas |
| buffer / commit | atomic content update |
| damage | "these pixels changed", the basis for cheap redraws |
| frame callback | "shown; draw the next when ready" |
| xdg_toplevel / popup | a window / an anchored menu |
| configure / ack | compositor requests state and size, client complies |
| `wl_seat` / focus | one logical user; compositor routes input |
| nested vs DRM backend | run as a window for dev, own the GPU for real |

## Reading

- The Wayland Book: https://wayland-book.com
- Protocol browser: https://wayland.app (xdg-shell is the one worth a skim)
