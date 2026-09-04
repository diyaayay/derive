# Roadmap

One feature per commit, so the git log reads as the build story. The core
has to be submission-ready before any extension starts.

## Core

- [ ] **C1, skeleton.** CMake plus a `FloatingWindowManager` subclass that
      changes nothing. Proves the build system works, the compositor runs
      nested, and a client can connect.
- [ ] **C2, heartbeat.** A timer thread moves every unfocused window 1 px
      per tick through `invoke_under_lock`. Ugly by design. This proves the
      threading and locking seam, which is the hardest Mir-specific part,
      as early as possible.
- [ ] **C3, particles.** Pure `Particle {position, velocity}` state,
      reconciled against live windows each tick. A thin Mir adapter applies
      positions. State gets cleaned up when windows close.
- [ ] **C4, the field.** Seeded 2D gradient-noise potential, vector field
      from its finite-difference derivatives, windows follow the current.
      The focused window is exempt.
- [ ] **C5, stable integration.** Velocity with damping, a timestep clamp,
      boundary reflection, tuning flags, GoogleTest over the pure math.
      **Gate: at this point dérive is complete and submittable.**

## Extensions, only after the gate, in this order

- [ ] **E1, pointer vortex.** The cursor stirs the current and nearby
      windows respond.
- [ ] **E2, visible field.** A `StartupInternalClient` wallpaper draws the
      same FlowField state as faint streamlines. Not a second copy of the
      math; it must read the same field.

## Out of scope

Custom rendering, window collisions, multi-output physics, shell panels,
packaging. Reasons are in `PROCESS_AND_CHOICES.md`.

## Shipping

Delivered as a tar.gz of the working tree including `.git`, since the
commit history is part of the documentation. Build artifacts excluded:

```bash
cd ~/Projects && tar -czf derive.tar.gz --exclude=derive/build derive/
```

Before submitting: untar into a scratch directory, build that copy from
scratch, run the tests, and follow the README run steps as written.
