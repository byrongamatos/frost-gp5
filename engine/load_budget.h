#ifndef FROST_LOAD_BUDGET_H
#define FROST_LOAD_BUDGET_H
/* 32i DSP load admission. A route or preset is refused (FROST_SLOT_DSP_LIMIT,
 * "DSP LIMIT" on the pedal) when its estimated DSP cycles per 64-sample block
 * exceed FROST_LOAD_BUDGET_CYCLES. The block deadline is 278,494 cycles (100%
 * on the DSP meter); the budget keeps room for the work outside the effects
 * (~30-40k: audio I/O, IR link, line stage), knob-edit commands and route fades.
 *
 * Estimate = FROST_LOAD_BASE_CYCLES + sum of the per-type costs of every
 * non-empty slot (bypassed slots included: they can be switched on later).
 * Costs are the slot-load meter maxima measured on the pedal, each type alone
 * with default settings, rounded up to 100 cycles: the larger of the silent
 * sweep (2026-11-23, build 32h) and a sweep WHILE PLAYING (2026-11-24, build
 * 32v; reverbs and delays cost more with a signal). SPACE is costed per MODE
 * (frost_load_rv6_mode): a preset uses its stored mode, a route change the
 * slot's current mode, and a MODE edit is refused when the new mode would not
 * fit (frost_slots_apply). Checked against the pedal while playing:
 *   SCREAM UK-800 IR DIGI SPACE(mode 2)  274,100  measured 272-278k, late blocks (refused now)
 *   BOOST  UK-800 IR DIGI SPACE(mode 2)  248,000  (factory Singing Lead since beta.10)
 * UK-800/CALI/BROWN re-measured silent after the tightening (2026-11-24,
 * candidate amp1): 81,674 each; their cost does not depend on the signal.
 * Re-measure when an effect's cost changes
 * (each effect alone on the pedal with the slot-load meter, while playing). */
#include "engine/metadata.h"
#include "engine/hot_code.h"
/* Table and estimate live in dsp-data flash (FROST_XDATA/FROST_XCODE): DSP
 * code flash has no room, and they run only on a route/preset request.
 * Include from exactly one translation unit (firmware/protocol/slots.c). */
/* Base: whole-block cost with every slot empty. 9-slot step 5 (2026-11-30):
 * measured 18,583 max / 15,473 mean on the pedal (load meter, idle, no
 * commands); was an estimate of 20,000. */
#define FROST_LOAD_BASE_CYCLES 19000u
/* Nine slots (2026-12-01): 250,000 admitted chains that broke the controller IR link on every
 * edit and even idle. Pedal sweep of nine-block IR chains with single edits (A7b, silent): quiet
 * block total <= ~245k stays clean, ~256k breaks; total ~= estimate + 32..40k. 220,000 keeps every
 * factory preset loadable (highest: AMBIENT BLOOM 218,100, NASHVILLE SNAP 218,000; both measured
 * clean, totals 236k/228k) and refuses the 256k sweep chain (220,300 with WARM corrected). */
/* 2026-12-02: 230,000. After the 9-slot speed work the table tracks the measured quiet total
 * within ~5k (variant sweep of the live chain GATE BOOST drive EQ NAM-LITE IR mod delay reverb,
 * 27 chains, no late blocks, 0/12 IR-link breaks up to 245k), no longer estimate + 32..40k.
 * 230,000 keeps >= ~12k under the ~245k edit-safe total for playing. */
#define FROST_LOAD_BUDGET_DEFAULT 230000u
#ifndef FROST_LOAD_BUDGET_CYCLES
#define FROST_LOAD_BUDGET_CYCLES FROST_LOAD_BUDGET_DEFAULT
#endif
static const uint32_t frost_load_cost[FROST_EFFECTS] FROST_XDATA={
     /* 14 DS-1, 57 BOOST: 9-slot step 5 (2026-12-01), silent, alone in slot 1:
      * BOOST 8,845 -> 7,845 (old value scaled); DS-1 41,365 after (no same-pedal
      * before value; silent max +2%, above its old 40,400). */
     /* 9, 10, 11, 13, 15, 16, 31, 32: 9-slot step 4 (2026-11-30): old value x
      * after/before silent slot-load maxima on the same pedal: TS 33,112 ->
      * 33,100, BD-2 40,655 -> 41,158, KLON 36,241 -> 37,535 (code unchanged:
      * overlay placement), OCD 56,104 -> 51,280, RAT 43,153 -> 36,789, DIST+
      * 39,656 -> 33,770, GE-7 38,134 -> 33,888, NS-2 34,574 -> 16,777. */
      3700,  8200,  6200, 23900, 10800, 23100,   /*  0.. 5 */
     /* 6 CHORUS, 9 TS, 17 DIGI: block entries (B4, 2026-12-01). Pedal, no-limit test image, quiet
      * block total with the block removed from GATE BOOST TS EQ IR CHORUS DIGI SPACE (base 183.5k,
      * two runs): TS 22,200 (was 33,300), CHORUS 17,000 (22,600), DIGI 20,000 (35,400); +100. */
     17100, 22500, 66900, 22300, 41200, 39300,   /*  6..11 */
     /* 17 DIGI, 19 SPACE (HALL), 42 TAPE, 60 PING: half-rate echo/reverb paths (B1/B2, 2026-12-01),
      * pedal quiet block total with the block removed from the target chain (GATE BOOST TS EQ IR
      * CHORUS DIGI SPACE, no-limit test image): DIGI 35,400 (was costed 32,000, 9k under before
      * B2), SPACE HALL 42,300 (55,800 before B1), TAPE 32,200 and PING 28,300 swapped in for DIGI. */
     /* 9-slot round 2 (2026-12-02): block entries, and the line/USB output in LARGE. Pedal,
      * no-limit test image, quiet totals with one block swapped into GATE BOOST TS EQ NAM-LITE IR
      * CHORUS DIGI SPACE (199.7k): cost = swapped-out block + difference, +100. OBSESS 38,800,
      * BBD 43,900, EQ-7 28,600, TAPE 28,200, MEGA 37,700, SAW 32,200, BLAST 43,900. DS-1
      * (unchanged) came out at 40.4k against its 42,200: the method agrees. */
     27300, 38800, 42200, 37200, 35600, 20100,   /* 12..17 */
     /* 22 WARM: 24,000 -> 29,000 (2026-12-01): in the nine-block IR sweep, WARM in place of TREM
      * (18,300) raised the quiet block total by 10.5k, not 5.7k. */
     43900, 42300, 68700, 18300, 29000, 28800,   /* 18..23 */
     /* 28 OCTAVE, 34 DROP: beta.15 splicing shifters (effects/common/pitch_shift.h).
      * NOT yet measured on the pedal: the old pedal maxima (110,700 / 33,500)
      * scaled by the new/old Cortex-M4 emulator block maxima
      * (tools/pitch_arm_bench.py: 54,924/41,495 and 25,497/14,350, plus
      * ~1,300 slot overhead each), rounded up. Re-measure while playing. */
     29900, 41900, 33500, 12200,145500, 12200,   /* 24..29 */
     22200, 28600, 17400, 78000, 57400, 32400,   /* 30..35 */
     28300, 12800, 12100, 21700, 15200, 29600,   /* 36..41 */
     /* 45..51 amp heads and 33 NAM FCM: 9-slot AMP kernels (2026-11-30, branch
      * nine-slot-amp), pedal slot-load meter, alone in slot 1, defaults, ON,
      * before -> after on the same pedal: UK-800 81,680 -> 56,325, CALI/BROWN
      * 81,802 -> 56,441 (56,441 at GAIN 100; signal-independent, costed at the
      * maximum), US-DLX 51,545 -> 37,548, JAZZ 51,581 -> 35,575, NAM 84,735 ->
      * 74,492. US-DLX, JAZZ and NAM: the old table value scaled by after/before,
      * rounded up; US-DBL 35,575 and CHIME 35,569 (after only): +6%. */
     /* 42 TAPE: 46,500 (2026-12-02): in the variant sweep TAPE in place of DIGI measured 233.1k
      * against an estimate of 218.8k (the B2 swap value was 14.3k low). Block entry: 28,200 (see 13). */
     28200, 42200, 45800, 39200, 37800, 37800,   /* 42..47 */
     37600, 56500, 56500, 56500,   /* 48..51 */
     /* 52..58 ROTARY RING CRUSH H-TREM MUFF BOOST SWELL */
     32900, 13100,  9700, 18700, 36100,  7900, 16200,
     /* 59 CALI EQ: slot-load meter max 29,608 on the pedal (2026-11-25,
      * beta.14 check build, alone in slot 1, defaults, ON; signal-independent). */
     29700,
     /* 60 PING: pedal 2026-11-25 (stereo build), silent, alone, ON: slot 35,503
      * in STEREO (29,877 in MONO) plus ~2,100 for the stereo output stage; with
      * the ~7% delays add while playing (DIGI 30.1k silent / 32.0k playing).
      * Half rate (B2): 28,300 in the target chain (see 17). */
     28300,
     /* 61 SL-100: pedal 2026-11-25 with the settled block kernel, alone, ON,
      * silent (amp cost does not depend on the signal): LEAD 80,959 (the
      * default and the costliest), CRUNCH 67,399 (BRT 68,485), CLEAN 53,305
      * (BRT 54,398). Costed at LEAD. (Per-sample kernel was LEAD 102,021.) */
     81000,
     /* 62..65 YELLOW MEGA SAW BLAST (effects/drives2): pedal 2026-11-30
      * (build 0.1.0-dev.drives2), alone in slot 1, defaults, ON, silent: slot-load
      * meter max YELLOW 30,863, MEGA 44,917, SAW 42,916 (42,894 at LOW/HIGH
      * 100), BLAST I 46,896, BOOST 30,787, II 49,532 (costed at II). Same run:
      * MOUSE 43,134, OBSESS 56,100, SCREAM 33,098, ORANGE 39,850, each within
      * 1.5% under its table value (which includes playing), so costed at the
      * silent maximum +2%, rounded up. Not yet re-measured while playing. */
     31500, 37700, 32200, 43900,
     /* 66 BASS (effects/bass): pedal 2026-11-30 (main 396258e + #21), alone in
      * slot 1, defaults, ON, silent: slot-load meter max 24,712 (24,713 in
      * BASS YELLOW UK-800 IR). Costed at silent max +2%, rounded up, like the
      * drives; the 18,000 estimate was low. */
     25300,
     /* 67 WAH (effects/wah): pedal 2026-12-02 (stage-w1), alone in slot 1, load meter process
      * max 33,625 against 20,769 empty: 12,856 (same with EXP ON, and +100 while CC 11 sweeps at
      * 100 messages a second). Costed +2%, rounded up. */
     13200
};
typedef char FrostLoadCostTable[(sizeof frost_load_cost/sizeof frost_load_cost[0]==FROST_EFFECTS)?1:-1];
/* SPACE (RV-6) by MODE 0..4, measured while playing (2026-11-24): 61,400 63,500
 * 81,600 97,000 106,200. 9-slot reverb work (2026-11-30): scaled by the silent
 * after/before slot-load maxima on the same pedal (ROOM 54,181 -> 47,238, HALL
 * 52,145 -> 45,694, PLATE 62,885 -> 53,898, MOD 81,909 -> 75,832, SHIMMER
 * 84,177 -> 72,763), rounded up; SPACE's default (index 19) is HALL. REVERB
 * (8) 64,375 -> 61,265 and SPRING (20) 56,072 -> 58,711 (slower: code
 * placement, not more work) scaled the same way. Re-measure while playing.
 * B1 (2026-12-01): ROOM/HALL/PLATE/MOD run at half rate; HALL measured 55,800 -> 42,300 in the
 * target chain, the other three scaled by the same ratio, rounded up; SHIMMER stays full rate. */
static const uint32_t frost_load_rv6_mode[5] FROST_XDATA={40800,42300,53200,68300,91800};
/* NAM (FCM) by QUALITY 0 = 2X (the table's 78,000), 1 = LITE: saturation at 1x
 * without the 20-tap anti-alias filters. Pedal 2026-12-01 (stage-b3, load meter,
 * NAM alone in slot 1, two runs each): process max empty 19,284, 2X 93,676, LITE
 * 57,103, so NAM adds 74,392 (2X) and 37,819 (LITE). LITE = 78,000 x 37,819/74,392,
 * rounded up. In the full target chain NAM 2X added ~90k (overloaded run). */
static const uint32_t frost_load_fcm_quality[2] FROST_XDATA={78000,39700};
#define FROST_LOAD_MODE_UNKNOWN 255u
/* The parameter whose value changes a block's cost: SPACE MODE (3), NAM QUALITY (6). */
static inline unsigned frost_load_mode_param(unsigned type)
{ return type==FROST_RV6?3u:type==FROST_FCM?6u:FROST_LOAD_MODE_UNKNOWN; }
/* Cost of type at mode (FROST_LOAD_MODE_UNKNOWN or out of range = the table's default). In
 * dsp-data flash like the estimate: an outlined copy in DSP code flash shifted the boot layout. */
FROST_XCODE static inline uint32_t frost_load_mode_cost(unsigned type,unsigned mode)
{ return type==FROST_RV6 && mode<5u?frost_load_rv6_mode[mode]:type==FROST_FCM && mode<2u?frost_load_fcm_quality[mode]:frost_load_cost[type]; }
/* modes[i]: SPACE MODE / NAM QUALITY of slot i (FROST_LOAD_MODE_UNKNOWN = the default cost); may be NULL. */
uint32_t frost_load_estimate_modes(const unsigned *types,const unsigned *modes);
FROST_XCODE uint32_t frost_load_estimate_modes(const unsigned *types,const unsigned *modes)
{
    unsigned i;uint32_t sum=FROST_LOAD_BASE_CYCLES;
    for(i=0;i<FROST_SLOTS;++i)if(types[i]<FROST_EFFECTS)
        sum+=frost_load_mode_cost(types[i],modes?modes[i]:FROST_LOAD_MODE_UNKNOWN);
    return sum;
}
static inline uint32_t frost_load_estimate(const unsigned *types){return frost_load_estimate_modes(types,0);}
static inline int frost_load_fits(const unsigned *types){return frost_load_estimate(types)<=FROST_LOAD_BUDGET_CYCLES;}
static inline int frost_load_fits_modes(const unsigned *types,const unsigned *modes)
{return frost_load_estimate_modes(types,modes)<=FROST_LOAD_BUDGET_CYCLES;}
#endif
