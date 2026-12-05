/* impai_seats.c -- which player records ImpAI plays on a live level, and the AI names (impai_seats.h). */
#include <string.h>
#include "impai_seats.h"
#include "tagpu_simreg.h"

/* Which records ImpAI plays and at which level, and the AI names. OWNER as tagpu_impai.c's impai_seats: the
   level init applies the choice on a live level only and a puppet's table comes from its recording. The
   battle room's step names an AI seat through impai_seats_ai_name (tagpu_skirmish.c), the name a network
   game's choice reads at the level init. */
SIM_FEATURE(impai_seat_rules, SIM_PUPPET_OWNER, "impai-handicap impai-observe impai-observe-perm stock-impai-observe impai-takeover-fresh stock-impai-takeover-fresh");

#define CTRL_AI     2
#define CTRL_REMOTE 3

void impai_seats_pick(const IMPAI_SEAT_REC rec[IMPAI_SEAT_RECS], int network, int skirmish, unsigned seatai,
                      unsigned seatrush, IMPAI_SEAT_PICK* out)
{
    unsigned i;
    memset(out, 0, sizeof *out);
    out->refused = -1;
    for (i = 0; i < IMPAI_SEAT_RECS; i++) {
        if (!rec[i].active) continue;
        out->live++;
        if (rec[i].control != CTRL_REMOTE) continue;
        if (network) {
            if (rec[i].info_ai) {
                out->remote_ai |= 1u << i;
                if (rec[i].named) out->remote_impai |= 1u << i;
            }
        } else if (out->refused < 0) {
            out->refused = (int)i;
        }
    }
    if (out->refused >= 0) return;
    for (i = 0; i < IMPAI_SEAT_RECS; i++)
        if (rec[i].active && rec[i].control == CTRL_AI && rec[i].ai_object &&
            (network ? rec[i].named : skirmish && (seatai >> i & 1u))) {
            out->marks |= 1u << i;
            if (network ? rec[i].rush : (seatrush >> i & 1u)) out->rush |= 1u << i;
        }
}

int impai_seats_named(const char* name, size_t cap)
{
    const size_t n = sizeof IMPAI_NAME_PREFIX - 1;
    return cap >= n && strncmp(name, IMPAI_NAME_PREFIX, n) == 0;
}

int impai_seats_choice_of_name(const char* name, size_t cap)
{
    const size_t n = sizeof IMPAI_NAME_RUSH;           /* the terminator included: the name whole */
    if (!impai_seats_named(name, cap)) return IMPAI_CHOICE_OTA;
    return cap >= n && memcmp(name, IMPAI_NAME_RUSH, n) == 0 ? IMPAI_CHOICE_RUSH : IMPAI_CHOICE_ECONOMY;
}

const char* impai_seats_label(int choice)
{
    return choice == IMPAI_CHOICE_ECONOMY ? IMPAI_NAME_ECONOMY : choice == IMPAI_CHOICE_RUSH ? IMPAI_NAME_RUSH
                                                                                            : OTA_LABEL;
}

static const int STEPS_IMPAI_FIRST[IMPAI_CHOICES] = { IMPAI_CHOICE_ECONOMY, IMPAI_CHOICE_RUSH, IMPAI_CHOICE_OTA };
static const int STEPS_OTA_FIRST[IMPAI_CHOICES] = { IMPAI_CHOICE_OTA, IMPAI_CHOICE_ECONOMY, IMPAI_CHOICE_RUSH };

int impai_seats_first(int impai_first)
{
    return (impai_first ? STEPS_IMPAI_FIRST : STEPS_OTA_FIRST)[0];
}

int impai_seats_next(int choice, int impai_first)
{
    const int* steps = impai_first ? STEPS_IMPAI_FIRST : STEPS_OTA_FIRST;
    int k;
    for (k = 0; k + 1 < IMPAI_CHOICES; k++)
        if (steps[k] == choice) return steps[k + 1];
    return -1;
}

void impai_seats_ai_name(char* out, int choice, const char* human, size_t cap)
{
    size_t n = sizeof OTA_NAME_PREFIX - 1, k = 0;
    if (choice == IMPAI_CHOICE_ECONOMY || choice == IMPAI_CHOICE_RUSH) {
        const char* label = impai_seats_label(choice);
        memcpy(out, label, strlen(label) + 1);
        return;
    }
    memcpy(out, OTA_NAME_PREFIX, n);
    while (n < IMPAI_NAME_CUT && k < cap && k < IMPAI_NAME_FIELD && human[k]) out[n++] = human[k++];
    out[n] = 0;
}

void impai_seats_list(unsigned mask, char* out)
{
    unsigned i, n = 0;
    for (i = 0; i < IMPAI_SEAT_RECS; i++) {
        if (!(mask >> i & 1u)) continue;
        if (n) out[n++] = ',';
        out[n++] = (char)('0' + i);
    }
    if (!n) memcpy(out, "none", 5);
    else out[n] = 0;
}

int impai_seats_level(int network, uint32_t difficulty)
{
    if (network) return IMPAI_LEVEL_HARD;
    return difficulty <= IMPAI_LEVEL_HARD ? (int)difficulty : -1;
}

/* 1 when text[0..n) is `word` without case (A..Z folded alone) */
static int label_is(const char* text, size_t n, const char* word)
{
    size_t i;
    for (i = 0; i < n && word[i]; i++) {
        const char a = text[i];
        if ((a >= 'A' && a <= 'Z' ? a + 32 : a) != word[i]) return 0;
    }
    return i == n && !word[i];
}

int impai_seats_label_levels(const char* text, uint8_t level[3])
{
    uint8_t got[3];
    unsigned seen = 0;
    int k;
    if (!text) return 0;
    for (k = 0; k < 3; k++) {
        const char* a = text;
        const char* b;
        while (*text && *text != '|') text++;
        b = text;
        while (a < b && (*a == ' ' || *a == '\t')) a++;
        while (b > a && (b[-1] == ' ' || b[-1] == '\t')) b--;
        if (label_is(a, (size_t)(b - a), "easy")) got[k] = 0;
        else if (label_is(a, (size_t)(b - a), "medium") || label_is(a, (size_t)(b - a), "normal")) got[k] = 1;
        else if (label_is(a, (size_t)(b - a), "hard")) got[k] = IMPAI_LEVEL_HARD;
        else return 0;
        if (seen >> got[k] & 1u) return 0;
        seen |= 1u << got[k];
        if (k < 2) {
            if (*text != '|') return 0;
            text++;
        }
    }
    memcpy(level, got, sizeof got);
    return 1;
}
