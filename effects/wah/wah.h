#ifndef FROST_WAH_H
#define FROST_WAH_H
/* WAH: a foot-controlled wah in the style of the classic inductor wah pedals
 * (the Cry Baby family): a resonant band-pass swept from about 350 Hz with the
 * heel down to about 2.2 kHz with the toe down, exponentially, as the
 * pedal's potentiometer and inductor do. Frost's own approximation, not a
 * circuit model of a particular unit.
 * Parameters (library human units): PEDAL 0..100 (heel..toe), Q 0..100
 * (resonance, 50 = the classic setting), LEVEL 0..100 (50 = unity), EXP
 * OFF/ON. With EXP ON the position follows the expression pedal (MIDI CC 11,
 * docs/Midi%20Command.md) once one has been moved; until then, and with EXP
 * OFF, PEDAL sets it (a fixed "cocked" wah). Position changes glide (~8 ms)
 * so a 7-bit expression pedal does not step. Mono, no latency, no workspace. */
#include <stdint.h>
#define FROST_WAH_STATE 8u
typedef struct { float z[FROST_WAH_STATE]; } FrostWah;
/* Latest expression pedal position from the controller: 0 = none received
 * since start-up, else 1 + the MIDI value (0..127). Written by the DSP's
 * command handler between audio blocks, read by the WAH blocks. */
extern uint32_t frost_expression_q;
void frost_wah_reset(FrostWah *s);
float frost_wah_sample(FrostWah *s,float x,const float *p);
void frost_wah_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);   /* settled block entry */
#endif
