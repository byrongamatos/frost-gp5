#ifndef FROST_BASS_H
#define FROST_BASS_H
/* BASS: a bass line from the guitar, one octave down, the way
 * the classic analog octave dividers do it. A steep low-pass leaves the
 * fundamental dominant even when the string's second harmonic is strong, a
 * Schmitt trigger counts its cycles and a flip-flop inverts every other one,
 * which halves the frequency. The sub-octave follows the playing dynamics, a
 * gate keeps it silent between notes and TONE rounds it. Single notes only:
 * chords confuse any octave divider. Mono, no latency, no workspace; the
 * state fits FrostEffectState. Parameters in the library's human units:
 * SUB, DRY and TONE 0..100, LEVEL 0..100 with 50 = unity. */
#define FROST_BASS_STATE 16u
typedef struct { float z[FROST_BASS_STATE]; } FrostBass;
void frost_bass_reset(FrostBass *s);
float frost_bass_sample(FrostBass *s,float x,const float *p);
#endif
