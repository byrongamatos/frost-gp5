#include "tape.h"
#include <string.h>
#include "../common/filters.h"
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"

void frost_tape_reset(FrostTape *s)
{FrostDelay *r=s->ring;memset(s,0,sizeof(*s));s->ring=r;if(r){r->position=r->valid=0;frost_dr_reset(&r->rate);}}
/* Nine slots (2026-12-01): the echo path runs at 22,050 Hz (frost_dr_*, delay.h): distances
 * in half-rate samples (echoes 0.09 ms late from the resampling), glide, wow and flutter at the
 * same speed in seconds, the 7 kHz and 80 Hz filters mapped; dry and MIX at 44,100 Hz. */
static inline __attribute__((always_inline)) float tape_echo_h(FrostTape *s,FrostDelay *m,float u,const float *p)
{
    float desired=p[0]*22.05f,diff,read,echo=0.0f,a;unsigned d,i,j;
    if(!s->distance)s->distance=desired;
    diff=desired-s->distance;s->distance+=frost_clampf(diff*(1.0f/512.0f),-2.0f,2.0f);   /* slew ratio: unchanged */
    s->phase=frost_phase_advance(s->phase,1.4f);s->flutter=frost_phase_advance(s->flutter,12.6f);
    read=s->distance+0.005f*p[3]*(10.0f*frost_sin01(s->phase)+1.5f*frost_sin01(s->flutter));
    read=frost_clampf(read,1.0f,17640.0f);d=(unsigned)read;
    if(d<=m->valid){float older;
        i=m->position>=d?m->position-d:m->position+FROST_DELAY_PCM-d;j=i?i-1u:FROST_DELAY_PCM-1u;
        echo=frost_unpcm16(m->line.pcm[i]);older=d+1u<=m->valid?frost_unpcm16(m->line.pcm[j]):0.0f;
        echo+=(read-(float)d)*(older-echo);}
    a=FROST_DR_POLE(frost_onepole(7000.0f-55.0f*p[4]));echo=frost_lp(&s->lp[1],frost_lp(&s->lp[0],echo,a),a);
    echo=frost_hp(&s->hp,echo,FROST_DR_POLE(frost_onepole(80.0f)));
    /* Tape compression belongs to the recording path, including first repeat. */
    {float drive=1.0f+0.04f*p[5],v=u+0.95f*p[1]*0.01f*echo;
        m->line.pcm[m->position]=frost_pcm16(frost_soft_clip(v*drive)/drive);}
    if(++m->position==FROST_DELAY_PCM)m->position=0;if(m->valid<FROST_DELAY_PCM)++m->valid;
    return echo;
}
FROST_NOINLINE FROST_OVL(tape) float frost_tape_sample(FrostTape *s,float x,const float *p)
{
    FrostDelay *m=s->ring;float u=0.0f,echo=0.0f;unsigned odd=frost_dr_in(&m->rate,x,&u);
    if(odd)echo=tape_echo_h(s,m,u,p);
    echo=frost_dr_out(m->rate.a,echo,odd);
    return x+(echo-x)*(p[2]*0.01f);
}

#include "../../engine/overlay_far_off.h"
