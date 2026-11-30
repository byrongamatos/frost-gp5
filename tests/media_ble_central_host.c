/* Controller mode (BLE central) against stand-ins for the driver's exchange memory, registers and helpers:
 * the real media_ble_central.inc decides; what it writes and sends is read back. */
#include <stdint.h>
#include <string.h>
enum {BLE_OFF,BLE_ADVERTISING,BLE_CONNECTED,BLE_SCANNING,BLE_INITIATING};
static uint8_t em[0x1000];
static uint32_t regs[0x200/4];
#define EM16(off) (*(uint16_t *)(void *)(em+(off)))
#define EM8(off) em[off]
#define BLE 0u
#define R32(a) regs[(a)/4u]
#define CS(n) (0x0B6u+90u*(n))
#define CS_CONN CS(0)
#define CS_ADV CS(1)
#define C_CNTL 0x00u
#define C_FCNTOFF 0x02u
#define C_LINK 0x04u
#define C_SYNCL 0x06u
#define C_SYNCH 0x08u
#define C_CRC0 0x0Au
#define C_CRC1 0x0Cu
#define C_FILT 0x0Eu
#define C_HOP 0x10u
#define C_TXRX 0x12u
#define C_RXWIN 0x14u
#define C_TXDESC 0x16u
#define C_MINEVT 0x18u
#define C_MAXEVT 0x1Au
#define C_RXMAXB 0x22u
#define C_RXMAXT 0x24u
#define C_EVTCNT 0x4Au
#define C_PRIO 0x58u
#define TXD(n) (0x22Au+8u*(n))
#define TXBUF(n) (0x39Au+38u*(n))
#define TXPWR 19u
#define SLOT_MASK 0x07FFFFFFu
#define NDS32_SR_PFMC0 0
static uint32_t __nds32__mfsr(int r){(void)r;return 0x1234567u;}
static uint32_t now_slot,sched_slot,sched_cs,sched_calls,ended,end_reason,sets,midi_n,sent_n,mode_calls,last_mode;
static uint8_t our_addr[6]={1,2,3,4,5,0xC6},midi_bytes[32],sent[8][28],sent_len[8],map_set[5],cccd[2];
static uint16_t sent_cid[8];
static const uint8_t uuid_midi_svc[16]={0x00,0xC7,0xC4,0x4E,0xE3,0x6C,0x51,0xA7,0x33,0x4B,0xE8,0xED,0x5A,0x0E,0xB8,0x03};
static const uint8_t uuid_midi_chr[16]={0xF3,0x6B,0x10,0x9D,0x66,0xF2,0xA9,0xA1,0x12,0x41,0x68,0x38,0xDB,0xE5,0x72,0x77};
static struct {uint32_t state,events,late,synced,missed,connects,disconnects,first_synced,interval,midi_notify,rx_dup,att_rx,ll_rx;uint8_t last_reason;} ble;
static struct {uint32_t base;uint16_t fine,interval,latency,timeout,ppm,evt;uint32_t since_rx,since_sync,tw_us;
    uint8_t upd,map_upd,map[5],version_sent,got_rx,ever_rx,unmapped,hop;} cn;
static uint32_t clock_halfslots(void){return now_slot*2u;}
static uint32_t slot_now(void){return now_slot;}
static int32_t slot_diff(uint32_t a,uint32_t b){return (int32_t)((a-b)<<5)>>5;}
static int schedule(uint32_t slot,uint16_t cs){sched_slot=slot;sched_cs=cs;++sched_calls;return 0;}
static unsigned map_count(const uint8_t *m){unsigned i,c=0;for(i=0;i<37u;i++)if(m[i>>3]&(1u<<(i&7u)))c++;return c;}
static void set_map(const uint8_t *m){memcpy(map_set,m,5);++sets;}
static void skip_channel(void){}
static void tx_reset(void){}
static void conn_end(int reason){++ended;end_reason=(uint32_t)reason;ble.state=BLE_ADVERTISING;}
static uint16_t u16(const uint8_t *p){return (uint16_t)(p[0]|p[1]<<8);}
static void midi_in(const uint8_t *p,unsigned n){midi_n=n;memcpy(midi_bytes,p,n<sizeof midi_bytes?n:sizeof midi_bytes);}
static void keep(unsigned cid,const uint8_t *d,unsigned len){unsigned i=sent_n<8u?sent_n:7u;sent_cid[i]=(uint16_t)cid;sent_len[i]=(uint8_t)len;memcpy(sent[i],d,len<28u?len:28u);++sent_n;}
static void l2cap_send(uint16_t cid,const uint8_t *d,uint8_t len){keep(cid,d,len);}
static void send(uint8_t llid,const uint8_t *d,uint8_t len){keep(0x100u|llid,d,len);}
void gp5_bt_set_enabled(int on);
#define FROST_BLE_CENTRAL_DECLARATIONS
#include "firmware/controller/media_ble_central.inc"
#undef FROST_BLE_CENTRAL_DECLARATIONS
#include "firmware/controller/media_ble_central.inc"
void gp5_bt_set_enabled(int on){++mode_calls;last_mode=(uint32_t)on;frost_ble_mode=(unsigned)on;}
#ifdef _WIN32
#define API __declspec(dllexport)
#else
#define API __attribute__((visibility("default")))
#endif
API void reset(void)
{
    memset(em,0,sizeof em);memset(regs,0,sizeof regs);memset(&ble,0,sizeof ble);memset(&cn,0,sizeof cn);memset(&cen,0,sizeof cen);
    now_slot=1000;sched_calls=ended=sets=midi_n=sent_n=mode_calls=0;frost_ble_mode=FROST_BLE_CONTROLLER;
}
API int aa_ok(uint32_t aa){return cen_aa_ok(aa);}
API int name_is(const uint8_t *d,unsigned n){return cen_name_is(d,n);}
API void start(void){ble.state=BLE_ADVERTISING;cen_schedule(now_slot);}
API void advert(const uint8_t *p,unsigned len,unsigned header){cen_adv_rx(p,len,(uint16_t)header);}
API void event_end(void){cen_event_end(sched_slot);}
API void request_sent(unsigned slot,unsigned fine_counter,unsigned offset)
{
    EM16(TXD(0))|=0x8000u;R32(BLE+0x1C)=slot;R32(BLE+0x20)=fine_counter;EM16(CS_ADV+0x3Eu)=(uint16_t)offset;now_slot=slot;
    cen_event_end(sched_slot);
}
API void link_event(int ran,int answered){now_slot=cn.base;cn.got_rx=(uint8_t)answered;if(answered)cn.ever_rx=1;cen_after_event(ran);}
API void att_in(const uint8_t *p,unsigned len){cen_att(p,len);}
API int l2cap_in(unsigned cid,const uint8_t *p,unsigned len){return cen_l2cap(cid,p,len);}
API int ll_in(const uint8_t *p,unsigned len){return cen_ll(p,len);}
API void em_bytes(unsigned off,uint8_t *out,unsigned n){memcpy(out,em+off,n);}
API void security(uint8_t *out){out[0]=cen.smp;out[1]=cen.enc;out[2]=cen.smp_reason;out[3]=cen.bond;out[4]=cen.with_bond;memcpy(out+5,cen.key,16);}
API void core_error(void){cen.fault=1;cen_recover();}
API unsigned em16(unsigned off){return EM16(off);}
API unsigned em8(unsigned off){return EM8(off);}
API unsigned sent_count(void){return sent_n;}
API unsigned sent_at(unsigned i,uint8_t *out){memcpy(out,sent[i],sent_len[i]);return (unsigned)sent_cid[i]<<8|sent_len[i];}
API void clear_sent(void){sent_n=0;}
API unsigned midi(uint8_t *out){memcpy(out,midi_bytes,midi_n<sizeof midi_bytes?midi_n:sizeof midi_bytes);return midi_n;}
API void set_known(const uint8_t *addr){memcpy(cen.peer,addr,6);cen.known=1;}
API unsigned status(uint8_t *out){uint8_t q[2]={0x7e,0x23};return frost_ble_host(q,2,out,64);}
API unsigned status_mode(unsigned mode,uint8_t *out){uint8_t q[3]={0x7e,0x23,(uint8_t)mode};return frost_ble_host(q,3,out,64);}
API unsigned get(unsigned i)
{
    uint32_t v[]={ble.state,cen.have,cen.role,cen.att,sched_slot,sched_cs,sched_calls,cn.base,cn.fine,cn.interval,
        cn.timeout,cn.hop,ended,end_reason,cen.known,cen.map_valid,cen.map_pending,cen.map_instant,sets,cn.evt,
        ble.connects,cen.links,cen.notifications,mode_calls,last_mode,cen.recoveries,cen.midi_handle,cen.cccd_handle,
        ble.synced,ble.missed,cen.target_seen,cen.adv_seen,map_count(cn.map),cen.fails};
    return i<sizeof(v)/sizeof(v[0])?v[i]:0;
}
API void map_bytes(uint8_t *out){memcpy(out,cn.map,5);}
