#include "chorus.h"
#include "../../engine/hot_code.h"
FROST_HOT float frost_chorus_sample(FrostModulation *s,float input,const float *parameters)
{return frost_modulation_sample(s,input,parameters,0);}
/* Settled block entry: state is the slot's effect state, whose first word is the
 * chorus's FrostModulation pointer (FrostEffectState.modulation). */
FROST_HOT FROST_LARGE_ONLY void frost_chorus_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{(void)p_start;frost_modulation_block(*(FrostModulation *const *)state,x,y,n,p,0);}
