#ifndef TAGPU_PATCHES_H
#define TAGPU_PATCHES_H
/* Apply our small engine byte-patches to the loaded TotalA.exe image. Called once
   from DllMain (before TA's startup code runs). All patches are guarded: a byte is
   only written if it currently holds the expected value, so a different build is
   left untouched. The exe on disk is never modified. */
void tagpu_apply_patches(void);

#ifndef TAGPU_LIMITS_STOCK
/* Where a COB object keeps its model pointer this session: the block's +0x20, or the engine's
   TAGPU_COB_MODEL_OFFSET with the COB oracle armed (tagpu_patches.c, THE BLOCK). */
unsigned tagpu_cob_model_offset(void);
#endif

/* The wire-robustness landing's heartbeat section (sim-fixes.md B3): records accepted per
   receiver, drops, the morph/recreate/ghost oracles (evidence §10) and the sender-block observe.
   DLL counters only; returns _snprintf's count. */
int tagpu_wire_format(char* buf, unsigned int cap);

/* Actual delivered span for this thread's current dispatcher message, or zero
   when the pointer is not the receive's buffer. Allocation capacity is not a span. */
unsigned int tagpu_wire_received(const void* message);

/* The stale-hits landing's heartbeat section (sim-fixes.md B4): companions out and in, the
   owner's and the bystanders' verdicts, bare messages dropped, copies' stamps, the hold, and
   the tagpu_dmgdelay.on oracle. DLL counters only; returns _snprintf's count. */
int tagpu_hits_format(char* buf, unsigned int cap);

/* The ghost-commander landing's heartbeat section (sim-fixes.md B5): creates held during the
   load, replayed or dropped at the in-play entry, and the dirty creates' positions by kind.
   DLL counters only; returns _snprintf's count. */
int tagpu_ghost_format(char* buf, unsigned int cap);

/* The kill-counts landing's heartbeat line (sim-fixes.md B8), a line of its own: deaths
   carried out and in with the owner's build fraction, copies made with their owner's state,
   the holds, and the 0x12's bound. DLL counters only; returns _snprintf's count, and never
   needs more than TAGPU_KILLS_LINE bytes (a compile-time bound in tagpu_patches.c). */
#define TAGPU_KILLS_LINE 1024
int tagpu_kills_format(char* buf, unsigned int cap);

/* Around a create whose caller then sets the unit's HP or build fraction itself (tacli's
   scenario applier): this thread's messages wait from tagpu_kill_hold until tagpu_kill_flush,
   which sends them with the unit's state as it is then (sim-fixes.md B8). */
void tagpu_kill_hold(void);
void tagpu_kill_flush(void);

/* The demo recorder's view of a destructor call about to run on `unit`: 1 when the transported
   blast will treat it as carried (sim-fixes.md C4) though its carrier link is gone by then --
   the decision tx_wrap armed for this call, or a mark of the kill-all this thread is running.
   The game thread, inside the destructor's entry. */
int tagpu_tx_carried(const char* unit);

/* A recorded death replayed on a puppet (tagpu_replay.c): the destructor 0x4866D0(rec, 0) entered
   as every destructor call of this build is, through tx_wrap, with C4's decision for the call
   armed from the recording (`carried`), as the 0x4C's receiver arms it. `rec` is the destructor's
   record: +1 the unit's slot (u16), +3 the killer's netid, +7 the killer's slot (u16), +9 the
   severity, +0xA the corpse and death kind. The game thread, between two iterations. 0 when the
   wrap could not be built, and nothing was called. `own`: the recording machine made this death
   itself, so its Killed runs as that machine's Send_UnitDeath ran it, the query 0x4B0BC0
   (tagpu_patches.c, THE KILLED SCRIPT OF A REPLAYED DEATH); else as a peer's, the destructor's
   run-now start. */
int tagpu_tx_replay_death(const unsigned char* rec, int carried, int own);

/* A recorded interception replayed on a puppet (tagpu_replay.c): the first projectile of the pool
   whose target point is `point` (three dwords) and whose weapon's index is `weapon` detonates
   (0x499EB0), as 0x49AF90 matches a 0x0E. Only on the game thread in play (the in-play handler at
   main+0x391F5). 1 when one detonated. */
int tagpu_wpn_replay_intercept(const unsigned char* point, unsigned int weapon);

/* A seek on a level that plays a recording (tagpu_replay.c, seek_run), on the game thread between
   two sim steps, after its kills and creates:
   - tagpu_effects_clear: every particle, explosion, debris record and flying piece gone, in
     either build; then the endless smoke made at or before the seek's GameTime (a geothermal
     vent's steam, which no later step would make again) fired again through its emitter. 1
     cleared, 0 when nothing could be (no main block, or the raise not in).
   - tagpu_patches_restore_begin, then the rebuild writes this file's declared tables, then
     tagpu_patches_restored re-establishes what their layouts cannot express: the air pool's
     triple, the hit delay queue's bounds and the ghost sweep's count. Nothing but C code may run
     between the two (the air pool's lock is held). It returns what it repaired. */
int tagpu_effects_clear(void);

/* THE PARTICLES' EMITTER EVENTS (tagpu_patches.c, THE PARTICLES AS EVENTS; inc/tagpu_pevt.h),
   game thread only. tagpu_pevt_on: 1 on a launch that draws the particles from events (Vulkan,
   the particle walk and the pool's alloc stub in). tagpu_pevt_copy: the live events whose reach
   box meets [l, r] x [t, b] (world x, y - alt / 2), in emission order, the newest `max` of them
   when more meet it, into `dst`; answers how many met it, `*wrote` how many were copied. */
struct TAGPU_PEVT;
int tagpu_pevt_on(void);
unsigned tagpu_pevt_copy(struct TAGPU_PEVT* dst, unsigned max, int l, int t, int r, int b,
                         unsigned* wrote);
/* the wind's prefix-sum rows the last copy's smoke events reach back to, 4 words a row, from
   *base on, the newest `max`: answers how many, *need how many they reach (tagpu_pevt.h
   TAGPU_PEVT_WIND) */
unsigned tagpu_pevt_wind(int* dst, unsigned max, unsigned* base, unsigned* need);
/* 1 once the terrain window bound at 0x484057 is landed, decided at attach: every path into the
   stock terrain body then passes it, and it never hands that body a tile set of no tiles -- the
   precondition of LoadMap being given a map whose tiles are ours (tagpu_terrown.h) */
int tagpu_patches_terrain_window_armed(void);
void tagpu_patches_restore_begin(void);
unsigned int tagpu_patches_restored(void);

/* One script slice, as the unit tick's call 0x48ADEB gives it: DoScriptsNow 0x4B0D60 on `cob`
   with dt 1, counted by `where` (tagpu_rec_slice_given). The unit tick's stub and a playing's
   deferred slices (tagpu_replay.c, THE SCRIPT SLICES) both come here; the game thread, on the COB
   object of a unit live in its slot. */
void tagpu_slice_give(char* cob, unsigned where);

/* The wind's generator state, for a level that plays a recording (tagpu_replay.c): the name its
   declaration has in a recording's header, and the state to draw from. The replay's first step
   sets the state the recording's first image holds, on the game thread, at the capture point of
   the level's first iteration, before its unit tick and its wind draw (0x49558F): the draws are
   then the recording's (tagpu_patches.c, *The playback's seed*). */
const char* tagpu_wind_state_name(void);
void tagpu_wind_state_set(unsigned long long state);

/* A harness's run seeds (tagpu_patches.c, A RUN'S SEEDS): with the lever tagpu_seeds.on in force,
   every random stream a level starts with is seeded from `seed` alone and the wind's and the
   meteors' schedules restart from the current GameTime; without it, nothing. The game thread,
   between two steps, on a level that is not a puppet. */
void tagpu_seed_run(unsigned int seed);

/* The temporary sight records' cap in force (tagpu_patches.c, fix_sight_cap): the engine's 20, or
   the N of a test launch's tagpu_sightcap.on. Whenever it returns N, the add 0x482910 refuses a
   record past N (`cmp eax,N; jge` at 0x48292C) and every level's block 0x483D88 holds N records
   of 36 bytes, the three sites being rows of the fail-closed table, which ends the process at the
   report rather than play with other bytes. Set once at install; read anywhere after. */
#define TAGPU_SIGHTCAP_STOCK 20u
unsigned int tagpu_sightcap(void);

/* The validated program of unit def `def`'s script: the blob at def +0x18E that the COB load bound to the def's
   model (cob_bind_loaded_model), found in the validated files the read hook keeps; NULL for none -- a scriptless
   type, or a build whose read hook is not installed. It lives as long as the blob: the level, freed only by the
   teardown on the game thread (cob_free_blob). */
struct TagpuCobProgram;
const struct TagpuCobProgram* tagpu_cob_def_program(const char* def);
#endif
