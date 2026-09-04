# dérive

A Wayland compositor built on [Mir](https://github.com/canonical/mir) where
windows slowly drift across the screen along an evolving vector field, like
leaves on water. The focused window stays put, so the thing you are actually
using never moves under you.

"Dérive" is French for drift. It is also the Situationist word for wandering
through a city with no destination and letting the streets pull you along.
Same idea here: the desktop is the city and the windows are the wanderers.

**Status: in progress.** [`ROADMAP.md`](ROADMAP.md) has the build plan.
[`PROCESS_AND_CHOICES.md`](PROCESS_AND_CHOICES.md) is the running log of
decisions and mistakes.

## Design in short

The simulation itself is plain C++ with no compositor types in it: particles
with a position and a velocity, pushed around by a vector field derived from
a scalar noise potential. Mir only appears at the edges. A
`WindowManagementPolicy` maps live windows onto particles, and a short
locked section writes the integrated positions back through
`modify_window`. The behavior is useless on purpose, which the brief
explicitly allows.

## Building and running

(filled in as checkpoints land)
