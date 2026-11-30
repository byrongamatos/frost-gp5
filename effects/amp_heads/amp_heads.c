#include "amp_heads.h"
#include <string.h>
#include "../common/filters.h"
#include "../../engine/hot_code.h"

/* Original behavioral parameters, not extracted weights or component values.
 * Deluxe/Twin blackface, AC30 Top Boost, JC clean, 2203 crunch,
 * Rectifier Modern lead, 5150III 6L6 lead are the intended starting voices.
 * beta.11: the lead voices (UK-800, CALI, BROWN) are tighter, like the real amps.
 * A second input high-pass pole (once per input sample) and higher inter-stage high-passes keep a
 * single-coil neck pickup's bass out of the clipping stages (host two-tone
 * 82 Hz + 700 Hz IMD at GAIN 80: CALI +2.6 -> -14.4 dB, BROWN +1.1 -> -19.6,
 * UK-800 -7.6 -> -28.9); a post-clip ~120 Hz shelf restores the low end,
 * sag is reduced and the trims keep the old loudness within about 0.5 dB. */
FROST_XCODE FROST_COLD void frost_amphead_reset(FrostAmpHead *s,unsigned voice)
{
    static const float cfg[7][12]={
        /* HP, inter HP, gain, stage gain, power, bias, sag, mids, low/high, bright, trim */
        {38,  55,  7,1.5f,2.2f,.12f,.40f,.48f,180,1100,.45f,.75f},
        {30,  45,  4,1.2f,1.0f,.05f,.06f,.55f,160,1000,.65f,.85f},
        {65, 100, 10,1.8f,1.8f,.16f,.22f,.75f,250,1500,.85f,.65f},
        {20,  30,  2,1.0f,1.0f,   0,   0,1.0f,160,1800,.30f,1.15f},
        {120,250, 28,2.8f,1.4f,.08f,.08f,1.1f,250,1600,.55f,.55f},
        {110,220, 55,3.6f,1.5f,.18f,.12f,.65f,160,1200,.35f,.54f},
        {140,300, 69,4.2f,1.3f,.10f,.06f,.85f,210,1700,.65f,.51f}
    };
    const float *c;
    if(voice>6u)voice=0;
    memset(s,0,sizeof(*s));c=cfg[voice];
    s->input_hp=frost_onepole(c[0]*.5f);s->inter_hp=frost_onepole(c[1]*.5f);
    s->drive=c[2];s->stage_drive=c[3];s->power_drive=c[4];s->bias=c[5];
    s->sag=c[6];s->mid_voice=c[7];s->low_hz=frost_onepole(c[8]*.5f);
    s->high_hz=frost_onepole(c[9]*.5f);s->brightness=c[10];s->trim=c[11];
    s->voice=voice;
    s->zero=frost_soft_clip(s->bias);
}

#include "../../engine/overlay_far_on.h"
/* Voice structure: input high-pass and drive, then one (clean voices) or three
 * (lead voices UK-800, CALI, BROWN) asymmetric triode-like clip stages at 2x
 * (two nonlinear substeps with linear interpolation and two-pole reduction;
 * reduces aliasing, does not make high gain alias-free), the loaded tone
 * network (a compact approximation, not an exact passive RC solver), the power
 * stage with sag, presence/AC30 CUT and the low shelf. The lead voices add a
 * second pre-clip high-pass (once per input sample), a ~5 kHz Miller low-pass
 * before each stage and decimation low-passes at 8 kHz on the 2x rate (host,
 * GAIN 80: aliasing 26-33 dB -> 43-51 dB below the note). */
#if defined(__GNUC__) && !defined(__clang__)
#define FROST_AMPHEAD_OPT __attribute__((optimize("fp-contract=off")))
#else
#define FROST_AMPHEAD_OPT
#endif
/* Two soft clips (x(27+x^2)/(27+9x^2), +-1 beyond +-3) sharing one divide:
 * a/b, c/d = a*d/(b*d), c*b/(b*d). Same curve as frost_soft_clip within
 * float rounding; the denominators stay in [27,108], so b*d cannot overflow. */
FROST_FINLINE FROST_AMPHEAD_OPT void frost_amphead_clip2(float *u,float *v)
{
    float x=*u,y=*v,nx,dx,ny,dy,r;
    if(x>3.0f){nx=1.0f;dx=1.0f;}else if(x< -3.0f){nx=-1.0f;dx=1.0f;}else{float x2=x*x;nx=x*(27.0f+x2);dx=27.0f+9.0f*x2;}
    if(y>3.0f){ny=1.0f;dy=1.0f;}else if(y< -3.0f){ny=-1.0f;dy=1.0f;}else{float y2=y*y;ny=y*(27.0f+y2);dy=27.0f+9.0f*y2;}
    r=1.0f/(dx*dy);*u=nx*dy*r;*v=ny*dx*r;
}
/* The same pair for the biased triode stages, returning clip(x)-clip(bias)
 * as (n*K-nb*d)/(d*K) with K, nb the bias's denominator and numerator: it
 * is exactly 0 when x equals the bias, so silence stays exactly silent. */
FROST_FINLINE FROST_AMPHEAD_OPT void frost_amphead_clip2b(float *u,float *v,float bias,float K,float nb)
{
    float x=*u+bias,y=*v+bias,nx,dx,ny,dy,r;
    if(x>3.0f){nx=1.0f;dx=1.0f;}else if(x< -3.0f){nx=-1.0f;dx=1.0f;}else{float x2=x*x;nx=x*(27.0f+x2);dx=27.0f+9.0f*x2;}
    if(y>3.0f){ny=1.0f;dy=1.0f;}else if(y< -3.0f){ny=-1.0f;dy=1.0f;}else{float y2=y*y;ny=y*(27.0f+y2);dy=27.0f+9.0f*y2;}
    nx=nx*K-nb*dx;ny=ny*K-nb*dy;dx*=K;dy*=K;
    r=1.0f/(dx*dy);*u=nx*dy*r;*v=ny*dx*r;
}
/* 9-slot work (2026-11-30): the block path runs both 2x substeps of a sample
 * side by side, stage by stage. Every filter still sees the same inputs in
 * the same order as frost_amphead_sample (substep 0, then 1), so only the
 * shared clip divide and the per-block reciprocals differ, at float-rounding
 * level. State lives in locals for the whole block, and the lead (3-stage)
 * and clean (1-stage) voices are separate loops. The sample kernel remains
 * the fallback/reference for CUT policy and knob ramps. */
FROST_FINLINE FROST_AMPHEAD_OPT void frost_amphead_run(FrostAmpHead *s,const float *x,float *out,unsigned n,const float *p,unsigned lead)
{
    float gain=p[0]*.01f,master=p[5]*.02f,detail=p[4]*.01f;
    float b=p[1]*.01f,m=p[2]*.01f,t=p[3]*.01f;
    float drive=.2f+s->drive*gain*gain,power=(.2f+master*master)*s->power_drive;
    float low=.2f+2.4f*b*b,mid=(.12f+2.0f*m*m)*s->mid_voice,high=.2f+2.4f*t*t;
    float inv_den=1.0f/(.7f+.25f*b+.2f*t),inv_power=1.0f/(.2f+s->power_drive);
    float presence=s->voice==2u?-1.5f*detail:s->brightness*2.0f*detail;
    float aa=lead?frost_onepole(4000.0f):frost_onepole(8000.0f),ml=frost_onepole(2500.0f);
    float pc=frost_onepole(1500.0f),bc=frost_onepole(60.0f),dcc=frost_onepole(15.0f),bass_mix=lead?1.0f:.05f;
    float attack=frost_time_ms(20.0f),release=frost_time_ms(180.0f),out_gain=s->trim*master*frost_level(p[6]);
    float tight=2.0f*s->input_hp,ihp=s->input_hp,ihp2=s->inter_hp,sd=s->stage_drive,bias=s->bias;
    float b2=bias*bias,K=27.0f+9.0f*b2,nb=bias*(27.0f+b2);   /* clip(bias)=nb/K; |bias|<=0.18 */
    float lo_hz=s->low_hz,hi_hz=s->high_hz,sag=s->sag;
    float zt=s->tight,h0=s->hp[0],h1=s->hp[1],h2=s->hp[2],m0=s->miller[0],m1=s->miller[1],m2=s->miller[2];
    float zl=s->low,zm=s->mid,zp=s->presence,zb=s->bass,a0=s->aa[0],a1=s->aa[1],zd=s->dc,env=s->envelope,prev=s->previous;
    unsigned i;
    for(i=0;i<n;++i){
        float in=x[i],u,v,lu,lv,ru,rv,mu,mv,c,w;
        if(lead){zt+=tight*(in-zt);in-=zt;}
        u=.5f*(prev+in);v=in;
        h0+=ihp*(u-h0);u-=h0;u*=drive;
        h0+=ihp*(v-h0);v-=h0;v*=drive;
        if(lead){
            m0+=ml*(u-m0);u=m0;m0+=ml*(v-m0);v=m0;
            frost_amphead_clip2b(&u,&v,bias,K,nb);
            h1+=ihp2*(u-h1);u=(u-h1)*sd;h1+=ihp2*(v-h1);v=(v-h1)*sd;
            m1+=ml*(u-m1);u=m1;m1+=ml*(v-m1);v=m1;
            frost_amphead_clip2b(&u,&v,bias,K,nb);
            h2+=ihp2*(u-h2);u=(u-h2)*sd;h2+=ihp2*(v-h2);v=(v-h2)*sd;
            m2+=ml*(u-m2);u=m2;m2+=ml*(v-m2);v=m2;
            frost_amphead_clip2b(&u,&v,bias,K,nb);
        }else{
            frost_amphead_clip2b(&u,&v,bias,K,nb);
        }
        zl+=lo_hz*(u-zl);lu=zl;ru=u-lu;zm+=hi_hz*(ru-zm);mu=zm;
        zl+=lo_hz*(v-zl);lv=zl;rv=v-lv;zm+=hi_hz*(rv-zm);mv=zm;
        u=(lu*low+mu*mid+(ru-mu)*high)*inv_den;
        v=(lv*low+mv*mid+(rv-mv)*high)*inv_den;
        c=power/(1.0f+sag*env);u*=c;v*=c;
        frost_amphead_clip2(&u,&v);u*=inv_power;v*=inv_power;
        zp+=pc*(u-zp);u+=(u-zp)*presence;zb+=bc*(u-zb);u+=bass_mix*zb;a0+=aa*(u-a0);a1+=aa*(a0-a1);w=a1;
        zp+=pc*(v-zp);v+=(v-zp)*presence;zb+=bc*(v-zb);v+=bass_mix*zb;a0+=aa*(v-a0);a1+=aa*(a0-a1);w+=a1;
        prev=in;w*=.5f;
        c=frost_absf(w);env+=(c-env)*(c>env?attack:release);
        zd+=dcc*(w-zd);out[i]=(w-zd)*out_gain;
    }
    s->tight=zt;s->hp[0]=h0;s->hp[1]=h1;s->hp[2]=h2;s->miller[0]=m0;s->miller[1]=m1;s->miller[2]=m2;
    s->low=zl;s->mid=zm;s->presence=zp;s->bass=zb;s->aa[0]=a0;s->aa[1]=a1;s->dc=zd;s->envelope=env;s->previous=prev;
}
FROST_NOINLINE FROST_OVL(ampheads) FROST_AMPHEAD_OPT void frost_amphead_block(void *state,const float *x,float *out,unsigned n,const float *p,const float *p_start)
{
    FrostAmpHead *s=(FrostAmpHead *)state;(void)p_start;
    frost_amphead_run(s,x,out,n,p,s->voice>=4u);
}
/* The per-sample entry (knob ramps, CUT policy) is the block kernel with one
 * sample, so both paths produce identical output by construction. */
FROST_NOINLINE FROST_OVL(ampheads) float frost_amphead_sample(FrostAmpHead *s,float x,const float *p)
{float y;frost_amphead_block(s,&x,&y,1u,p,0);return y;}
#include "../../engine/overlay_far_off.h"

#ifdef FROST_OVERLAYS
FrostBlockFn frost_amphead_block_kernel=0;
#else
FrostBlockFn frost_amphead_block_kernel=frost_amphead_block;
#endif
