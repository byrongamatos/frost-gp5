#ifndef FROST_DELAY_H
#define FROST_DELAY_H
#include <stdint.h>
#include <string.h>
/* One caller-owned mono ring, fixed 44.1 kHz. No bulk clear in reset.
 * Valid samples are tracked so stale/uninitialized storage is never read. */
#define FROST_DELAY_SAMPLES 22052u
/* 31b: the ring holds 16-bit words. The generic delay and DM-2 store IEEE
 * binary16 (full rate, 11-bit significand, relative error <= 2^-12, about
 * -72 dB, wet path only); DD-3, TAPE and PING store fixed-point int16.
 * Nine slots (2026-12-01): DD-3, TAPE and PING run their echo path at 22,050 Hz
 * (frost_dr_*), so 800 ms is 17,640 samples (plus the interpolation neighbour and
 * one spare). 88,220 -> 70,812 -> 66,716 -> 44,188 B.
 * One delay-class instance owns the object at a time. */
#define FROST_DELAY_PCM 17644u
/* Storage words (>= PCM and >= SAMPLES); the spare tail keeps the target's field offsets in
 * the encoding class of the original layout (boot-adjacent code size): position
 * sits at 0xAC90 = (0x2B << 10) + 0x90, like 0x11490 = (0x45 << 10) + 0x90 and 0x10490 before.
 * Any other count moves the boot region. */
#define FROST_DELAY_WORDS 22088u
#define FROST_DELAY_RESET_BASE 0xAC00u   /* offsetof(FrostDelay,position) - 0x90 (engine/effect.c delay_reset) */
/* Half-rate state of the int16 delays (in the shared ring, so instance sizes and the
 * chain layout stay as they are): phase, the two previous inputs, and the last three
 * half-rate echo samples of each output stream (a; b: PING's second stream). */
typedef struct { uint32_t phase; float x1,x2,a[3],b[3]; } FrostDelayRate;
typedef struct {
    union { uint16_t half[FROST_DELAY_SAMPLES]; int16_t pcm[FROST_DELAY_WORDS]; } line;
    unsigned position,valid;
    float distance;
    FrostDelayRate rate;
} FrostDelay;
/* One full-rate sample in: on odd phases returns 1 with the decimated input
 * u = 0.25 x[n-2] + 0.5 x[n-1] + 0.25 x[n] (one half-rate step to run). */
static inline __attribute__((always_inline)) unsigned frost_dr_in(FrostDelayRate *r,float x,float *u)
{unsigned odd=r->phase;if(odd)*u=0.25f*r->x2+0.5f*r->x1+0.25f*x;r->x2=r->x1;r->x1=x;r->phase=!odd;return odd;}
/* One full-rate output of a half-rate stream h (newest first): the half-band midpoint
 * (9 (h1 + h2) - (h3 + h0)) / 16 when a new sample h0 arrived (odd), else h2. The
 * resampling makes every echo 4 full-rate samples (0.09 ms) later than its time; the
 * spacing of the repeats stays exact (compensating in the ring would shorten the
 * feedback loop and make later repeats drift early). */
static inline __attribute__((always_inline)) float frost_dr_out(float *h,float h0,unsigned odd)
{float y;if(!odd)return h[1];y=0.0625f*(9.0f*(h[1]+h[0])-(h[2]+h0));h[2]=h[1];h[1]=h[0];h[0]=h0;return y;}
static inline __attribute__((always_inline)) void frost_dr_reset(FrostDelayRate *r){unsigned i;r->phase=0;r->x1=r->x2=0.0f;for(i=0;i<3;++i)r->a[i]=r->b[i]=0.0f;}
/* One-pole coefficient a at 44,100 Hz -> the same filter at 22,050 Hz (two steps). */
#define FROST_DR_POLE(a) (1.0f-(1.0f-(a))*(1.0f-(a)))
/* Float -> binary16, integer-only so host and pedal agree bit for bit.
 * Normal range: round to nearest even. Below 2^-14 (subnormal binary16) the
 * magnitude is truncated toward zero, so a feedback loop with gain < 1 always
 * decays to exact zero instead of holding a rounding limit cycle. Inputs are
 * finite and railed (|x| <= 16); no overflow/NaN handling is needed. */
uint16_t frost_half_store(float x);
float frost_half_load(uint16_t h);
/* 31h/31i: one inline body. The delay (LARGE) and the DM-2 overlay compile it
 * in; the out-of-line copies (frost_half_store/load) serve the tests. Same
 * integer/VCVTB code, same results. */
__attribute__((always_inline)) static inline uint16_t frost_half_store_inl(float x)
{
    uint32_t u,s,a;memcpy(&u,&x,4);s=(u>>16)&0x8000u;a=u&0x7fffffffu;
    if(a<0x38800000u){float m=x<0.0f?-x:x;return (uint16_t)(s|(uint32_t)(m*16777216.0f));}
#if defined(__arm__) && defined(__ARM_FP)
    /* Normal range: VCVTB is IEEE round-to-nearest-even, identical to the
     * integer form below (FZ only affects subnormals, handled above). */
    {float t;__asm__("vcvtb.f16.f32 %1,%2\n\tvmov %0,%1":"=r"(u),"=&t"(t):"t"(x));(void)s;return (uint16_t)u;}
#else
    return (uint16_t)(s|((a-0x38000000u+0xfffu+((a>>13)&1u))>>13));
#endif
}
__attribute__((always_inline)) static inline float frost_half_load_inl(uint16_t h)
{
    uint32_t s=(uint32_t)(h&0x8000u)<<16,e=h&0x7fffu,u;float r;
    if(e<0x400u){r=(float)e*(1.0f/16777216.0f);return s?-r:r;}
#if defined(__arm__) && defined(__ARM_FP)
    __asm__("vmov %0,%1\n\tvcvtb.f32.f16 %0,%0":"=&t"(r):"r"((uint32_t)h));(void)u;return r;
#else
    u=s|((e<<13)+0x38000000u);memcpy(&r,&u,4);return r;
#endif
}
void frost_delay_reset(FrostDelay *s);
/* Valid smoothed parameters: time[1,500] ms, feedback[0,.95], mix[0,1]. */
float frost_delay_sample(FrostDelay *s,float input,const float *parameters);
#endif
