#ifndef FROST_DRIVES2_H
#define FROST_DRIVES2_H
/* Second set of pedal-inspired drive models (SD-1, MT-2, HM-2, FZ-2 styles).
 * Same approach as effects/drives: each kernel has its own topology and is
 * its own overlay module; state is per slot (no workspace) and fits
 * FrostEffectState. Gains derived from knobs are cached and recomputed only
 * when a control changes, so no exp2/sin call runs per sample at rest.
 * Parameters use the library's human units (knobs 0..100, EQ in dB, Hz). */
#define FROST_DRIVE2_STATE 28u
typedef struct { float z[FROST_DRIVE2_STATE]; } FrostDrive2;
void frost_drive2_reset(FrostDrive2 *s);
float frost_sd1_sample(FrostDrive2 *s,float x,const float *p);
float frost_mt2_sample(FrostDrive2 *s,float x,const float *p);
float frost_hm2_sample(FrostDrive2 *s,float x,const float *p);
float frost_fz2_sample(FrostDrive2 *s,float x,const float *p);
/* Settled block entries (loaded copies: frost_ovl_block, firmware frost_ovl_load). */
void frost_mt2_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
void frost_hm2_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
void frost_fz2_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
#endif
