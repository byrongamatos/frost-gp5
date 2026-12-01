#ifndef FROST_CHORUS_H
#define FROST_CHORUS_H
#include "../modulation/modulation.h"
float frost_chorus_sample(FrostModulation *s,float input,const float *parameters);
/* Settled block entry (engine/effect.c): state is the slot's FrostEffectState. */
void frost_chorus_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
#endif
