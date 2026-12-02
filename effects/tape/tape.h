#ifndef FROST_TAPE_H
#define FROST_TAPE_H
#include "../delay/delay.h"
typedef struct { FrostDelay *ring; float distance,phase,flutter,lp[2],hp; } FrostTape;
void frost_tape_reset(FrostTape *s);
float frost_tape_sample(FrostTape *s,float x,const float *p);
void frost_tape_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);   /* settled block entry */
#endif
