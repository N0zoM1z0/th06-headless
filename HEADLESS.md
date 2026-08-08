# Headless logic-mode spike

This branch contains an initial Linux headless mode intended for deterministic
simulation experiments:

```sh
./th06 --headless --seed 7 --max-ticks 3600
```

`--headless` forces SDL's dummy video and audio drivers, disables music and
sound effects, fixes frameskip to zero, skips the draw chain and buffer swaps,
and advances the calc chain without wall-clock frame pacing. `--seed` accepts a
16-bit initial game RNG seed. `--max-ticks` bounds successful calc-chain ticks;
zero means unlimited. Headless runs do not overwrite the user's game config.

This still needs the original Japanese TH06 data archives. Those proprietary
files are not part of this repository and must never be committed.

## Evidence boundary

This is not yet an RL environment and is not equivalent to physical validation.
The next required pieces are:

1. direct, phase-agnostic action injection with Bomb forbidden;
2. a per-tick physical-state export and terminal-reason protocol;
3. deterministic practice-stage startup without menu automation;
4. replay/action-stream differential tests against the shipped game; and
5. multi-process orchestration with explicit CPU and memory limits.

Until differential tests pass, use this mode only as an acceleration harness.
The shipped Windows game remains the final physical-run evidence.
