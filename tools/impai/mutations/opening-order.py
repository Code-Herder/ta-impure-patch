"""THE OPENING'S ENERGY, THE OPENING'S DRAW, THE OPENING WAITS FOR ITS STORE, THE OPENING'S STALL WAITS, THE STALL
YIELDS TO THE FIRST PLANT and THE NEAREST WORTHWHILE with THE COMMANDER'S RECLAIM REACH (tools/impai/mutate.py):
impai_brain_test.c, check_open_energy, check_open_draw, check_stall_yields, check_stall_yield_reclaimer,
check_opening_order, check_reclaim, check_reclaim_nearest and check_reclaim_confidence.

NOT LISTED, an equivalent mutant: stall_yields without `!d->pending[IMPAI_C_FACTORY]`. Every plant want is 0 beside
an ordered factory (impai_brain.c, economy: want_factory, want_sea and want_tech each hold `!pending`), the
opening's energy is not owed beside one and the frame resumed is vetoed in a stall, so a builder passed on is
given no row between the stall's two and the row under the plant asks it the stall's energy in the same
assignment: the orders are the unmutated ones. The term states the bound; no fixture can part on it.

NOT LISTED, an equivalent mutant: open_energy_owed without `!st->opened`. The term it reads,
impai_econ_open_energy, holds whenever IMPAI_BRAIN.opened is set, so past the first factory nothing is owed either
way; the owed rule states its bound beside the term's."""
ECON = "impai_econ.c"
BUILD = "impai_build.c"
OWED = ("    return !st->opened && !st->open_e_refused && !d->pending[IMPAI_C_FACTORY] && d->done[IMPAI_C_MEX] >= 1 &&\n"
        "           !impai_econ_open_energy(d, 1);")
TERM = "    return d->e_expect + (ordered ? d->pe_extra : frames) >= d->open_draw;"
WAITS = "    return opening_holds(d) && e->energy < (need < full ? need : full);"
NEAREST = "                (best < 0 || d->rdist[k] < d->rdist[best] ||"
REACH = "    if (r <= comm_r) return walk <= comm_r;"
YIELDS = ("    return !st->opened && !st->open_stall_over && !d->pending[IMPAI_C_FACTORY] && "
          "impai_econ_open_energy(d, 1);")
M = [
    ("the opening's energy owed before the first extractor", ECON,
     OWED, OWED.replace("d->done[IMPAI_C_MEX] >= 1 &&", "(d->done[IMPAI_C_MEX] >= 1 || 1) &&")),
    ("the opening's energy owed only after open_mex extractors", ECON,
     OWED, OWED.replace("d->done[IMPAI_C_MEX] >= 1 &&", "impai_econ_open_mex(d) &&")),
    ("the opening's draw counts no finished energy building", "impai_brain.c",
     "    if (u->finished && cat != IMPAI_C_MAKER) d->e_expect += t->egain;",
     "    if (u->finished && cat != IMPAI_C_MAKER) d->e_expect += t->egain * (cat != IMPAI_C_ENERGY);"),
    ("the opening's draw met by a fixed count", ECON,
     TERM, "    return d->count[IMPAI_C_ENERGY] + (ordered ? d->pending[IMPAI_C_ENERGY] : 0) >= 2 + 0 * (int)frames;"),
    ("the opening never waits for its store", ECON,
     WAITS, "    return opening_holds(d) && e->energy < (need < full ? need : full) && 0;"),
    ("the opening waits for a store the storage cannot hold", ECON,
     WAITS, "    return opening_holds(d) && e->energy < need + 0.0f * full;"),
    ("the opening's stall builds energy", ECON,
     "        if (!d->want_factory && opening_holds(d)) a->held = 1;",
     "        if (!d->want_factory && opening_holds(d) && 0) a->held = 1;"),
    ("a held builder is asked the next rung", ECON,
     "        if (a.held) return 0;",
     "        if (a.held && 0) return 0;"),
    ("the reclaim takes the best score", BUILD,
     NEAREST, "                (best < 0 || d->rscore[k] > d->rscore[best] ||"),
    ("the reclaim's tie goes to the lower score", BUILD,
     "                  (d->rscore[k] > d->rscore[best] ||",
     "                  (d->rscore[k] < d->rscore[best] ||"),
    ("the commander walks back across the base for a feature", BUILD,
     REACH, "    if (r <= comm_r) return 1;"),
    ("the commander takes no feature round it past comm_r", BUILD,
     "    return r <= (uint32_t)FAR_PATCH_K * comm_r && walk <= IMPAI_CMD_RECLAIM_NEAR && patch_held(d, x, z);",
     "    return 0 && r <= (uint32_t)FAR_PATCH_K * comm_r && walk <= IMPAI_CMD_RECLAIM_NEAR && patch_held(d, x, z);"),
    ("the opening's energy beside an ordered plant", ECON,
     OWED, OWED.replace("!d->pending[IMPAI_C_FACTORY] &&", "(!d->pending[IMPAI_C_FACTORY] || 1) &&")),
    ("the opening's energy counts no order", ECON,
     OWED, OWED.replace("!impai_econ_open_energy(d, 1)", "!impai_econ_open_energy(d, 0)")),
    ("the opening's energy never met", ECON,
     OWED, OWED.replace("!impai_econ_open_energy(d, 1)", "(!impai_econ_open_energy(d, 1) || 1)")),
    ("a refused walk leaves the opening's energy owed", ECON,
     "        d->in->st->open_e_refused = 1;",
     "        d->in->st->open_e_refused = 0;"),
    ("the opening's energy asked after its walk was refused", ECON,
     OWED, OWED.replace("!st->open_e_refused &&", "(!st->open_e_refused || 1) &&")),
    ("the stall never yields", ECON,
     "    if (stall_yields(d)) {\n        if (!d->want_factory",
     "    if (stall_yields(d) && 0) {\n        if (!d->want_factory"),
    ("the stall yields past the opening", ECON,
     YIELDS, YIELDS.replace("!st->opened &&", "(!st->opened || 1) &&")),
    ("the stall yields before the opening's draw is met", ECON,
     YIELDS, YIELDS.replace("impai_econ_open_energy(d, 1);", "(impai_econ_open_energy(d, 1) || 1);")),
    ("the stall yields on the buildings counted alone", ECON,
     YIELDS, YIELDS.replace("impai_econ_open_energy(d, 1);", "impai_econ_open_energy(d, 0);")),
    ("a plant walk that orders nothing leaves the yield", ECON,
     "    if (a->plant_asked) d->in->st->open_stall_over = 1;",
     "    if (a->plant_asked && 0) d->in->st->open_stall_over = 1;"),
    ("the yield ends with no plant asked", ECON,
     "    if (a->plant_asked) d->in->st->open_stall_over = 1;",
     "    if (a->plant_asked || 1) d->in->st->open_stall_over = 1;"),
    ("the yield stands after it ended", ECON,
     YIELDS, YIELDS.replace("!st->open_stall_over &&", "(!st->open_stall_over || 1) &&")),
    ("a builder passed on is asked no energy", ECON,
     "    if (a->plant_asked) d->in->st->open_stall_over = 1;\n    return stall_energy(d, a);",
     "    if (a->plant_asked) d->in->st->open_stall_over = 1;\n    return 0 && stall_energy(d, a);"),
    ("the opening's energy ordered is not counted in the decision's income", ECON,
     "    d->pe_in += g;", "    d->pe_in += 0 * g;"),
    ("an energy order is not counted in the opening's terms", ECON,
     "    d->pe_extra += g;", "    d->pe_extra += 0 * g;"),
    ("the stall's rung passes a reclaimer on", ECON,
     "        if (a.n > 0 && stall_energy(d, &a)) {",
     "        if (a.n > 0 && rung_stall_energy(d, &a)) {"),
    ("the plant's rung does not say it was asked", ECON,
     "    a->plant_asked = 1;",
     "    a->plant_asked = 0;"),
]
