---
name: ta-profile
description: Measure where the game spends its CPU time, and whether a change made it faster, by sampling a running TotalA.exe from outside with tools/taprof (Impure or TADR, Wine or Windows). Use when profiling, when measuring a speed-up or comparing two builds' speed, and before adding any timer or counter to the game.
---

# Profiling the game: sample it from outside

## The rule

**Sample first.** Every speed question starts with a sampling profiler: `tools/taprof` samples the
game thread from outside the process, so the game it measures is the game that ships. A sampler
answers both "where does the time go" and "did this change make it faster" (the share of the code
the change touched, times ms a tick).

**Coarse timers are fine.** One clock read a frame or a tick around a large block costs nothing
the block notices: the engine's own phase stamps (Impure's frame profiler, `tagpu_prof.on`,
[`research/notes/modules/profiler.md`](../../../research/notes/modules/profiler.md)), or whole-tick
ms a tick over hundreds of ticks.

**A fine timer needs a reason the sampler cannot answer.** A clock pair around a function that runs
thousands of times a tick, or counters stored on a hot path, change the code they measure. When one
is truly needed, say why, and check its numbers against a sampled capture before anything is
decided on them.

## Why: the COB chase (2026-12-03)

TADR's COB VM was judged by a check build that timed every script entry with two `__rdtsc()` and
reported "ours ÷ engine". Builds split into "fast" (0.82–0.89) and "slow" (0.92–0.985), and a long
series of variants chased the 10 % between them: stack alignment, code placement, read-only data
placement, record layouts, templates, the interpreter loop. None of it was the code. It was the
clock:

- `rdtsc` does not serialize. A script entry's time is mostly one cache miss on the unit's data,
  and the closing `rdtsc` executes while that miss is still outstanding, unless dispatch stops
  first. It stops when the store queue fills (64 entries on the reference setup's CPU). The quiet
  path made 61–66 stores between the miss and the closing read: one store more, and the same stall
  was counted inside the timed window instead of after it.
- The proof: removing three counter stores from the timer made a "slow" build fast (0.870); adding
  one `volatile` store made the "fast" build slow (0.929); an `lfence` before each `rdtsc` put both
  at about 1.0.
- A second bias ran the other way: the engine's path read every record of the object before its
  clock started, so its window began with the lines in cache.

The outside sampler answered the real question in two runs: script time 0.890 of the engine's,
about 0.19 ms of a 13 ms tick, which whole-tick timing agreed with but could not resolve alone.
The lesson: **an instrument inside a hot path moves what it measures by more than the change under
test.** The evidence is in the main checkout's `.data/tadr/cob-main/check-clock-artifact.md`
(local, not published).

## Record, report, tree

1. **Start the game** the usual way: the `ta-drive` skill (`tools/tacli`), or `tools/tacli tadr`
   for a TADR game, under the run lock like any game. Let it reach the window you mean to measure:
   past the opening, with the units you care about alive.
2. **Record.** `tools/taprof record --instance NAME --out .data/prof/<date>-<what>/<label>
   --seconds 60`, adding `--stacks` when you want a call tree. Done when it prints the samples and
   the game thread's ms a tick. `--pid` takes any TotalA.exe, but then the tick count is unknown
   (`--tick-ms` at report time).
3. **Read.** `tools/taprof report DIR [DIR ...]` ranks functions by self time, with a summary by
   module. `tools/taprof tree DIR [DIR ...] --root 495490` gives the call tree under the step
   (`--min`, `--depth` to fold it). Several captures print as columns A, B, ...
4. **Name the DLL's functions.** `record` copies every module loaded from the game's folder into
   `DIR/modules/`, so a rebuild cannot change what a capture's addresses mean. A copied DLL with
   symbols is named on its own. For TADR, pass its linker map: `--dll
   <TADR>/src/DDraw/Public/<config>-tadr_debug_pipe/tdraw.map`, from the same build that ran.
   Impure's `ddraw.dll` is linked stripped. For names, run a build linked without `-s`:
   `tools/runlock.py make -- -C tagpu/ddraw LDFLAGS='-Wl,--enable-stdcall-fixup -static -shared
   -Wl,--file-alignment,4096'`.

## Measuring a change

- **ms a tick is the game thread's own CPU time a tick** (user mode, what the samples are shares
  of), read from the thread's counters and the game's tick count across the capture. Wall time a
  tick is pacing, not cost: Impure holds the game at 30 ticks a second, so its wall time reads
  33 ms whatever the load. `capture.json` keeps the wall and kernel figures beside it.
- **One capture a build, at the same point of the same scenario**, then both again in the other
  order. The change's effect is the share of the code it touched × ms a tick, A against B.
- **Games played at once slow each other** and drift apart in units alive. Compare captures whose
  units alive agree within about 1 %, and play the A/B one game at a time when the whole tick is
  the question.
- **A share is a count.** The error is about √(p(1−p)/n): one point at 2 % of 10 000 samples, three
  at 20 % of 200. A difference inside that is no difference.
- **Small changes hide in the whole tick.** A gain under the run-to-run noise of ms a tick (about
  1 %) shows in the sampled share of the changed code, not in the tick.
- **Inside one Impure game**, a test switch that runs the old path every other 64 ticks, compared
  with the frame profiler's coarse spans, removes the run-to-run noise
  (`modules/profiler.md`, *Measuring a change*).

## Reading the output

- **"% of the stacks reach the step"** is how far the stack walk got. Above 85 % the tree is
  trustworthy. The rest is "(samples whose stack does not hold the root)": drawing, the frame
  loop, the system, and walks a stale stack word led elsewhere.
- **Hooked functions.** An inline hook or trampoline leaves no return address into the function
  it took. The walk then takes the first return address it finds and puts in the call's own target
  as the frame between. A frame-pointer walk finds nothing here: 87 of the engine's 4 370
  functions begin with `push ebp; mov ebp,esp`, and an EBP-chain walk of a 48 626-sample capture reached the step in none
  of them (MEASURED 2026-12-04). A profiler that walks frame pointers shows self time only.
- **Names** come from `tools/profsample.py`'s table and `tools/ta_symbols.txt`. An address with no
  name is a function start found by its call sites: look it up in the engine map
  (`research/notes/engine/`), and add its name to `profsample.NAMES` once the map establishes it.
- **Wine against Windows.** The share of drawing outside the step differs between them
  (`win32u.dll` on Windows). Compare the step, not the whole thread.

## Windows

The Windows test machine belongs to the owner: **ask before every run.**

1. Build the sampler: the command line is at the top of `tools/taprof-win/tasample.c`.
2. With the game running there: `tasample.exe TotalA.exe 60 sample.txt stacks.bin` (leave out
   `stacks.bin` for self time only). It picks the thread found most often in the exe's code.
3. Fetch both files into a capture directory, and put the exe and the game DLL that ran into its
   `modules/`. Then use `report` and `tree` as above, with `--tick-ms` the capture's **wall** time a
   tick (its `T` line's `wall` over the ticks the game made meanwhile): this sampler's shares are of
   wall time, not of the thread's CPU time.

It samples **wall time**, where `perf` samples running time: a thread that waits is sampled where it
waits (`win32u.dll`, `ntdll.dll`). On a paced game those lines are idle time, half the samples of
Impure's battle under Wine. Compare the step's shares, or play the game unpaced.

## Limits

- `perf` needs `/proc/sys/kernel/perf_event_paranoid` at 2 or below (user-mode cycles of your own
  processes); `ptrace` is not used.
- `record` samples the game thread only. Impure's render thread has the frame profiler's render
  lane.
- A capture's `modules/` holds a copy of the game's exe: captures live under `.data/` (ignored by
  git) and are never committed.

## Maintaining this skill

State current procedures in the present tense. Replace an instruction that proves wrong instead of
appending a correction. Dated measurements belong in the investigation's note or its `.data/`
directory. Check every option named here against `tools/taprof --help` when the tool changes.
