# Headless logic-mode spike

This branch contains a Linux headless mode intended for deterministic
simulation experiments:

```sh
./th06 --headless --seed 7 --max-ticks 3600 \
  --practice-stage 6 --difficulty 3 --character 0 --shot-type 0 \
  --actions actions.txt --trace trace.jsonl --auto-shoot
```

`--headless` forces SDL's dummy video and audio drivers, disables music and
sound effects, fixes frameskip to zero, skips the draw chain and buffer swaps,
and advances the calc chain without wall-clock frame pacing. `--seed` accepts a
16-bit initial game RNG seed. `--max-ticks` bounds successful calc-chain ticks;
zero means unlimited. Headless runs do not overwrite the user's game config.

Direct Practice startup accepts stages 1 through 6, difficulty 0 through 3,
and the two character and shot-type indices. It reproduces the state transition
made by the generic Practice menu rather than automating the menu. An action
file contains either one action per line or `<repeat-count> <action>`. The
accepted vocabulary is the repository's 18 movement actions (`stay`, the eight
directions, and their `_fast` variants). Bomb is not representable; malformed,
unknown, forbidden, or exhausted action streams fail closed. `--auto-shoot`
adds Shoot without changing the movement action. `--trace` writes one
`th06-headless-observation-v2` JSON record per logic tick. In addition to
player and RNG state, it retains collision sizes and complete EX-motion state
for bullets, timing and geometry for lasers, and contact geometry plus observed
axis velocity, polar acceleration, interpolation mode/easing/timer/endpoints,
and ECL context for enemies. The enemy fields are already-observed physical
motion state: they let a bounded consumer project a live contact body without
assuming its current velocity remains constant, and do not interpret a future
ECL instruction. Current boss id, callback subroutines, and spell-active state
are additive metadata for exact automatic policy-context partitioning. The
current timeline clock and next raw timeline instruction identity are also
retained for offline partitioning and feature construction; the runtime does
not interpret any of them as movement rules.
These fields expose reconstructed game state; they are not a claim that the
shipped executable exposes the same observation to a live agent.

Original-retail action-stream diagnostics may add
`--retail-dialogue-control`. This keeps dialogue input separate from battle
movement: the source GUI's active-message state suppresses directions, holds
Ctrl only for skippable messages, and supplies fresh Shoot edges to
unskippable waits with the physical controller's fixed 60 Hz pulse cadence.
It is a delivery reconstruction aid, not a phase script or a movement policy.
`--retail-dialogue-control-after-tick N` delays the aid until a recorded
delivery boundary while retaining the same source-GUI gate.

Frame-schema v5 diagnostics may additionally pass
`--retail-dialogue-inputs PATH`. Each non-comment line is
`<absolute-start-tick> <repeat-count> <input-mask>`; segments must be ordered,
non-overlapping, and Bomb-free. On exactly those ticks the captured retail
input replaces the generic dialogue approximation. The start is the runtime
input-request tick, so that value is visible in the next emitted observation
tick. Gaps still use the source GUI gate above. This is sampled delivery replay
for platform/RNG localization, not a resident controller, a phase script, or
proof that reconstructed source rendering is retail-equivalent.

Each observation also retains the complete successful bullet and laser births
from the logic tick in `events`. This closes a lossless-trace gap for hazards
which are born and despawn during one calc-chain pass and therefore do not
exist in the end-of-tick object arrays. Birth events are offline metadata, not
resident collision authority: the native gate continues to certify only the
coherent physical hazards already present in its input snapshot, and no ECL
instruction is interpreted in the hot path.
On a physical HIT, `events.hit` also freezes the exact collision caller and
geometry (`bullet`, `laser`, or `enemy`) before later same-tick cleanup can
erase the responsible object. This is causal audit evidence only; it does not
change collision or movement behavior.

Laser records distinguish `angle_tracked` history from source initialization.
`angle_initialized` is true only at a laser timer initialization/reset where
the authoritative `Laser` object has no intrinsic angular velocity and the
observed derivative is therefore initialized to zero. Consumers must still
fail closed on an untracked lethal laser when neither flag is present.

The default episode stops on the first physical HIT and emits
`"terminal_reason":"physical-hit"`. `--continue-after-hit` is an explicit
simulation-only override for studies that need the shipped respawn behavior.
It reserves one virtual life before the Game Over check so every physical HIT
remains counted but the same Practice stage can run to completion. This mode is
not factual training data, and the reserve has no effect on a no-HIT route.
Direct Practice also stops with `"terminal_reason":"stage-clear-success"`
when the authoritative message interpreter executes `STAGERESULTS`. This is a
combat-completion signal, not a menu automation or a handwritten stage rule;
HIT and Bomb totals remain separate outcome fields for NMNB evaluation.

For an online learner, replace `--actions ... --trace ...` with `--step`.
The process emits the initial JSON observation on stdout, accepts one action
line on stdin, advances one logic tick, emits the next observation, and repeats.
Diagnostics stay on stderr. Run-length action lines remain available, although
one action per line is the simplest lockstep protocol.

## Linux COW forkserver

On Linux, a fixed-seed Practice run can stop at its first physical stage-entry
tick and serve serial copy-on-write children:

```sh
./th06 --headless --forkserver --seed 7 \
  --practice-stage 6 --difficulty 3 --character 0 --shot-type 0 --auto-shoot
```

The parent writes `READY <checkpoint_tick>` to stdout. Send one line per child:

```text
RUN <absolute_terminal_tick> <actions_path> <trace_path>
```

After the child terminates, the parent writes `DONE <child_pid> <status>` and
returns to the unchanged stage-entry checkpoint. `QUIT` stops the parent.
Paths cannot contain whitespace. The protocol is deliberately serial; use a
small number of independently resource-limited parents for parallel work.
Sound initialization is skipped in headless mode so the checkpoint is actually
single threaded before `fork()`. Every child still stops at its first physical
HIT, and its trace includes the exact checkpoint observation.

`RUN_FINAL` has the same arguments as `RUN`, but writes only the terminal JSON
observation. It is intended for short counterfactual labels where serializing
every intermediate hazard would cost more than the game logic. Batch mode
offers the equivalent `--trace-final-only` option together with `--trace`.

`STEP <absolute_terminal_tick>` forks an interactive child from the current
checkpoint. The child writes the checkpoint observation as one JSON line, then
accepts one ordinary Bomb-free movement action and writes one observation per
tick, exactly like top-level `--step`. After its terminal observation, the
immutable parent writes `DONE <child_pid> <status>` and resumes the control
protocol. Parent and child deliberately time-share the same ordinary pipes;
send no forkserver control command while a STEP child is active. This mode is
for dynamic native-gated counterfactual continuation, where a static action
file would cease to be authoritative after the first intervention.

To branch from a later physical state without replaying its common prefix for
every action, send:

```text
CHECKPOINT <absolute_checkpoint_tick> <prefix_actions_path>
```

The first child deterministically replays that action prefix and emits another
`READY <checkpoint_tick>`. `RUN` and `RUN_FINAL` now fork from the replayed
state. `QUIT` leaves the nested checkpoint, emits `CHECKPOINT_DONE <pid>
<status>`, and restores the stage-entry server; a second `QUIT` stops it. The
prefix must reach the requested tick without HIT or input failure.

This is a reset optimization, not a replacement game model or a serialized
snapshot format. Later checkpoints are reconstructed by exact deterministic
replay before being copied. On one loaded VPS, twenty stationary Stage 6
episodes averaged 0.212 seconds through one forkserver versus 0.321 seconds as
fresh processes (1.52x). The same forkserver produced two byte-identical
600-tick children which also matched a fresh process byte for byte. The gain is
therefore modest for long episodes. At a tick-600 replay checkpoint, eighteen
60-tick constant-action branches took 0.289 seconds total versus 2.118 seconds
for eighteen fresh prefix replays (7.32x); every terminal observation matched
its fresh-process counterpart byte for byte. This is the intended workload.
Keep child execution serial in a shared game directory; use separate working
directories before running multiple parents that may reach score or replay
persistence paths.

This still needs the original Japanese TH06 data archives. Those proprietary
files are not part of this repository and must never be committed.

## Win32/Wine validation build

The headless protocol is also compiled as a 32-bit Windows PE using MinGW. A
staged SDL prefix is explicit so the build cannot accidentally link the Linux
host libraries:

```sh
export TH06_MINGW_SDL_PREFIX=/path/to/i686-w64-mingw32
export PREMAKE_BIN=/path/to/premake5
TH06_BUILD_JOBS=4 ./scripts/build-mingw-headless.sh
```

Place the matching SDL2, SDL2_image, SDL2_ttf, libgcc, libstdc++, and winpthreads
runtime DLLs beside `th06.exe`, then use ordinary Wine pipes without a PTY. Wine
may write loader diagnostics before the first JSON record; a client must enable
that accommodation explicitly and retain the skipped text as diagnostics. The
native Linux protocol itself remains strict.

Win32/Wine is useful because its 32-bit arithmetic is closer to the shipped
game's execution domain than a native Linux x86-64 build. It still does not
prove retail equivalence: SDL, compiler, reconstructed source, Wine, and live
capture/input delivery remain separate sources of difference. Treat paired
action streams and terminal/HIT agreement as validation evidence, and report
numeric drift rather than rounding it away.

## Evidence boundary

The lockstep protocol is sufficient for an external RL environment wrapper,
and repeated Linux runs have produced byte-identical traces with original
Japanese data. That establishes deterministic Linux execution, not equivalence
to the shipped executable.

The next hard gate is replay/action-stream differential testing against both
the Win32/Wine build and a shipped-game Windows exporter using the same data,
scope, seed, and actions. Multi-process orchestration must also impose explicit
CPU and memory limits. Until those differential gates pass, use this mode as an
acceleration harness and keep the shipped Windows game as final physical-run
evidence.
