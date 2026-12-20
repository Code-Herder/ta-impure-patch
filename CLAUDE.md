# Project instructions

## Commit freely, land locally, merge to main once

A feature is worked on its own worktree branch, in three acts, and reaches GitHub in a fourth:

- **Commit** — cheap checkpoints, as many as are useful, work in progress included.
- **A local landing** — one finished unit of the feature (one landing of its plan note), on the
  branch: built, verified by running it, documented, reviewed, the review's findings fixed and the
  review recorded as a `landing-review:` note. `main` does not move. `/git_commit_merge_wt local`.
- **Landing on main** — once, when the feature is complete: `main` merged in, every gate checked
  again over the whole feature (`main...HEAD`), then local `main` fast-forwarded. `/git_commit_merge_wt`.
- **Publishing** — the human's act, `/git_publish`: the replay gate over everything about to leave
  (`origin/main..main`), the content scan, the push. No landing runs the replay gate: it plays
  games for a long time on a busy machine, and one run over what is pushed covers every
  landing in it.

A local landing is the act with the bar below; landing on main checks it again over the feature:

- **Land one finished unit of work, not one commit.** If the next thing you would do is "…and
  now correct what I just landed", it was not finished. Batch the commits and land once.
- **Verified by running it**, not by reading it. The DLL compiling is not evidence the change
  works. For documentation, check the claims against the source *before* landing — no build gate
  catches a wrong statement.
- **Nothing half-done left behind** — no debug instrumentation, no counters added to chase a bug.
- **The documentation pass is part of the landing**, not a follow-up — see below.

## Fixes must be safe by construction, never by timing

**A fix that makes a fault rarer is not a fix.** Every correctness fix here — crash
fixes above all, but any fix — must rest on an invariant that holds by design. If the
argument for it contains "the window is small", "the other thread has almost always
finished by then", or "we check first", it is not the fix; it is the bug with better
odds. The failures this stack produces are silent, so a race that fires once a week
reads as a mystery, not as the change that caused it.

Concretely, the fix must be one of:

- **A bound.** A value read from engine memory is DATA until it has been validated as
  data — an index checked against the engine's own count, a length against the
  allocation, a tag against the enum. `tagpu_native.c`'s `model_root` is the shape:
  the unit's `ModelId` is bounded by `UNITINFOCount` (the count `0x42DB90` itself
  loops to), so an index taken from a recycled unit slot costs one wrong frame and
  cannot address memory the engine does not own.
- **A lifetime.** Cooperate with the engine's own destructor so the memory cannot go
  away while we read it — `tagpu_reclaim`'s deferred reclamation, the whole of
  `research/notes/thread-safe-destruction.md`. Its Mode A / Mode B classification is
  how you decide which objects need it: Mode B (fixed arrays, arenas, pools) is safe
  to read stale **only because** every value taken out of one is then bounded.
- **An ordering.** A handshake or a fence that makes the state a fact rather than a
  hope, as the pass counters do.

**What does not count.** `IsBadReadPtr` (and any probe of the same shape) answers a
question about the past: the page can be unmapped between the check and the read, and
the check itself can swallow a guard page. A range test like `ptr_ok` is a cheap
sanity filter on a VALUE and is fine as one — it is never the safety argument. Neither
is a timeout, a retry, a sleep, or "the render thread will have finished by then".

**If there is genuinely no by-design fix available, stop and ask.** Say what the
invariant would have to be, why it cannot be established, and what the timing-dependent
alternative buys — then let the human decide. A timing-dependent mitigation that the
human has approved is documented as one, in the code and in the note, with the residual
hole named. Silently shipping one is the failure this section exists to prevent.

**This is a standing debt, not just a rule for new work.** `IsBadReadPtr` is used
widely in the older passes as though it were a guarantee. Those are not all wrong — many
sit behind a bound already — but none of them should be cited as the reason a read is
safe, and any of them touched by new work gets the argument above or a note saying why
it cannot.

## Simulation changes stay replayable

The demo recorder keeps every byte of the engine's unit and player records and of its projectile
pool except what one exclusion file, `tagpu/ddraw/replay-layout.tsv`, excludes; every field of the
main block and `.data` that one positive list, `tagpu/ddraw/replay-globals.tsv`, names; the
explored map; and all simulation state Impure declares. In a skirmish recording the bytes one hold
table, `tagpu/ddraw/replay-hold.tsv`, names may keep an earlier value of the engine's between two
refreshes and are exact at each refresh; every other kept byte is exact at every tick. A simulation
change needs no recorder change unless `make` or the replay harness names one. The classes, the
wrappers and what the build check cannot prove:
`research/notes/tadr-port/demo-recorder-completeness.md`.

- **Declare state where you define it.** In a file marked `sim` in `thread-split.allow`, every
  writable static, heap table and TLS slot is declared beside its definition with
  `inc/tagpu_simreg.h`: `SIM_STATE`, `SIM_CONTENT`, `SIM_TRANSIENT`, `SIM_INSTALL`, or a field of
  its feature's `SIM_PRIVATE` struct. Memory, TLS, page changes and levers come through the
  wrappers. When unsure, use `SIM_STATE`. The link refuses what `tools/sim-state-check.sh` can
  see — an undeclared static, a stale declaration, a listed allocator, TLS or page call, a lever
  named outside the wrappers — and names each; its header lists what it cannot see. A file the
  simulation runs that names no engine memory (ImpAI's `impai_*.c`, and `tasim_snap.c` and
  `tagpu_placegeo.c`, which it calls) is listed `engine-free sim`: the class grants no engine
  read, which `thread-split-check.sh` holds it to, and the scope gives it the state rule,
  `SIM_FEATURE` regions and the coverage build.
- **Publishing runs the replay test groups for everything it pushes** (`origin/main..main`,
  `/git_publish`); no landing runs them, local or on main. A **test group** is one
  scripted game and the **tests** played on it (record, puppet, roundtrip, seek, takeover, follow,
  forks, rewind, watch), each test one game on one worker; a **scenario** is the game setup in
  `scenarios/` a test group loads. The code still says *fixture* for a test group and *lane* for a
  test — the terms and what each test plays: `demo-recorder-completeness.md` *Terms*.
  `tools/replay/tareplay.py landing` runs the test groups that the changed features name in their
  `SIM_FEATURE` declarations — recorded, played on puppets, restored in place by the round trip and
  sought from a fresh process, on the coverage build — plays a two-player game on both coverage
  builds when the recorder changed, checks that they reached every changed
  function, and records a `replay-roundtrip:` note. A changed line no declaration covers, or a
  changed function nothing reached, fails by name; publishing it anyway is the owner's decision. A
  function no game can be made to reach carries `SIM_UNTESTED` with its reason
  (`inc/tagpu_simreg.h`) and is asked no reach. The broad tier,
  `tareplay.py broad`, is a command, not a schedule: it runs before every `v*` tag beside the
  compatibility suite (`--release` on the release DLL) and on demand after a run of simulation
  landings.
- **Store IDs, not addresses**, or declare the table's layout.
- **Start effects through an engine root**, never a direct sink call. Each simulation
  feature states its puppet behaviour and names its test groups beside its code.
- **An effect only the owner's machine produces** is recorded where the engine produces it,
  credited to its unit by an engine invariant, and replayed through the same function —
  never imitated.
- **On a puppet the recorder is the only writer** of the state the recording carries: COB's
  engine writes are inert in puppet mode, and a new path that writes engine state on a
  puppet is a bug the harness names.
- **A replay shows what the game showed**: display state that follows from simulation
  events is `SIM_STATE`, not `SIM_PRIVATE`.
- **Loosening is the owner's decision**: an exclusion, a `presentation` file, TRANSIENT or
  PRIVATE on memory the simulation reads, an expected-absent event, a tolerance, a hold row
  (`replay-hold.tsv`: bytes the stream keeps at an earlier value between refreshes), a
  `SIM_UNTESTED` mark. A
  difference the harness names is a bug in the change, never grounds for an exclusion.

## Land it yourself — what actually requires a human

**The default is to keep going.** A local landing, and a finished feature's landing on main, are
meant to be driven through without a human in the loop, and most of what goes wrong on the way is ordinary work: a build that breaks on your
own change, a review finding, a documentation claim the reviewer disproved, a merge conflict
whose two sides you can read. Fix it, commit the fix as a **new** commit, re-run the gate that
failed, and carry on. None of those is an escalation, and stopping to report one costs the human
a round trip to say "yes, fix it".

**Bounded, not infinite.** Give a failing gate **three** fix-and-re-run attempts. If the third
fails, or if two consecutive attempts fail the same way with no new information, stop — that is
no longer iteration, it is thrashing, and the next attempt will not be the one that works.
Report what was tried and what the failure actually says.

**Escalate only for these.** The list is closed; anything not on it, you handle:

1. **A decision that changes what the landing is.** The work or the review shows the *plan* is
   wrong — not the code. Rewriting the goal is the human's call, not a fix.
2. **No by-design fix is available** and only a timing-dependent mitigation is left. This is
   already the rule above (*Fixes must be safe by construction*): say what the invariant would
   have to be, why it cannot be established, and what the mitigation buys. Never ship one
   silently.
3. **The verification cannot be run at all.** Not "it failed" — failed is a bug to fix. This is
   the game refusing to launch, a missing tool, hardware. A landing whose claim was never
   actually run does not meet the bar in the first place, so it cannot proceed past this.
4. **Credentials or secrets** anywhere in the change set.
5. **Someone else's in-progress state**: a conflict that was already in the tree, uncommitted
   work in the main checkout blocking the fast-forward. Never force, stash, or discard it.
6. **Anything outward-facing or irreversible beyond the local landing** — publishing above all.
   `/git_publish` is always the human's, and a landing never implies one.

**Say which one.** An escalation names the numbered reason and what would unblock it. "It didn't
work" is not an escalation, it is a status update.

## Review engine changes before they land

Once per local landing (not per commit), on the diff since the previous local landing, review at
**`medium`** when the landing touches **`tagpu/ddraw/**`** or **`tools/tacli`** — `high` if it writes engine or user state, adds or moves a byte patch, is
sim-adjacent, **or changes the synchronisation between the game thread and the render thread**.

That last one is not covered by the others and is the reason this line was amended. A change to a
lock, a handshake, a published counter, or the lifetime of anything one thread writes and the other
reads is the class this stack fails at silently: it does not throw, it produces a dead render
thread or a wrong frame days later, on one launch in twenty, and the reproduction is a story about
timing rather than a test. `tagpu_reclaim` exists because of one; `tagpu_fog_at`'s guard exists
because of another whose root cause was never found; G13s was a producer gated on a value the
other thread published. A diff that adds three lines to a critical section is small in the
reviewer's sense and large in this one. Verify each finding against the code before acting on it, and never apply findings
blindly.

**Reviews run in a dedicated, read-only review context, not as the implementation agent grading
its own continuation.** Use the current harness's native review mechanism when it has one. In
Codex, that is `/review` against `main`, or `codex review --base main` for a non-interactive run;
in a harness without a dedicated reviewer, launch a fresh read-only agent. Do not pin this gate
to one vendor or model. Give the reviewer the brief in
`.claude/commands/git_commit_merge_wt.md` **Step 5**: the worktree path, the range
`main...HEAD`, what the change does in engine terms, the binary and the `objdump` command to
verify addresses against, the risky spots, and the report format. Record it afterwards as a
`landing-review:` git note on the reviewed commit — that note is how the landing command knows
the gate was met.

Skip it for docs, scenarios, comments, or a few lines with no new state, no new engine patch and
no new GL object — a review costs ~100k tokens and is not worth that for a typo. Batching
landings is what keeps this cheap: three commits landed together cost one review, not three.

**Why the review itself:** this stack patches a 1997 binary at absolute addresses, so mistakes are
silent — they do not throw, they render slightly wrong or corrupt state days later. The reviews
have paid for themselves every time: 6/6 real findings on the G13d diff, on G13e two HIGH findings
that were both real bugs about to ship (a dropped button *release* that left the engine holding
the button for the rest of the session, and `ScrollSpeed` being written back to the player's
registry where it would compound across launches), and on G13g a HIGH that was a fog-grid rebuild
firing every frame after any zoom-out from a map edge.

## Document what the landing learned — before the review, not after

Once per local landing, on the same diff the review reads: if it touched engine code, the documentation
pass lands with it.

- **The engine map — `research/notes/engine/`, one page per subsystem — gets every address the work
  touched *or merely read*,** not only the ones we patched: what it is, its call sites, the
  fields it owns, and how each fact was established (disassembly, or a live measurement with
  the numbers). **Negative results count** — a function with no callers, one loop that
  bounds-tests and one that does not. Update it as fully as the work allows; these addresses
  are the expensive part of this project and get re-derived every time they are not written down.
  **A function with an entry gets the new facts in that entry, in place** — the wiki's address
  index lists them; a new section only for an area nobody has mapped. `tools/exemap-check.py`
  names each new address no page has (`MISSING`) and each duplicate entry (`EXTEND`).
- **The hook map — `research/notes/modules/hook-map.md` — gets a row for every engine site the
  work writes** (a detour, a redirect, a byte patch: VA, what it is, module, mechanism) and for
  every engine field it writes, in its *fields we write* table. `tools/hookmap-check.py` names
  each written site on the diff's added lines that has no row; a site we stop writing loses its
  row.
- **Then the module docs**: the module's note in `research/notes/modules/` (one per module),
  `roadmap.md`'s gate row and entry, and the `ta-*` skill if how you drive or measure the game
  changed — by that skill's own *Maintaining this skill* rules: state the present, replace
  rather than annotate, and keep the landing's story in the note.
- **A module note is edited in place, never appended to.** It states the module as it is now:
  change the sections the work changed, and add none named after a landing. What the landing
  measured, what its review found and how it got there go to the commit message, the
  `landing-review:` note and the gate's plan note. A module with no note gets a new
  `modules/<module>.md`. The frozen notes — `modules/log-*.md`, `modules/status-snapshot.md`
  and the retired `gpu-status.md`, now an index of where its sections went — take no new
  writes. **Why:** `gpu-status.md` was written per landing and reached 1.8 MB, two thirds of it
  sections named after landings, which nobody read and every landing had to add to.
- **Correct what the work proved wrong.** A stale note is worse than no note.
- **State the gaps the landing did not close** instead of writing as though it closed them.
- Mark inferred names `[INFERRED]`; check every claim against the source, never from memory.
- **Regenerate the wiki and look at what you wrote.** A note that does not render is not
  documentation either, and the notes are the wiki's source:

  ```
  .venv-undither/bin/python research/build_wiki.py     # from the main checkout OR any worktree
  ```

  It must end `built N pages + index`; then grep the generated `research/site/*.html` for the
  section you touched. `research/site/` is gitignored, so the only cost is the run.

**Commit the docs BEFORE running the review,** so the claims are in the diff it reads — the
reviewer disassembles, and it earns this: on the G13g landing it caught a documentation overclaim
(the scroll target is *not* "a copy taken after every clamp call") that three files repeated.
A docs-only landing still skips the review; docs riding with code do not.

**Why:** a wrong line costs more than a missing one. G13g's own probe went astray for several
rounds against a skill note claiming edge scroll "does not fire under injected input" — it does,
on the exact edge pixel — and the session's most reused new page was the functions we only
*read*: the camera stepper, the scroll poll, a clamp with no callers at all.

Full conditions and rationale: `.claude/commands/git_commit_merge_wt.md`, which **checks each
gate and runs whichever is missing** — for a local landing: commit, build, the documentation pass
(Step 4) and the dedicated review (Step 5); for the landing on main: merge main in, every earlier
gate checked again, then the fast-forward. The replay gate is `/git_publish`'s. These lines exist
so the rules still apply when landing by hand.

## Comments say why, in the present tense — the story goes to git

The rules are Robert C. Martin's (*Clean Code*, ch. 4), adapted to a stack that patches a 1997
binary. **First try to say it in code**: a well-named function or variable beats a comment, and
a comment that restates the next line is noise that will one day disagree with it. What the code
cannot carry, the comment must — and here that is a lot, because no name in our code can say what
`0x42DB90` does.

**A comment earns its place when it is one of these:**

- **Intent** — why this and not the obvious alternative.
- **The invariant a fix rests on** — the bound, lifetime or ordering of *Fixes must be safe by
  construction*, next to the code it protects, so the next edit cannot quietly break it.
- **Engine facts** — an address, a field offset, a calling convention, a count the engine loops
  to, and **how the fact was established** (`DISASSEMBLED`, `MEASURED` with the numbers and the
  conditions, `[INFERRED]`). A measurement may keep its date: it tells the reader how old the
  evidence is.
- **Warnings** — which thread owns this, what must run first, what deleting it would also delete.
- **Amplification** — the line that looks removable and is not, and why.
- **Clarification** — a Win32, Vulkan or engine argument we cannot rename.
- **A pointer** — `see tagpu_terr.h`, `engine/memory.md §…` — instead of a second copy
  of an argument that lives somewhere else and will drift from it.

**Delete on sight:**

- **Journal comments — the story of how the code got here.** Which landing, gate or review added,
  found or corrected it (`[FOUND by the landing review, 2026-09-16]`, `G19e:`, `(landing 4a)`,
  `[CORRECTED by …]`), and what it used to be (`WAS 512`, `since landing 11-4c`, `until …`).
  That is what `git log`, the `landing-review:` notes and `research/notes/` hold. **Keep the fact,
  drop the story**: "640, WAS 512, AND THE REASON IS ONE PIXEL" becomes "640: the reason is one
  pixel", followed by the reason.
- **Obituaries** — comments about code that has been deleted. If the absence is itself a trap,
  state it as a present fact ("nothing else frees this"), not as history.
- **Attributions and bylines** — who found it, who asked for it. Git knows.
- **Redundant and noise comments** — `/* init the pipeline */` over `init_pipeline()`.
- **Commented-out code and `#if 0`** — git remembers it; nobody dares delete it later.
- **Closing-brace comments and banner rows** — a function that needs `} /* end for */` is too
  long. A section banner in a long file is acceptable when used sparingly.
- **Misleading comments** — a comment that is slightly wrong is wrong. Fix it or delete it;
  this is *Correct what the work proved wrong*, applied to the source.

This matches the rule the `ta-*` skills already follow for their own pages: state the present,
replace rather than annotate, and keep the landing's story in the note.

**Not ours to restyle:** the vendored code — upstream cnc-ddraw (`dd.c`, `ddsurface.c`,
`config.c`, … outside our `tagpu_*` additions), `lodepng`, zstd (`src/zstd.c`, `inc/zstd.h`,
`inc/zstd_errors.h`, upstream's lines of `tools/zstd/zstd-in.c`), Detours, the Vulkan headers and the
generated `inc/spirv/*.spv.h`. Our own lines inside a vendored file follow the rules above.

## Build the gate in parallel

`tools/runlock.py make -- -C tagpu/ddraw` — make at `-j` the slots of the machine's run lock it
is granted: at most 8 by default (`-j N` asks for more), fewer when fewer are free, and inside a
run the run's own. **43.6 s serial, 4.8 s at `-j 32`** on the reference setup (measured
2026-09-17). A bare `make -j$(nproc)` is load the lock cannot see, and every run beside it slows
(next section).

It is parallel-safe by construction rather than by luck: `inc/git.h` is written at **parse**
time by `$(shell …)` and not by a recipe, `thread-split-check.sh` and `spirv-check.sh` are
**order-only** prerequisites of the link (`$(TARGET): $(OBJS) | thread-split spirv`), and no two
targets share an intermediate. CI has been building this way since the workflow was added
(`.github/workflows/build.yml`).

**Byte-identity is not the test, and do not reach for it as one.** Two *serial* builds of the
same tree already differ (a timestamp reaches the PE header), so a differing md5 says nothing
about `-j`. The assurances are the two above.

## Game regressions share a 28-slot budget

A landing gate alone already peaks at a load of about 24 on the reference setup's 32 threads, so
two at once oversubscribe the machine: every run slows (four gates at once took 34 min each
against 11 alone, measured 2026-10-12) and the checks bounded in time fail for the load alone.
**Every tool that plays games for a regression holds slots of the machine's run lock**
(`tools/runlock.py`) while its games play. The budget is **28 slots**; a run takes, for each game lane it plays at once, as it declares
them, **its renderer's measured weight**, the whole lane's cost rounded up — **two slots a GDI lane,
two a Vulkan lane** (`tools/runlock-lanes.cfg`, each figure's measurement beside it;
`runlock.lane_slots`) — and
runs are admitted **in arrival order**: the
slots held never sum past 28, and a run that does not fit waits, as do the runs behind it. The
GPU's memory is budgeted the same way, **in MiB**: in the same admission a run takes, for each
game it plays on the GPU at once, that game's **cap** plus the driver's allowance and a margin
(`tools/runlock-vram.cfg`), all of it or none, and plays no more games at once than that memory
holds. Each suite names its cap — its measured peak plus a stated margin
(`tools/runlock-suites.cfg`: replay, compat, wiki); a run that names none runs under the play
defaults' cap — so runs of different caps share one budget and never sum past it. Every game
launched inside a run carries the run's cap (`gpumem=`, written by `runlock.write_gpumem`
whatever starts the game) and holds one of the run's **seats** while it lives, and a refusal of
the cap the renderer does not plan for fails that game by name in every suite. AI test games take
no GPU memory: they run on GDI, and `--gpu` opts in to debug. What else two runs could meet on is kept
apart by construction: what a run makes for itself (instance names, results folders) carries its
**tag**, the lowest slot it holds, so no two live runs share one; each network game **leases its
DirectPlay port** (`tools/dpport.py`); and what a run is given — the instance its caller names, a
fixed output folder — is a named **resource** the admission takes beside the slots, so a second
run on the same instance waits and a run on another goes beside it. Only one run takes all 28:
`tacompat.py clean`, which removes every run's instances. A chain of games scripted by hand goes
through the wrapper, `tools/runlock.py run --lanes N [--vram G] [--suite S] --what TEXT
[--resource instance-<name>] -- <command>` (`--vram 0` for a run with no GPU, whose lanes are
GDI's; `--slots W` in place of `--lanes N` for W slots outright);
`tools/runlock.py status` says who holds what, GPU memory and game seats included. A bare `flock(1)`
on `$(git rev-parse --git-common-dir)/tareplay.lock` still excludes every run, but it waits
outside the queue and can wait for as long as runs keep overlapping, so use the wrapper.

**Offline work and builds hold slots too**, one a worker, in the same queue: the wiki gate's
offline checks, tareplay's tarec pool, `calib.py check` and `refs build` take as many as are free
up to what they ask and run no more workers than they were granted, and a build goes through
`tools/runlock.py make` (above). The games alone are not the load: at 81 on 32 threads every run
ran at about 40 % speed (measured 2026-11-13). Admission also leaves room for the load the lock
cannot see: a run waits while its slots on top of the 1-minute load, each slot another run holds
counted once, would pass the machine's threads (`tools/runlock-load.cfg`), unless no other run
holds a slot, so it only ever delays. Never work around it: while a run waits, do the work that
takes no slots (unit tests, codectest, docs).

**Host memory rides on the slots.** Each slot carries the machine's memory less a reserve left for the
owner's own programs (`tools/runlock-mem.cfg`, seeded into the lock like the GPU figures), a twenty-eighth
each -- 1534 MiB on the reference setup -- so the slots held never carry more than the machine less the
reserve. An offline job that needs more than one slot runs through `runlock.forked`: it takes the slots
that carry the memory it declares, and its process is held to them by RLIMIT_DATA, so it fails its
allocation (and is run again on twice the slots) instead of taking the desktop's memory. Every process
the lock admits is the kernel's first OOM victim (`oom_score_adj` 1000); that is the second line, not the
bound. A tool whose worker grows past a slot declares its memory; `tools/runlock.py status` shows the
figure.

**The coarse simulator's batches use the sim pool, not the slots.** A batch
(`runlock.sim_pool(tree, what, most, least)`, `offline()`'s drop-in, or `tools/runlock.py run --sim N`)
takes places of a second pool outside the 28 slots, sized by the machine's threads less the engine slots
held, never under 8 nor over 24 (`tools/runlock-sim.cfg`): granted at its admission from the size then,
less the places other batches hold, and kept to its end. It starts each game inside the grant's
`game()`, which starts it only on a place numbered below the pool's size as it is then, so a batch yields
to an engine run that arrives after it: no new game past the size the engine run leaves, the games in
play finish, and the batch widens again when the run ends. `run --sim N` runs one opaque command and does
not yield. Its processes run at idle priority (SCHED_IDLE), are the kernel's first OOM victims, and each
game is held by RLIMIT_DATA to the pool's memory over its cap. An engine run's admission changes only in
that the load guard takes the sim games playing off the load. The games a batch starts through `game()` never delay an
engine run's admission; the processes of `run --sim N` count as load outside the lock and can, as can a
whole batch under runlock code older than the pool (a delay, never an over-admission). Idle priority does not protect an engine game from a sim process on the sibling thread
of its core, so the pool lowers the odds of a slowed engine run and is not a guarantee. Never start an
engine run from inside a sim batch: a process of the idle class is refused one, because its games would
run at idle priority.

## Python tooling: install what you need, into the shared venv

**`.venv-undither/` at the main checkout root is the project's Python environment**, and you may
`pip install` into it whenever a tool needs a package — that is what it is for. It already carries
`markdown` (the wiki builder) and the undither inference stack (torch/onnx, which
`build_wiki.py` shells out to for the learned bakes). `.gitignore` has `.venv*/`, so it is local
state and nothing you install reaches the repo.

**One venv, at the main checkout, shared by every worktree** — do not make a per-worktree copy.
`build_wiki.py:find_python()` already resolves it through `git rev-parse --git-common-dir` for
exactly this reason, and duplicating a CUDA torch install per ephemeral worktree is pure waste.

The system `python3` is PEP 668 externally-managed, so it will refuse installs and has none of
this — **a bare `python3 research/build_wiki.py` fails at `import markdown`**. Name the venv's
interpreter, as above.

## Publishing

This repository is public on GitHub as `Code-Herder/ta-impure-patch`. Everything in it is
committed as **`Code-Herder <5179440+Code-Herder@users.noreply.github.com>`** and pushed over
**HTTPS through the `gh` credential helper**, never over SSH. Both facts are pinned by
per-machine hooks rather than assumed:

- `pre-commit` refuses a commit whose `user.name`/`user.email` differ from the pin; anything
  staged under `_local/`; anything `.gitignore` refuses (it asks `git check-ignore`, so every
  ignore rule is enforced for free); any file over 8 MB; any blob byte-identical to a file of
  the original game; and any binary whose path matches no glob in `.publish-allow`.
- `pre-push` refuses any remote that is not this repository's HTTPS URL, re-checks the author
  and committer of every commit in the range, refuses if any `_local/` path is tracked, and then
  runs the full content scan — every revision, every worktree, every blob against the manifest —
  so a plain `git push` cannot skip it.

The hooks live in `.githooks/` (untracked, per machine), enabled through an **absolute**
`core.hooksPath` so that every worktree runs them. A hook failure is a real problem with the
change: fix it and commit again, never `--no-verify`.

### Nothing from the original game, ever

`.gitignore` bans the game's file formats and its archives; that is the outer layer. The inner
one is content: `_local/original-manifest.tsv` holds the hash of every file of the retail
install, including everything inside its archives, and both the hook and the publish scan refuse
a match whatever the file is called. Derived work — screenshots of our renderer, figures we
generated, models we built or trained — is allowed only **by class**, listed in
`.publish-allow`. Adding a class is a one-line diff a review can see; a binary outside the list
does not commit.

### Landing is local; publishing is `/git_publish`

`/git_commit_merge_wt` ends at the local `main` fast-forward (`local`: on the branch) and never pushes. `/git_publish` is
the separate act: it runs the setup check, then the full content scan (every revision, every
worktree, every blob against the manifest), and pushes `main` only when both are clean. Anything
already pushed is permanent — fix forward.

### Releases: a `v*` tag, and notes written for players

Pushing a `v*` tag is what cuts a release — GitHub Actions builds `ddraw.dll`, packages it and
publishes the zip. The workflow writes only a one-line placeholder note, so the body is set
afterwards with `gh release edit <tag> --notes-file <file>`.

**Before the tag is pushed, the compatibility suite runs on the DLL being released**
(`tools/compat/tacompat.py wine`, the `ta-compat-check` skill): the setups players actually run
— TADR, the Community Patch Loader, Total Mayhem, ProTA, TA Zero, TA Twilight, Escalation, gammata's
drop-in — each started, fought in where the menu comes up, and played as a two-player network
game where Impure runs, with none of TADR's code allowed to run. **Nothing may be UNEXPECTED.**
A known gap is the behaviour accepted until the takeover reaches that setup
(the wiki's *Compatibility* section, `research/notes/compat/`); a crash beside a popular mod is found here or by a
player. The Windows half (`tacompat.py windows`) runs on the owner's desktop, so ask first,
and say in the hand-over which platforms ran.

**Release notes are for the person downloading the zip, not a lab report.** Say what changed and
what it means for them, lead with anything that made the previous release not work, and stop
there. **Never carry the engineering apparatus into them** — no "what was measured", no
"not covered", no coverage caveats, no percentage tables, no methodology notes. All of that
belongs in `research/notes/` and in the commit messages, where the next person working on the
code will look for it; in a release note it reads as hedging and buries the one line a player
actually needs. Ask before choosing a version number that is not the obvious next one: a patch
release on top of `v0.2` is `v0.2.1`, and `v0.21` sorts *above* `v0.3` under semver.

### The local half: `CLAUDE.local.md`

The rules that name what must never be published — the strings, the paths, the scan and its
allow-list — live in `_local/CLAUDE.local.md`, reached through a gitignored symlink at the
repository root so that it loads together with this file. **Read it at the start of a session
and before every publish.** It loads in every worktree under `.claude/worktrees/` as well
(measured 2026-09-07: memory files are read from the working directory and every directory above
it, and the symlink is followed). If it is not present on your machine you do not have the
rules: work freely, commit freely, do not publish.

In tracked content, paths are repo-relative or go through a documented variable, and facts true
of one desktop only (display, hardware, what is installed) are attributed to *the reference
setup*, never to a named or implied host.
