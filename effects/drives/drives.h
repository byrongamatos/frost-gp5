#ifndef FROST_DRIVES_H
#define FROST_DRIVES_H
/* Pedal-inspired overdrive/distortion models (TS808/TS9, BD-2, Klon,
 * Bluesbreaker, OCD, DS-1, RAT, Distortion+). Each kernel implements its own
 * topology: filter placement, clipping element/location, tone network and
 * gain law differ per model (see README.md). Per-instance state only; no
 * workspace. Parameters use the library's human units (knobs 0..100). */
#include "../common/frost_dsp.h"
#include "../common/block.h"
#define FROST_DRIVE_STATE 12u
/* z: signal state (cleared by reset). kc/c: knob-derived values (9-slot work). */
typedef struct { float z[FROST_DRIVE_STATE]; FrostKnobCache kc; float c[6]; } FrostDrive;
void frost_drive_reset(FrostDrive *s);
float frost_ts_sample(FrostDrive *s,float x,const float *p);
/* Settled block entries (loaded copies: frost_ovl_block, firmware frost_ovl_load). */
void frost_ts_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
void frost_ocd_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
extern FrostBlockFn frost_ts_block_kernel;   /* layout placeholder */
float frost_bd2_sample(FrostDrive *s,float x,const float *p);
float frost_klon_sample(FrostDrive *s,float x,const float *p);
float frost_bluesbreaker_sample(FrostDrive *s,float x,const float *p);
float frost_ocd_sample(FrostDrive *s,float x,const float *p);
float frost_ds1_sample(FrostDrive *s,float x,const float *p);
float frost_rat_sample(FrostDrive *s,float x,const float *p);
float frost_distplus_sample(FrostDrive *s,float x,const float *p);
#endif
