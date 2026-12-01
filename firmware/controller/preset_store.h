#ifndef FROST_PRESET_STORE_H
#define FROST_PRESET_STORE_H
/* Stage 2 storage (docs/Build%20Firmware.md): one-sector GROUP files in controller
 * flash area A, each an array of fixed-size slots, rewritten copy-on-write
 * (new copy into a free sector, header last, read back, then the old sector
 * erased: a power cut leaves the old or the new file).
 *   presets: firmware FPST, six slots: files pst-0..pst-3, 15 x 264-byte records (60);
 *            more slots (9-slot work): files psn-0..psn-5, 11 x (40+36N)-byte records (60)
 *   AMP models: firmware FFCM, files amp-0..amp-6, 10 x 400-byte records (64)
 * Main-loop code only (an erase holds this processor up to a few hundred ms;
 * the DSP keeps playing). Never called from audio paths. */
#include "fcm_files.h"
#include "engine/control_catalog.h"
#include "firmware/protocol/preset_wire.h"
#include "firmware/protocol/ir_wire.h"
#define FROST_PST_FIRM 0x54535046u            /* "FPST" */
#define FROST_PRESETS 60u
#define FROST_PST_NAME 16u
/* Record version 1 (six slots, 264 bytes): 'FP' 1 0 | name[16] | pre @20 | order[6] @21 |
 * CTL mask @27 | 0 @28..31 | six 36-byte slots @32 | IR refs u16[2] @248 | 0 | CRC32 @260.
 * Version 2 (N > 6 slots, 40+36N bytes): 'FP' 2 N | name[16] | pre @20 | order[N] @21 |
 * CTL mask u16 @30 | N 36-byte slots @32 | IR refs u16[2] @32+36N | CRC32 last. */
#define FROST_PST_V1_BYTES 264u
#define FROST_PST_V1_SLOTS 15u
#define FROST_PST_V1_FILES 4u
#if FROST_SLOT_COUNT>6u
#define FROST_PST_VERSION 2u
#define FROST_PST_BYTES (40u+36u*FROST_SLOT_COUNT)
#define FROST_PST_SLOTS (FROST_GROUP_DATA/FROST_PST_BYTES)
#define FROST_PST_LETTER 'n'
#define FROST_IR_SLOTS 42u                    /* ir-00..ir-13 (user decision 2026-12-01) */
#else
#define FROST_PST_VERSION 1u
#define FROST_PST_BYTES FROST_PST_V1_BYTES
#define FROST_PST_SLOTS FROST_PST_V1_SLOTS
#define FROST_PST_LETTER 't'
#define FROST_IR_SLOTS 63u
#endif
#define FROST_PST_FILES ((FROST_PRESETS+FROST_PST_SLOTS-1u)/FROST_PST_SLOTS)
/* Record fields by version (rec may be RAM or flash bytes). */
static unsigned store_rec_slots(const volatile uint8_t *rec){return rec[2]==2u?rec[3]:6u;}
static unsigned store_rec_refs(const volatile uint8_t *rec){return rec[2]==2u?32u+36u*rec[3]:248u;}
static unsigned store_rec_ctl(const volatile uint8_t *rec){return rec[2]==2u?(unsigned)(rec[30]|rec[31]<<8):rec[27];}
static void store_rec_set_ctl(uint8_t *rec,unsigned mask)
{if(FROST_PST_VERSION==2u){rec[30]=(uint8_t)mask;rec[31]=(uint8_t)(mask>>8);}else rec[27]=(uint8_t)(mask&63u);}
#define FROST_AMP_SLOTS 10u
#define FROST_AMP_FILES 7u
#define FROST_GROUP_DATA (FROST_FILES_SECTOR-FROST_FILE_HEADER)   /* 4032 */
typedef char FrostPresetRecordFits[(FROST_PST_SLOTS*FROST_PST_BYTES<=FROST_GROUP_DATA && FROST_SLOT_COUNT<=9u)?1:-1];   /* order ends at 29, CTL at 30 */
#define FROST_STORE_GUARD_MS 2000u            /* no pedal write this soon after a USB flash write */
static uint8_t store_buf[FROST_GROUP_DATA] __attribute__((aligned(4)));

static void store_group_name(char out[8],char a,char b,char c,unsigned g)
{out[0]=a;out[1]=b;out[2]=c;out[3]='-';out[4]=(char)('0'+g);out[5]=0;out[6]=out[7]=0;}
/* Data address of the newest intact group file, 0 if none. */
static uint32_t store_group(uint32_t firm,const char *name,unsigned bytes)
{
    uint32_t a=files_find(firm,name);
    if(!a || files_word(a+12)!=bytes || files_crc(a+FROST_FILE_HEADER,bytes)!=files_word(a+16))return 0;
    return a+FROST_FILE_HEADER;
}
static uint32_t store_crc_ram(const uint8_t *b,unsigned n)
{uint32_t c=0xffffffffu;unsigned k;while(n--){c^=*b++;for(k=0;k<8u;++k)c=(c>>1)^(0xedb88320u&(0u-(c&1u)));}return ~c;}
static int store_sector_blank(unsigned s)
{uint32_t a=FROST_FILES_BASE+s*FROST_FILES_SECTOR,i;for(i=0;i<FROST_FILES_SECTOR;i+=4)if(files_word(a+i)!=0xffffffffu)return 0;return 1;}
/* Write store_buf[0..bytes) as the new copy of firm/name. 1 = done. */
static int store_write_group(uint32_t firm,const char *name,unsigned bytes)
{
    static uint32_t page[16];
    uint32_t old=files_find(firm,name),seq=0,a,h;unsigned s,t,i,free_s=FROST_FILES_SECTORS;uint8_t covered[FROST_FILES_SECTORS];
    for(s=0;s<FROST_FILES_SECTORS;++s)covered[s]=0;
    for(s=0;s<FROST_FILES_SECTORS;++s)if((h=files_header(s))){
        unsigned n=files_word(h+20)&0xffffu;if(files_word(h+4)>seq)seq=files_word(h+4);
        for(t=s;t<s+n && t<FROST_FILES_SECTORS;++t)covered[t]=1;
    }
    for(s=0;s<FROST_FILES_SECTORS && free_s==FROST_FILES_SECTORS;++s)if(!covered[s])free_s=s;
    if(free_s==FROST_FILES_SECTORS)return 0;
    a=FROST_FILES_BASE+free_s*FROST_FILES_SECTOR;
    if(!store_sector_blank(free_s) && frost_flash_erase(a))return 0;
    if(frost_flash_program(a+FROST_FILE_HEADER,(const uint32_t *)(const void *)store_buf,(bytes+3u)&~3u))return 0;
    for(i=0;i<bytes;++i)if(FROST_FILE_AT(a+FROST_FILE_HEADER)[i]!=store_buf[i])return 0;
    {   /* header last (OpenGP5 0.5 GP5F) */
        uint8_t *hb=(uint8_t *)(void *)page;uint32_t crc;
        for(i=0;i<64u;++i)hb[i]=i<60u?0:0xff;
        frost_wire_put32(hb,FROST_FILE_MAGIC);frost_wire_put32(hb+4,seq+1u);frost_wire_put32(hb+8,firm);frost_wire_put32(hb+12,bytes);
        frost_wire_put32(hb+16,store_crc_ram(store_buf,bytes));hb[20]=1;hb[21]=0;
        for(i=0;i<31u && name[i];++i)hb[24+i]=(uint8_t)name[i];
        crc=store_crc_ram(hb,56);frost_wire_put32(hb+56,crc);
        if(frost_flash_program(a,page,60))return 0;
    }
    if(files_header(free_s)!=a)return 0;
    /* then forget EVERY older copy (a power cut after a header but before an
     * erase can leave two; erasing only the newest would leak a sector) */
    (void)old;
    for(s=0;s<FROST_FILES_SECTORS;++s)if(s!=free_s && (h=files_header(s)) && files_word(h+8)==firm && files_name_is(h,name))(void)frost_flash_erase(h);
    gp5_uart0_rx_err_clear();gp5_uart0_rx_int_clear();++files_epoch;
    return 1;
}
/* ---- presets ---- */
/* Flash address of preset i's record (own magic/version/CRC checked), 0 if empty. */
static uint32_t store_preset(unsigned i)
{
    char name[8];uint32_t d,r;
    if(i>=FROST_PRESETS)return 0;
    store_group_name(name,'p','s',FROST_PST_LETTER,i/FROST_PST_SLOTS);
    if(!(d=store_group(FROST_PST_FIRM,name,FROST_PST_SLOTS*FROST_PST_BYTES)))return 0;
    r=d+(i%FROST_PST_SLOTS)*FROST_PST_BYTES;
    if((files_word(r)&0xffffu)!=0x5046u || FROST_FILE_AT(r)[2]!=FROST_PST_VERSION)return 0;
    if(FROST_PST_VERSION==2u && FROST_FILE_AT(r)[3]!=FROST_SLOT_COUNT)return 0;
    if(files_crc(r,FROST_PST_BYTES-4u)!=files_word(r+FROST_PST_BYTES-4u))return 0;
    return r;
}
static void store_preset_name(unsigned i,char out[17])
{
    uint32_t r=store_preset(i);unsigned k;
    if(!r){out[0]=0;return;}
    for(k=0;k<16u && FROST_FILE_AT(r+4)[k];++k)out[k]=(char)FROST_FILE_AT(r+4)[k];
    out[k]=0;
}
/* Record (either version) -> compact body (version 3). Unknown effect types
 * become EMPTY; missing parameters take the effect's defaults, values outside
 * the range its nearest limit (a range that shrank); extra stored
 * parameters are ignored; slots the record does not have are EMPTY (a six-slot
 * record in a nine-slot chain). Returns 1 if the record is usable. */
static int store_record_to_words(const uint8_t *rec,uint32_t *w)
{
    unsigned i,j,slots=store_rec_slots(rec);union {float f;uint32_t u;} v;
    for(i=0;i<FROST_PRESET_COMPACT_WORDS;++i)w[i]=0;
    w[0]=FROST_PRESET_VERSION_COMPACT;w[1]=44100;w[2]=rec[20]>FROST_SLOT_COUNT?FROST_SLOT_COUNT:rec[20];
    for(i=0;i<FROST_SLOT_COUNT;++i){
        static const uint8_t none[4]={FROST_EMPTY,0,0,0};
        const uint8_t *s=i<slots?rec+32+36*i:none;unsigned type=s[0];const FrostControlEffect *d=type==FROST_EMPTY?0:frost_control_find(type);
        if(type!=FROST_EMPTY && !d)type=FROST_EMPTY;
        w[FROST_PW_TYPES+i]=type;w[FROST_PW_ORDER+i]=i<slots && rec[21+i]<FROST_SLOT_COUNT?rec[21+i]:i;
        w[FROST_PW_ENABLED+i]=type==FROST_EMPTY?0:s[1]&1u;w[FROST_PW_BYPASS+i]=s[2]>1u?0:s[2];
        for(j=0;d && j<d->count && j<FROST_PARAMETERS;++j){
            v.u=j<s[3]?frost_wire_get32(s+4+4*j):0;
            if(j>=s[3] || v.f!=v.f)v.f=d->dsp[j].initial;   /* out of range: the nearest limit (800 ms DIGI saved before 750) */
            else if(v.f<d->dsp[j].minimum)v.f=d->dsp[j].minimum;else if(v.f>d->dsp[j].maximum)v.f=d->dsp[j].maximum;
            if(j<3)w[FROST_PW_PARAMS+3*i+j]=v.u;else w[FROST_PW_IR+5*i+(j-3)]=v.u;
        }
    }
    {   /* the order must be a permutation; otherwise fall back to slot order */
        unsigned m=0;for(i=0;i<FROST_SLOT_COUNT;++i)m|=1u<<w[FROST_PW_ORDER+i];
        if(m!=(1u<<FROST_SLOT_COUNT)-1u)for(i=0;i<FROST_SLOT_COUNT;++i)w[FROST_PW_ORDER+i]=i;
    }
    return 1;
}
/* Compact body -> record in rec (name and IR references given). */
static void store_words_to_record(const uint32_t *w,const char *name,const uint16_t *ir_refs,uint8_t *rec)
{
    unsigned i,j;
    for(i=0;i<FROST_PST_BYTES;++i)rec[i]=0;
    rec[0]=0x46;rec[1]=0x50;rec[2]=FROST_PST_VERSION;rec[3]=FROST_PST_VERSION==2u?FROST_SLOT_COUNT:0;
    for(i=0;i<16u && name[i];++i)rec[4+i]=(uint8_t)name[i];
    rec[20]=(uint8_t)w[2];for(i=0;i<FROST_SLOT_COUNT;++i)rec[21+i]=(uint8_t)w[FROST_PW_ORDER+i];
    for(i=0;i<FROST_SLOT_COUNT;++i){
        uint8_t *s=rec+32+36*i;unsigned type=w[FROST_PW_TYPES+i];const FrostControlEffect *d=type==FROST_EMPTY?0:frost_control_find(type);
        s[0]=(uint8_t)type;s[1]=(uint8_t)w[FROST_PW_ENABLED+i];s[2]=(uint8_t)w[FROST_PW_BYPASS+i];s[3]=(uint8_t)(d?d->count:0);
        for(j=0;d && j<d->count && j<FROST_PARAMETERS;++j)frost_wire_put32(s+4+4*j,j<3?w[FROST_PW_PARAMS+3*i+j]:w[FROST_PW_IR+5*i+(j-3)]);
    }
    for(i=0;i<2u;++i){rec[store_rec_refs(rec)+2*i]=(uint8_t)ir_refs[i];rec[store_rec_refs(rec)+1+2*i]=(uint8_t)(ir_refs[i]>>8);}
    frost_wire_put32(rec+FROST_PST_BYTES-4u,store_crc_ram(rec,FROST_PST_BYTES-4u));
}
#if FROST_SLOT_COUNT>6u
/* Any stored record (either version) -> a record in this firmware's format at dst,
 * keeping its name, IR references and CTL mask. 1 = done; 0 = unusable source. */
static uint32_t store_convert_words[FROST_PRESET_COMPACT_WORDS];
static int store_convert_record(const uint8_t *src,uint8_t *dst)
{
    char name[17];uint16_t refs[2];unsigned k,at=store_rec_refs(src),slots=store_rec_slots(src);
    if((src[0]|src[1]<<8)!=0x5046u || (src[2]!=1u && src[2]!=2u) || slots>FROST_SLOT_COUNT)return 0;
    if(!store_record_to_words(src,store_convert_words))return 0;
    for(k=0;k<16u && src[4+k];++k)name[k]=(char)src[4+k];name[k]=0;
    refs[0]=(uint16_t)(src[at]|src[at+1]<<8);refs[1]=(uint16_t)(src[at+2]|src[at+3]<<8);
    for(k=0;k<2u;++k)if(refs[k]!=0xffffu && refs[k]>=FROST_IR_SLOTS)refs[k]=0xffffu;   /* IR slot gone: built-in cab */
    store_words_to_record(store_convert_words,name,refs,dst);
    store_rec_set_ctl(dst,store_rec_ctl(src));
    frost_wire_put32(dst+FROST_PST_BYTES-4u,store_crc_ram(dst,FROST_PST_BYTES-4u));
    return 1;
}
/* One-time upgrade from six-slot storage (9-slot work), one step per call, before any preset
 * is loaded: 1) erase IR groups past FROST_IR_SLOTS (ir-14..ir-20: the user chose 42 IR slots),
 * which frees the sectors; 2) rebuild psn-0..psn-5 from the six-slot pst-0..pst-3 records
 * (slots 7..9 EMPTY); 3) erase pst-0..pst-3. A power cut leaves the old files in place and the
 * next boot simply redoes 2) and 3). Returns 1 while working, 0 when there is nothing to do. */
static unsigned store_migrate_done,store_migrate_group;
static uint8_t store_migrate_old[FROST_PST_V1_BYTES];
static uint32_t store_legacy_preset(unsigned i)
{
    char name[8];uint32_t d,r;
    store_group_name(name,'p','s','t',i/FROST_PST_V1_SLOTS);
    if(!(d=store_group(FROST_PST_FIRM,name,FROST_PST_V1_SLOTS*FROST_PST_V1_BYTES)))return 0;
    r=d+(i%FROST_PST_V1_SLOTS)*FROST_PST_V1_BYTES;
    if((files_word(r)&0xffffu)!=0x5046u || FROST_FILE_AT(r)[2]!=1u)return 0;
    if(files_crc(r,FROST_PST_V1_BYTES-4u)!=files_word(r+FROST_PST_V1_BYTES-4u))return 0;
    return r;
}
static int store_migrate_erase(uint32_t firm,const char *name)
{
    uint32_t a=files_find(firm,name);
    if(!a)return 0;
    if(frost_flash_erase(a)){store_migrate_done=1;return 0;}   /* cannot erase: leave storage as it is */
    gp5_uart0_rx_err_clear();gp5_uart0_rx_int_clear();++files_epoch;return 1;
}
static int store_migrate_tick(uint32_t now)
{
    char name[8];unsigned g,k,i,old=0;
    if(store_migrate_done)return 0;
    if(files_host_written && (uint32_t)(now-files_host_write_ms)<FROST_STORE_GUARD_MS)return 1;
    for(g=FROST_IR_SLOTS/3u;g<21u;++g){
        name[0]='i';name[1]='r';name[2]='-';name[3]=(char)('0'+g/10u);name[4]=(char)('0'+g%10u);name[5]=name[6]=name[7]=0;
        if(store_migrate_erase(FROST_IR_FIRM,name))return 1;
    }
    for(g=0;g<FROST_PST_V1_FILES;++g){store_group_name(name,'p','s','t',g);if(files_find(FROST_PST_FIRM,name))old=1;}
    if(!old){store_migrate_done=1;return 0;}
    /* A finished upgrade leaves every psn file. Old files beside a complete set (written later by
     * a six-slot tool) are not converted again over the presets: they are only removed. */
    if(!store_migrate_group){
        unsigned all=1;for(g=0;g<FROST_PST_FILES;++g){store_group_name(name,'p','s',FROST_PST_LETTER,g);if(!files_find(FROST_PST_FIRM,name))all=0;}
        if(all)store_migrate_group=FROST_PST_FILES;
    }
    if(store_migrate_group<FROST_PST_FILES){
        g=store_migrate_group;
        for(k=0;k<FROST_PST_SLOTS*FROST_PST_BYTES;++k)store_buf[k]=0;
        for(i=g*FROST_PST_SLOTS;i<FROST_PRESETS && i<(g+1u)*FROST_PST_SLOTS;++i){
            uint32_t r=store_legacy_preset(i);
            if(!r)continue;
            for(k=0;k<FROST_PST_V1_BYTES;++k)store_migrate_old[k]=FROST_FILE_AT(r)[k];
            (void)store_convert_record(store_migrate_old,store_buf+(i%FROST_PST_SLOTS)*FROST_PST_BYTES);
        }
        store_group_name(name,'p','s',FROST_PST_LETTER,g);
        if(!store_write_group(FROST_PST_FIRM,name,FROST_PST_SLOTS*FROST_PST_BYTES)){store_migrate_done=1;return 0;}
        ++store_migrate_group;return 1;
    }
    for(g=0;g<FROST_PST_V1_FILES;++g){store_group_name(name,'p','s','t',g);if(store_migrate_erase(FROST_PST_FIRM,name))return 1;}
    store_migrate_done=1;return 0;
}
#endif
/* Save compact words as preset i. Keeps the stored name (or "PRESET NN") and
 * IR references. 1 = written; 0 = refused/failed (old copy intact). */
static uint16_t store_ir_refs[2]={0xffffu,0xffffu};
/* 32p: a name for the next save (website 7E 20); empty keeps the slot's name. */
static char store_save_label[17];
/* CTL participation by stable slot ID (record byte 27, or u16 at 30 in version 2); older records = 0. */
static unsigned store_ctl_mask;
static int store_save_preset(unsigned i,const uint32_t *w,uint32_t now)
{
    char name[8],label[17];uint16_t refs[2]={0xffffu,0xffffu};uint32_t d;unsigned k;
    if(i>=FROST_PRESETS || w[0]!=FROST_PRESET_VERSION_COMPACT)return 0;
    if(files_host_written && (uint32_t)(now-files_host_write_ms)<FROST_STORE_GUARD_MS)return 0;
    if(store_save_label[0]){for(k=0;k<17u;++k)label[k]=store_save_label[k];store_save_label[0]=0;}
    else store_preset_name(i,label);
    if(!label[0]){const char *p="PRESET ";for(k=0;p[k];++k)label[k]=p[k];label[k++]=(char)('0'+(i+1)/10);label[k++]=(char)('0'+(i+1)%10);label[k]=0;}
    refs[0]=store_ir_refs[0];refs[1]=store_ir_refs[1];
    store_group_name(name,'p','s',FROST_PST_LETTER,i/FROST_PST_SLOTS);
    d=store_group(FROST_PST_FIRM,name,FROST_PST_SLOTS*FROST_PST_BYTES);
    for(k=0;k<FROST_PST_SLOTS*FROST_PST_BYTES;++k)store_buf[k]=d?FROST_FILE_AT(d)[k]:0;
    store_words_to_record(w,label,refs,store_buf+(i%FROST_PST_SLOTS)*FROST_PST_BYTES);
    {uint8_t *rec=store_buf+(i%FROST_PST_SLOTS)*FROST_PST_BYTES;
     store_rec_set_ctl(rec,store_ctl_mask);
     frost_wire_put32(rec+FROST_PST_BYTES-4u,store_crc_ram(rec,FROST_PST_BYTES-4u));}
    return store_write_group(FROST_PST_FIRM,name,FROST_PST_SLOTS*FROST_PST_BYTES);
}
/* ---- AMP models in group files (legacy single files still read) ---- */
static uint32_t store_amp_record(unsigned index,uint32_t *crc)
{
    char name[8];uint32_t d,r;
    if(index>=FROST_FCM_MODELS)return 0;
    store_group_name(name,'a','m','p',index/FROST_AMP_SLOTS);
    if((d=store_group(FROST_FCM_FIRM,name,FROST_AMP_SLOTS*FROST_FCM_RECORD_BYTES))){
        r=d+(index%FROST_AMP_SLOTS)*FROST_FCM_RECORD_BYTES;
        if(files_crc(r,FROST_FCM_RECORD_BYTES-4u)==files_word(r+FROST_FCM_RECORD_BYTES-4u)){*crc=files_word(r+FROST_FCM_RECORD_BYTES-4u);return r;}
    }
    return fcm_file_record(index,crc);              /* before migration: amp-NN single files */
}
/* IR records in ir-00..ir-20; same group/record CRC fences as AMP. */
static uint32_t store_ir_record(unsigned index,uint32_t *crc)
{
    char name[8]={'i','r','-',0,0,0,0,0};uint32_t d,a;unsigned g=index/3u;
    if(index>=FROST_IR_SLOTS)return 0;
    name[3]=(char)('0'+g/10);name[4]=(char)('0'+g%10);
    if(!(d=store_group(FROST_IR_FIRM,name,3u*FROST_IR_RECORD_BYTES)))return 0;
    a=d+(index%3u)*FROST_IR_RECORD_BYTES;
    if(files_crc(a,1044)!=files_word(a+1044))return 0;
    *crc=files_word(a+1044);return a;
}
#endif
