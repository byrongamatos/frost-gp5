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
/* desired: TIME in half-rate samples; w: wow/flutter depth; a: 7 kHz..1.5 kHz pole at the
 * half rate; fb: (0.95 F.BACK) / 100; drive: tape compression. Knob-derived, once per block. */
static inline __attribute__((always_inline)) float tape_echo_h(FrostTape *s,FrostDelay *m,float u,float desired,float w,float a,float fb,float drive)
{
    float diff,read,echo=0.0f;unsigned d,i,j;
    if(!s->distance)s->distance=desired;
    diff=desired-s->distance;s->distance+=frost_clampf(diff*(1.0f/512.0f),-2.0f,2.0f);   /* slew ratio: unchanged */
    s->phase=frost_phase_advance(s->phase,1.4f);s->flutter=frost_phase_advance(s->flutter,12.6f);
    read=s->distance+w*(10.0f*frost_sin01(s->phase)+1.5f*frost_sin01(s->flutter));
    read=frost_clampf(read,1.0f,17640.0f);d=(unsigned)read;
    if(d<=m->valid){float older;
        i=m->position>=d?m->position-d:m->position+FROST_DELAY_PCM-d;j=i?i-1u:FROST_DELAY_PCM-1u;
        echo=frost_unpcm16(m->line.pcm[i]);older=d+1u<=m->valid?frost_unpcm16(m->line.pcm[j]):0.0f;
        echo+=(read-(float)d)*(older-echo);}
    echo=frost_lp(&s->lp[1],frost_lp(&s->lp[0],echo,a),a);
    echo=frost_hp(&s->hp,echo,FROST_DR_POLE(frost_onepole(80.0f)));
    /* Tape compression belongs to the recording path, including first repeat. */
    {float v=u+fb*echo;
        m->line.pcm[m->position]=frost_pcm16(frost_soft_clip(v*drive)/drive);}
    if(++m->position==FROST_DELAY_PCM)m->position=0;if(m->valid<FROST_DELAY_PCM)++m->valid;
    return echo;
}
/* 9-slot work: one call per block with the knob-derived values computed once (one
 * divide per half-rate sample less); bit-identical. The per-sample entry is a one-sample block. */
FROST_HOT FROST_NOINLINE FROST_OVL(tape) void frost_tape_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostTape *s=(FrostTape *)state;FrostDelay *m=s->ring;unsigned i;
    const float desired=p[0]*22.05f,w=0.005f*p[3],a=FROST_DR_POLE(frost_onepole(7000.0f-55.0f*p[4])),fb=0.95f*p[1]*0.01f,
        drive=1.0f+0.04f*p[5],mix=p[2]*0.01f;
    (void)p_start;
    for(i=0;i<n;++i){
        float u=0.0f,echo=0.0f,xi=x[i];unsigned odd=frost_dr_in(&m->rate,xi,&u);
        if(odd)echo=tape_echo_h(s,m,u,desired,w,a,fb,drive);
        echo=frost_dr_out(m->rate.a,echo,odd);
        y[i]=xi+(echo-xi)*mix;
    }
}
FROST_NOINLINE FROST_OVL(tape) float frost_tape_sample(FrostTape *s,float x,const float *p)
{float y;frost_tape_block(s,&x,&y,1u,p,0);return y;}

#include "../../engine/overlay_far_off.h"
