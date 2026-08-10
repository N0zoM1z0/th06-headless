# th06-headless

A deterministic, accelerated Linux logic runtime for Touhou 6 (Embodiment of
Scarlet Devil) solver, reinforcement-learning, and replay research.

It is the simulator and data-generation counterpart of
[`N0zoM1z0/touhou-solver-th06-rl`](https://github.com/N0zoM1z0/touhou-solver-th06-rl),
which owns corpus benchmarking, native safety gating, offline learning, and the
real Windows-agent validation path.

This is a source-only research fork of
[GensokyoClub/th06](https://github.com/GensokyoClub/th06), built on its
official `portable` branch. It executes reconstructed TH06 game logic against
user-supplied original Japanese game data. No game executable, DAT archive,
music, font, or other proprietary asset is included.

> **Research status:** repeatable Linux execution is demonstrated, but
> bit-for-bit equivalence with the shipped Windows executable has not yet been
> established. Use headless mode to accelerate simulation and learning; keep
> the original Windows game as the final validation target.

## Why this fork exists

- Run game logic without a window, audio device, rendering, buffer swaps, or
  real-time frame pacing.
- Select Practice Stage 1-6, difficulty, character, and shot type directly.
- Reproduce runs with a fixed 16-bit RNG seed and a per-tick action stream.
- Drive episodes in batch mode or through a lockstep JSON observation/action
  protocol suitable for an RL environment wrapper.
- Reset fixed-seed Practice episodes from a single-threaded Linux copy-on-write
  stage-entry checkpoint for short counterfactual searches.
- Export player, RNG, bullet, laser, lossless observed enemy-motion,
  automatically derived boss/callback/spell context, resource, and terminal
  state as JSONL.
- Fail closed on the first physical HIT, malformed/exhausted input, or unknown
  action. Bomb is deliberately not part of the action vocabulary.

The implementation does not contain boss scripts, frame-specific movement, or
an online search planner. It exposes the game dynamics; a solver remains a
separate component.

## Related project

Use
[`touhou-solver-th06-rl`](https://github.com/N0zoM1z0/touhou-solver-th06-rl)
for the learner and solver side: corpus quality analysis, geometry/planning/
decision/learning benchmarks, conservative offline RL, safe-action policy
ranking, and deployment against the original Windows game. This repository is
kept focused on the Linux game-runtime boundary so it can also support other
research clients.

## Current evidence

Using an independently supplied original Japanese TH06 data installation:

- all six Practice stages started through the same parameterized path and
  advanced game logic;
- two independent 600-tick Stage 6 runs with seed 7 and the same actions
  produced byte-identical observation-v2 JSONL traces; two children from one
  COW parent also matched that fresh-process trace byte for byte;
- changing the seed changed RNG state at tick 1;
- a stationary Stage 6 run stopped on its first physical HIT at tick 848;
- a 5,000-tick run reached about 1,587 logic ticks/s without tracing and 1,385
  ticks/s with a 61.6 MB exported-hazard trace on one loaded VPS, both below
  38 MiB process RSS.
- twenty stationary Stage 6 episodes averaged 0.212 seconds through the COW
  forkserver and 0.321 seconds as fresh processes on the same loaded VPS, a
  1.52x stage-reset speedup.
- eighteen 60-tick branches from one replayed tick-600 state took 0.289 seconds
  versus 2.118 seconds for fresh prefix replays (7.32x), with all eighteen
  terminal observations byte-identical to their fresh-process counterparts.

Those measurements describe one machine and one revision, not a scaling or
Windows-equivalence guarantee. See [HEADLESS.md](HEADLESS.md) for the protocol
and validation boundary.

## Build on Debian or Ubuntu

Requirements are a C++20 compiler, Premake 5, SDL2, SDL2_image, and SDL2_ttf.
ALSA is optional.

```sh
sudo apt install build-essential libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev
premake5 gmake --no-asoundlib
make -C build config=release -j4
```

The resulting executable is `./th06`. Use a conservative `-j` value on shared
hosts. The upstream portable renderer also supports normal windowed Linux,
Windows, and macOS builds; see the
[portable branch](https://github.com/GensokyoClub/th06/tree/portable) for its
broader platform background.

### Cross-build the Win32 headless runtime

Linux can also cross-build the same source as a 32-bit Windows PE for execution
under Wine. Install the POSIX-thread MinGW compiler, stage the official 32-bit
SDL2, SDL2_image, and SDL2_ttf MinGW development archives into one prefix, and
point the helper at it:

```sh
sudo apt install g++-mingw-w64-i686-posix
export TH06_MINGW_SDL_PREFIX=/path/to/i686-w64-mingw32
export PREMAKE_BIN=/path/to/premake5
TH06_BUILD_JOBS=4 ./scripts/build-mingw-headless.sh
```

The prefix must have SDL headers under `include/SDL2` and 32-bit import
libraries under `lib`. The resulting `th06.exe` still needs the matching SDL
runtime DLLs and MinGW runtime DLLs beside it. Do not commit those binaries or
any original game data.

This build is a validation domain, not an equivalence declaration. Linux x86-64
and Win32/Wine can follow the same control flow while accumulating small
floating-point differences, so compare terminal outcomes, complete structure,
and bounded numeric drift before using either domain as evidence for the other.

## Supply game data

Put the built executable in an original Japanese TH06 game directory (or run it
with that directory as the working directory). The portable runtime expects the
Japanese DAT filenames and a compatible Japanese font named `msgothic.ttc`.

```sh
cp ./th06 /path/to/japanese-th06/th06-headless
cd /path/to/japanese-th06
```

Do not publish or commit the game directory or generated traces.

## Batch replay

An action file accepts either one action per line or a run-length encoded
`<count> <action>` line:

```text
120 stay
120 right_fast
120 left
240 stay
```

Run a deterministic Stage 6 episode:

```sh
./th06-headless --headless --seed 7 --max-ticks 600 \
  --practice-stage 6 --difficulty 3 --character 0 --shot-type 0 \
  --actions actions.txt --trace trace.jsonl --auto-shoot
```

Difficulty uses `0..3`; character and shot type each use `0..1`. The movement
vocabulary is `stay`, the eight compass directions, and their `_fast` variants.
Normal movement is focused; `_fast` movement is unfocused. `--auto-shoot`
controls Shoot independently. Bomb cannot be encoded.

For original-retail differential replay, `--stage-rng-seed N` restores the RNG
seed immediately before the Practice Stage chain is registered. It must be
combined with `--headless`, `--seed`, and `--practice-stage`; ordinary corpus
generation should continue to use `--seed` alone. The trace's first
`rng_seed`/`rng_generation` pair is the required verification that the retail
stage state was reconstructed.

`--auto-shoot-after-tick N` is the matching input-delivery diagnostic. It
requires `--auto-shoot` and Practice mode, suppresses Shoot through trace tick
`N`, and first exposes Shoot in trace tick `N + 1`. This recreates a retail
prefix captured before the controller first published its always-Shoot battle
input without changing the Bomb-free movement vocabulary.

`--retail-dialogue-control` is a separate original-retail replay diagnostic.
It consumes the tick-aligned movement stream but suppresses movement while the
source GUI reports an active message. Skippable dialogue holds Ctrl; an
unskippable WAIT receives the same three-tick Shoot release every fifteen logic
ticks as the physical controller's 50 ms / 250 ms pulse contract. The option
requires `--auto-shoot` and Practice mode, cannot encode Bomb, and never uses a
Stage, frame, boss, or message identity to select movement.
`--retail-dialogue-control-after-tick N` may delay this diagnostic until a
corpus-observed dialogue gap; the source GUI still decides whether dialogue
control is active at and after that delivery boundary.

`--retail-dialogue-inputs PATH` optionally overrides the generic approximation
on explicitly sampled retail ticks. The file uses ordered, non-overlapping
`<absolute-start-tick> <repeat-count> <input-mask>` rows and rejects Bomb or
unsupported bits. Start ticks name the runtime input request; each value is
visible in the following emitted observation tick. Unsampled ticks retain the
source-GUI behavior, and exact input delivery does not establish rendering,
numeric, RNG, or retail-source equivalence.

By default, the process stops on the first physical HIT. The explicit
`--continue-after-hit` option is intended only for simulation studies of the
shipped respawn behavior.

Add `--trace-final-only` to write just the terminal observation when a branch
label does not need intermediate state.

## Lockstep environment protocol

Use `--step` instead of `--actions` and `--trace`:

```sh
./th06-headless --headless --seed 7 --max-ticks 3600 \
  --practice-stage 6 --difficulty 3 --character 0 --shot-type 0 \
  --step --auto-shoot
```

The process writes the initial JSON observation to stdout, reads one movement
action from stdin, advances one logic tick, writes the next observation, and
repeats. Diagnostics stay on stderr. Do not allocate a PTY: use ordinary pipes
so JSON framing and process ownership remain unambiguous.

## Copy-on-write episode reset (Linux)

`--forkserver` creates a single-threaded immutable parent at the first physical
Practice tick. It accepts serial `RUN <absolute-terminal-tick> <actions-path>
<trace-path>` commands and returns `DONE <child-pid> <status>` after each
copy-on-write child. `RUN_FINAL` retains only the terminal observation.
`CHECKPOINT <tick> <prefix-actions-path>` first reconstructs a later immutable
state once, then serves multiple short branches from it. `STEP <tick>` starts a
lockstep child at the current checkpoint so an external policy can dynamically
revalidate every counterfactual continuation action. `QUIT` leaves a nested
checkpoint or closes the root parent. It requires a fixed seed and cannot be
combined with batch, step, or continue-after-HIT options. See
[HEADLESS.md](HEADLESS.md#linux-cow-forkserver) for the complete protocol and
evidence boundary.

## Safety and reproducibility contract

- A scope is the explicit tuple `(difficulty, character, shot type, stage)`;
  data and models should not silently mix across it.
- Unknown actions, `bomb`, and exhausted input terminate with `input-error`
  before another game-calculation tick.
- Default first-HIT termination is `physical-hit`; tick bounds are reported as
  `tick-limit`.
- Headless source state can be richer than observations available to a real
  agent. Deployment-only fields, capture latency, uncertainty, and delivery
  failures must be modeled explicitly rather than hidden by the simulator.
- Differential replay against the shipped Windows game is the remaining hard
  promotion gate.

## Upstream and credits

This fork builds on the reverse-engineering and portability work of the
[GensokyoClub TH06 project](https://github.com/GensokyoClub/th06). The original
portable README and contributor history remain available in upstream Git
history. Project license terms are in [LICENSE](LICENSE).
