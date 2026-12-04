/* BLE central role for a MIDI controller that is itself only a peripheral (M-VAVE Chocolate, "FootCtrl").
 * Included twice by the media BLE driver (tools/media_compat.py): once with FROST_BLE_CENTRAL_DECLARATIONS
 * before the event code, once for the bodies before ble_poll. Controller mode replaces advertising: scan for
 * the controller's name, send CONNECT_REQ, run the connection as the central, subscribe to its BLE-MIDI
 * characteristic and pass its notifications to the MIDI path a phone's writes use (midi_in).
 * Control structure 1 (advertising in peripheral mode) scans and initiates; control structure 0 is the link.
 * The format codes and the initiator's fields are the RivieraWaves BLE core's (its public register headers);
 * the timing was measured on a GP-5 with an original Chocolate (30/11). docs/Midi%20Command.md. */
#ifdef FROST_BLE_CENTRAL_DECLARATIONS

#include "ble_aes.h"
enum { FROST_BLE_OFF, FROST_BLE_PERIPHERAL, FROST_BLE_CONTROLLER };
enum { SMP_IDLE, SMP_WAIT_RSP, SMP_WAIT_CONFIRM, SMP_WAIT_RANDOM, SMP_WAIT_ENC, SMP_WAIT_KEYS, SMP_DONE, SMP_FAILED };
enum { ENC_OFF, ENC_WAIT_RSP, ENC_WAIT_START, ENC_WAIT_START_RSP, ENC_ON };
enum { CEN_ATT_IDLE, CEN_ATT_SERVICE, CEN_ATT_CHAR, CEN_ATT_DESC, CEN_ATT_ENABLE, CEN_ATT_READY, CEN_ATT_FAILED };
#define CEN_SCAN_WIN 16u                 /* slots the receiver is open in a scanning or initiating event (10 ms) */
#define CEN_SCAN_PERIOD 24u              /* slots from one such event to the next: 5 ms between them. With 2.5 ms the
                                          * next one was sometimes armed too late for the core, which then stops
                                          * for good (BLE + 0x60 bit 6, about once a minute) */
#define CEN_INTERVAL 12u                 /* connection interval, 1.25 ms units: 15 ms (BLE-MIDI asks for 15 or less) */
#define CEN_WINSIZE 8u                   /* transmit window, 1.25 ms units: the longest allowed */
#define CEN_TIMEOUT 200u                 /* supervision time-out, 10 ms units */
#define CEN_AIM_US 1250u                 /* the first event, this far into the transmit window */
#define CEN_ATT_EVENTS 1300u             /* events a controller has to pair and answer the discovery in (20 s) */
#define CEN_SEC_WAIT 60u                 /* events to wait for a security request before the discovery (0.9 s) */
#define CEN_MAP_WINDOW (37u * 16u)       /* events between looks at the channels: each used about 16 times */
#define CEN_MAP_MIN 20u                  /* channels always kept */

static unsigned frost_ble_mode;          /* FROST_BLE_* */
static struct {
    uint8_t role;                        /* 1 while the connection is ours as the central */
    uint8_t have;                        /* a controller was heard: peer, peer_type */
    uint8_t known;                       /* peer linked before: scan passively, for its address */
    uint8_t peer[6], peer_type;
    uint8_t att;                         /* CEN_ATT_* */
    uint8_t fault;                       /* the core reported an error: restart it from the main loop */
    uint8_t fails;                       /* connections in a row that never got going */
    uint16_t svc_start, svc_end, midi_handle, cccd_handle;
    uint16_t init_events;                /* initiating events since the controller was heard */
    uint8_t ch_n[37], ch_ok[37];         /* this window: events on each channel, and those answered */
    uint16_t ch_events;
    uint8_t map[5], map_valid;           /* the channel map learned: the next connection starts with it */
    uint8_t new_map[5], map_pending; uint16_t map_instant;
    uint32_t adv_seen, target_seen, req_sent, links, notifications;
    /* security (LE legacy pairing, Just Works; the controller's long-term key kept for its reconnections) */
    uint8_t smp, enc, smp_reason, sec_req, with_bond, mic_err;
    uint8_t preq[7], pres[7], mrand[16], sconfirm[16], key[16], skd[16], iv[8];
    uint8_t bond, bond_peer[6], bond_ltk[16], bond_rand[8]; uint16_t bond_ediv;
    uint8_t sk[16], sw_tx, sw_rx, tx_dir, rx_dir; uint32_t tx_ctr, rx_ctr;
    uint8_t upd; uint16_t upd_instant, upd_interval, upd_timeout;   /* a connection update we sent, waiting for its instant */   /* the link's cipher, done here (AES-CCM) */
    uint16_t dbg_cfg[8]; uint8_t dbg_enc_max, dbg_cs[16]; uint16_t dbg_stat[8];
    uint8_t dbg_ring[16][8]; uint16_t dbg_ring_n;
    uint16_t dbg_all_next, dbg_cl[14]; uint8_t dbg_cl_n, dbg_cl_i, dbg_all, dbg_cccds, dbg_nh_n; uint16_t dbg_nh[6]; uint16_t dbg_nh_cnt[6]; uint8_t dbg_nlast[12];
    uint32_t dbg_notify_other, dbg_att_other; uint8_t dbg_last_att[8], dbg_last_ll[4], dbg_last_notify[8], dbg_sig;
    uint16_t errors, recoveries;         /* the core's error types seen (BLE + 0x60), restarts after one */
    uint32_t rng;
} cen;

static void cen_schedule(uint32_t after);
static void cen_adv_rx(const uint8_t *p, unsigned len, uint16_t ph);
static void cen_event_end(uint32_t fin);
static void cen_after_event(int ran);
static void cen_att(const uint8_t *p, unsigned len);
static void cen_recover(void);
static int cen_l2cap(unsigned cid, const uint8_t *p, unsigned len);
static int cen_ll(const uint8_t *p, unsigned len);
static int cen_rx_decrypt(uint8_t *b, unsigned *len, uint16_t ph);

#else

#define CS_SCAN CS_ADV
#define TXD_REQ 0u                       /* TX descriptor 0: SCAN_REQ or CONNECT_REQ */
#define C_PEER 0x26u                     /* initiating: the advertiser to answer (3 words), then its address type */
#define C_PEER_TYPE 0x2Cu
#define C_WINOFF 0x18u                   /* initiating: where the transmit window starts, 1.25 ms units after the event's start */
#define C_TXWINOFF 0x3Eu                 /* the window offset the core put in the CONNECT_REQ it sent */

static uint32_t cen_rand(void)
{
    uint32_t x = cen.rng;
    if (!x) x = 0x9E3779B9u ^ __nds32__mfsr(NDS32_SR_PFMC0) ^ (clock_halfslots() << 7) ^
                ((uint32_t)our_addr[0] << 24 | (uint32_t)our_addr[1] << 16 | (uint32_t)our_addr[2] << 8 | our_addr[3]);
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    cen.rng = x ? x : 1u;
    return cen.rng;
}

/* Bluetooth Core, Vol 6 Part B 2.1.2: what an access address must satisfy */
static int cen_aa_ok(uint32_t aa)
{
    uint32_t d = aa ^ 0x8E89BED6u;
    unsigned i, run = 1, trans = 0, top = 0;
    if (!(d & (d - 1u))) return 0;                              /* the advertising one, or one bit from it */
    if ((aa & 0xFFu) == ((aa >> 8) & 0xFFu) && (aa & 0xFFFFu) == (aa >> 16)) return 0;   /* four equal octets */
    for (i = 1; i < 32u; i++) {
        if (((aa >> i) & 1u) == ((aa >> (i - 1u)) & 1u)) { if (++run > 6u) return 0; }
        else { run = 1; trans++; if (i >= 27u) top++; }
    }
    return trans <= 24u && top >= 2u;
}

static void cen_scan_setup(unsigned format)
{
    unsigned i;
    EM16(CS_SCAN + C_CNTL) = (uint16_t)(0xF000u | format);
    EM16(CS_SCAN + C_LINK) = (uint16_t)(1u | 2u << 12);
    EM16(CS_SCAN + C_SYNCL) = 0xBED6; EM16(CS_SCAN + C_SYNCH) = 0x8E89;
    EM16(CS_SCAN + C_CRC0) = 0x5555; EM16(CS_SCAN + C_CRC1) = 0x0055;
    EM16(CS_SCAN + C_FILT) = 0;
    EM16(CS_SCAN + C_HOP) = 0x8027;                             /* the core takes the three channels in turn */
    EM16(CS_SCAN + C_TXRX) = cen.dbg_cfg[1] ? (uint16_t)(cen.dbg_cfg[1] & 0x1Fu) : TXPWR;   /* DEBUG: power index (19 = 0 dBm, 23 = +8 dBm) */
    EM16(CS_SCAN + C_RXWIN) = (uint16_t)(0x8000u | CEN_SCAN_WIN);
    EM16(CS_SCAN + C_TXDESC) = 0;
    EM16(CS_SCAN + C_MINEVT) = 0;
    EM16(CS_SCAN + C_MAXEVT) = CEN_SCAN_WIN;
    EM16(CS_SCAN + C_RXMAXB) = 0; EM16(CS_SCAN + C_RXMAXT) = 0;
    for (i = C_PEER; i <= C_PEER_TYPE; i += 2u) EM16(CS_SCAN + i) = 0;
    for (i = 0x4Eu; i <= 0x56u; i += 2u) EM16(CS_SCAN + i) = 0;
    EM16(CS_SCAN + C_PRIO) = 8;
}

/* Scanning: actively (format 9) until a controller linked once, because the Chocolate's name is in its scan
 * response; passively (8) for a known one, so a pedal waiting for its controller questions nobody. */
static void cen_scan_start(void)
{
    cen_scan_setup(cen.known ? 0x08u : 0x09u);
    if (!cen.known) {                                           /* SCAN_REQ: the core fills in both addresses */
        EM16(TXD(TXD_REQ) + 2) = (uint16_t)(3u | 1u << 6 | 12u << 8);
        EM16(TXD(TXD_REQ) + 4) = (uint16_t)TXBUF(TXD_REQ);
        EM16(TXD(TXD_REQ) + 6) = 0;
        EM16(TXD(TXD_REQ)) = (uint16_t)TXD(TXD_REQ);            /* used again every time */
        EM16(CS_SCAN + C_TXDESC) = (uint16_t)TXD(TXD_REQ);
    }
    cen.have = 0; cen.init_events = 0;
    ble.state = BLE_SCANNING;
}

/* Initiating (format 15): the core answers the controller's next ADV_IND with our CONNECT_REQ. It writes the
 * window offset itself, so that the transmit window opens C_WINOFF x 1.25 ms after the event's start (it rounds
 * up to the next 1.25 ms after the request), and reports the offset in C_TXWINOFF. */
static void cen_init_start(void)
{
    unsigned i, hop;
    uint32_t aa = 0, crc;
    uint16_t b = (uint16_t)TXBUF(TXD_REQ);
    for (i = 0; i < 64u && !cen_aa_ok(aa = cen_rand()); i++) { }
    if (i == 64u) aa = 0x50654A3Bu;
    crc = cen_rand() & 0xFFFFFFu; hop = 5u + cen_rand() % 12u;
    if (!cen.map_valid) { for (i = 0; i < 4u; i++) cen.map[i] = 0xFF; cen.map[4] = 0x1F; }   /* all 37 data channels */
    cen_scan_setup(0x0Fu);
    EM16(CS_SCAN + C_PEER) = (uint16_t)(cen.peer[0] | cen.peer[1] << 8);
    EM16(CS_SCAN + C_PEER + 2u) = (uint16_t)(cen.peer[2] | cen.peer[3] << 8);
    EM16(CS_SCAN + C_PEER + 4u) = (uint16_t)(cen.peer[4] | cen.peer[5] << 8);
    EM16(CS_SCAN + C_PEER_TYPE) = cen.peer_type;
    EM16(CS_SCAN + C_WINOFF) = CEN_INTERVAL - 2u;
    /* LLData: access address, CRC init, window size and offset, interval, latency, time-out, channel map, hop */
    EM8(b + 0) = (uint8_t)aa; EM8(b + 1) = (uint8_t)(aa >> 8); EM8(b + 2) = (uint8_t)(aa >> 16); EM8(b + 3) = (uint8_t)(aa >> 24);
    EM8(b + 4) = (uint8_t)crc; EM8(b + 5) = (uint8_t)(crc >> 8); EM8(b + 6) = (uint8_t)(crc >> 16);
    EM8(b + 7) = CEN_WINSIZE;
    EM8(b + 8) = 0; EM8(b + 9) = 0;
    EM8(b + 10) = CEN_INTERVAL; EM8(b + 11) = 0;
    EM8(b + 12) = 0; EM8(b + 13) = 0;
    EM8(b + 14) = (uint8_t)CEN_TIMEOUT; EM8(b + 15) = (uint8_t)(CEN_TIMEOUT >> 8);
    for (i = 0; i < 5u; i++) EM8(b + 16u + i) = cen.map[i];
    EM8(b + 21) = (uint8_t)hop;                                 /* sleep clock accuracy 0: 251..500 ppm */
    EM16(TXD(TXD_REQ) + 2) = (uint16_t)(5u | 1u << 6 | (cen.peer_type & 1u) << 7 | 34u << 8);
    EM16(TXD(TXD_REQ) + 4) = b;
    EM16(TXD(TXD_REQ) + 6) = 0;
    EM16(TXD(TXD_REQ)) = 0;                                     /* not sent yet, nothing after it */
    EM16(CS_SCAN + C_TXDESC) = (uint16_t)TXD(TXD_REQ);
    /* the connection's control structure, ready for the first event */
    EM16(CS_CONN + C_CNTL) = 2;                                 /* format: central */
    EM16(CS_CONN + C_HOP) = (uint16_t)(0x8000u | hop << 8);
    EM16(CS_CONN + C_SYNCL) = (uint16_t)aa; EM16(CS_CONN + C_SYNCH) = (uint16_t)(aa >> 16);
    EM16(CS_CONN + C_CRC0) = (uint16_t)crc; EM16(CS_CONN + C_CRC1) = (uint16_t)(crc >> 16);
    EM16(CS_CONN + C_TXRX) = cen.dbg_cfg[1] ? (uint16_t)(cen.dbg_cfg[1] & 0x1Fu) : TXPWR;
    EM16(CS_CONN + C_LINK) = (uint16_t)(0u | 2u << 12);
    for (i = 0; i < 5u; i++) cn.map[i] = cen.map[i];
    set_map(cn.map);
    EM16(CS_CONN + C_FILT) = 0;
    for (i = 0x4Eu; i <= 0x56u; i += 2u) EM16(CS_CONN + i) = 0;
    EM16(CS_CONN + C_MINEVT) = 0; EM16(CS_CONN + C_MAXEVT) = 0;
    EM16(CS_CONN + C_RXMAXB) = 0; EM16(CS_CONN + C_RXMAXT) = 0;
    EM16(CS_CONN + C_TXDESC) = 0;
    EM16(CS_CONN + C_RXWIN) = 0;                                /* the core's default after its own packet */
    EM16(CS_CONN + C_PRIO) = 8;
    cn.interval = (uint16_t)(2u * CEN_INTERVAL); cn.latency = 0; cn.timeout = CEN_TIMEOUT; cn.ppm = 0; cn.hop = (uint8_t)hop;
    cen.init_events = 0;
    ble.state = BLE_INITIATING;
}

/* advertising replaced: the next scanning or initiating event (adv_schedule calls this in controller mode) */
static void cen_schedule(uint32_t after)
{
    uint32_t next;
    cen.role = 0;
    if (ble.state != BLE_SCANNING && ble.state != BLE_INITIATING) cen_scan_start();
    /* a random 0..7 slots more each time: an advertiser whose interval is a multiple of ours (no advDelay, as the
     * Chocolate behaves) otherwise stays in the gap between our windows for minutes (30/11 and 03/12) */
    next = (after + CEN_SCAN_PERIOD + (cen_rand() & 7u)) & SLOT_MASK;
    if (slot_diff(next, slot_now()) < 5) next = (slot_now() + 6u) & SLOT_MASK;
    EM16(CS_SCAN + C_FCNTOFF) = 0;
    EM16(CS_SCAN + C_EVTCNT) = (uint16_t)ble.events;
    (void)schedule(next, CS_SCAN);
}

static int cen_name_is(const uint8_t *d, unsigned n)   /* advertising data: a local name starting "FootCtrl" */
{
    static const char want[8] = { 'F', 'o', 'o', 't', 'C', 't', 'r', 'l' };
    unsigned i = 0, k;
    while (i + 1u < n) {
        unsigned l = d[i], t = d[i + 1u];
        if (!l || i + 1u + l > n) break;
        if ((t == 0x08u || t == 0x09u) && l - 1u >= sizeof want) {
            for (k = 0; k < sizeof want && d[i + 2u + k] == (uint8_t)want[k]; k++) { }
            if (k == sizeof want) return 1;
        }
        i += 1u + l;
    }
    return 0;
}

/* an advertising-channel packet heard while scanning: p = AdvA, then the advertising data. The controller is
 * the one named in its ADV_IND or SCAN_RSP, or the address that linked before. */
static void cen_adv_rx(const uint8_t *p, unsigned len, uint16_t ph)
{
    unsigned type = ph & 0xFu, k;
    if (len < 6u || (type != 0u && type != 4u)) return;
    cen.adv_seen++;
    if (ble.state != BLE_SCANNING || cen.have) return;
    if (cen.known) { for (k = 0; k < 6u && cen.peer[k] == p[k]; k++) { } if (k < 6u || type != 0u) return; }
    else if (!cen_name_is(p + 6, len - 6u)) return;
    cen.target_seen++;
    for (k = 0; k < 6u; k++) cen.peer[k] = p[k];
    cen.peer_type = (uint8_t)((ph >> 6) & 1u);
    cen.have = 1;
}

static void cen_conn_schedule(uint32_t start)
{
    int32_t d = slot_diff(start, slot_now());
    if (d > 4096) { conn_end(0x3E); return; }
    if (d < 3) {                                                /* passed: the next one ahead */
        uint32_t k = (uint32_t)(3 - d + (int32_t)cn.interval - 1) / cn.interval, j;
        for (j = 0; j < k; j++) { skip_channel(); cn.unmapped = (uint8_t)((cn.unmapped + cn.hop) % 37u); }
        cn.evt = (uint16_t)(cn.evt + k); cn.since_rx += k; ble.late += k;
        cn.base = (cn.base + k * cn.interval) & SLOT_MASK;
        start = cn.base;
    }
    EM16(CS_CONN + C_FCNTOFF) = cn.fine;
    EM16(CS_CONN + C_EVTCNT) = cn.evt;
    if (schedule(start, CS_CONN)) conn_end(0x3E);
}

/* CONNECT_REQ went out in the event that just ended, and this is its event-end interrupt (about 60 us after the
 * request, measured against the advertisement's sync time): the first event CEN_AIM_US into the transmit window,
 * which opens 1.25 ms and the reported offset after the request and stays open 10 ms. */
static void cen_link_start(void)
{
    uint32_t k = 0, slot, us;
    R32(BLE + 0x1C) |= 1u << 31;                                /* the BLE time now: slot and fine counter */
    while ((R32(BLE + 0x1C) & (1u << 31)) && ++k < 10000u) { }
    slot = R32(BLE + 0x1C) & SLOT_MASK;
    us = 624u - (R32(BLE + 0x20) & 0x3FFu) + 1250u + (EM16(CS_SCAN + C_TXWINOFF) & 0xFFu) * 1250u + CEN_AIM_US - 60u;
    cn.base = (slot + us / 625u) & SLOT_MASK; cn.fine = (uint16_t)(us % 625u);
    cn.evt = 0; cn.since_rx = 0; cn.upd = 0; cn.map_upd = 0; cn.version_sent = 0; cn.ever_rx = 0; cn.got_rx = 0;
    cn.since_sync = 0; cn.tw_us = 0; cn.unmapped = 0;
    tx_reset();
    cccd[0] = cccd[1] = 0; ble.midi_notify = 0;
    cen.role = 1; cen.att = CEN_ATT_IDLE; cen.req_sent++;
    cen.midi_handle = cen.cccd_handle = 0; cen.dbg_all = 0; cen.dbg_nh_n = 0; cen.dbg_cccds = 0;
    cen.smp = SMP_IDLE; cen.enc = ENC_OFF; cen.sec_req = 0; cen.smp_reason = 0; cen.sw_tx = cen.sw_rx = 0; cen.upd = 0;
    if ((cen.dbg_cfg[6] & 0x8000u) && cen.dbg_cfg[5]) EM16(CS_CONN + C_LINK) = (uint16_t)(cen.dbg_cfg[5] & ~0x700u);   /* DEBUG: LINK base */
    if (cen.dbg_cfg[6] & 1u) EM16(CS_CONN + C_LINK) = (uint16_t)(EM16(CS_CONN + C_LINK) | (cen.dbg_cfg[6] & 0x300u));   /* DEBUG */
    for (k = 0; k < 8u; k++) cen.dbg_stat[k] = 0;
    if (cen.dbg_cfg[4]) EM16(CS_CONN + C_RXMAXB) = cen.dbg_cfg[4];   /* DEBUG: the receive size limit */
    for (k = 0; k < 37u; k++) cen.ch_n[k] = cen.ch_ok[k] = 0;
    cen.ch_events = 0; cen.map_pending = 0;
    ble.state = BLE_CONNECTED; ble.connects++; ble.first_synced = 0; ble.interval = cn.interval;
    cen_conn_schedule(cn.base);
}

/* a scanning or initiating event ended (its packets already handled) */
static void cen_event_end(uint32_t fin)
{
    if (ble.state == BLE_INITIATING) {
        if (EM16(TXD(TXD_REQ)) & 0x8000u) { cen_link_start(); return; }
        if (++cen.init_events > 150u) cen_scan_start();         /* it stopped advertising: look again */
    } else if (cen.have) cen_init_start();
    cen_schedule(fin);
}

static void cen_att_send(void)
{
    uint8_t r[23];
    unsigned i;
    switch (cen.att) {
    case CEN_ATT_SERVICE:                                       /* find by type value: the MIDI service */
        r[0] = 0x06; r[1] = 1; r[2] = 0; r[3] = 0xFF; r[4] = 0xFF; r[5] = 0x00; r[6] = 0x28;
        for (i = 0; i < 16u; i++) r[7 + i] = uuid_midi_svc[i];
        l2cap_send(4, r, 23); return;
    case CEN_ATT_CHAR:                                          /* read by type: its characteristics */
        r[0] = 0x08; r[1] = (uint8_t)cen.svc_start; r[2] = (uint8_t)(cen.svc_start >> 8);
        r[3] = (uint8_t)cen.svc_end; r[4] = (uint8_t)(cen.svc_end >> 8); r[5] = 0x03; r[6] = 0x28;
        l2cap_send(4, r, 7); return;
    case CEN_ATT_DESC:                                          /* find information: the descriptors after it */
        r[0] = 0x04; r[1] = (uint8_t)(cen.midi_handle + 1u); r[2] = (uint8_t)((cen.midi_handle + 1u) >> 8);
        r[3] = (uint8_t)cen.svc_end; r[4] = (uint8_t)(cen.svc_end >> 8);
        l2cap_send(4, r, 5); return;
    case CEN_ATT_ENABLE:                                        /* write request: notifications on */
        r[0] = 0x12; r[1] = (uint8_t)cen.cccd_handle; r[2] = (uint8_t)(cen.cccd_handle >> 8); r[3] = 1; r[4] = 0;
        l2cap_send(4, r, 5); return;
    default: return;
    }
}

/* ATT as a client: the controller's answers and notifications (att()'s default case). The server side still
 * answers what the controller asks. */
static void cen_att(const uint8_t *p, unsigned len)
{
    unsigned i;
    if (!cen.role || !len) return;
    if (p[0] == 0x1B) {                                         /* handle value notification */
        if (len > 3u && cen.att == CEN_ATT_READY && u16(p + 1) == cen.midi_handle) { cen.notifications++; midi_in(p + 3, len - 3u); }
        else cen.dbg_notify_other++;
        if (len >= 3u) {                                        /* DEBUG: every notifying handle, and its last value */
            unsigned h = u16(p + 1), j;
            for (j = 0; j < cen.dbg_nh_n && cen.dbg_nh[j] != h; j++) { }
            if (j == cen.dbg_nh_n && j < 6u) { cen.dbg_nh[j] = (uint16_t)h; cen.dbg_nh_n++; }
            if (j < 6u) cen.dbg_nh_cnt[j]++;
        }
        return;
    }
    if (cen.dbg_all == 1u) {                                    /* DEBUG: notifications on for every CCCD in the table */
        if (p[0] == 0x05 && len >= 6u) {
            unsigned f = p[1], step = f == 1u ? 4u : 18u, last = 0;
            for (i = 2; i + step <= len; i += step) {
                last = u16(p + i);
                if (f == 1u && u16(p + i + 2u) == 0x2902 && last != cen.cccd_handle && cen.dbg_cl_n < 14u) cen.dbg_cl[cen.dbg_cl_n++] = (uint16_t)last;
            }
            cen.dbg_all_next = (uint16_t)(last + 1u);
            if (last && last < 0xFFFFu) { uint8_t r[5] = { 0x04, (uint8_t)cen.dbg_all_next, (uint8_t)(cen.dbg_all_next >> 8), 0xFF, 0xFF }; l2cap_send(4, r, 5); return; }
        }
        cen.dbg_all = 3; cen.dbg_cl_i = 0;                      /* the end of the table: write requests, one at a time */
    }
    if (cen.dbg_all == 3u) {
        if (p[0] == 0x13) cen.dbg_cccds++;
        if (cen.dbg_cl_i < cen.dbg_cl_n) {
            uint16_t h = cen.dbg_cl[cen.dbg_cl_i++]; uint8_t w[5] = { 0x12, (uint8_t)h, (uint8_t)(h >> 8), (cen.dbg_cfg[0] & 0x20u) ? 2u : 1u, 0 };
            l2cap_send(4, w, 5); return;
        }
        cen.dbg_all = 2; return;
    }
    cen.dbg_att_other++; for (i = 0; i < 8u; i++) cen.dbg_last_att[i] = i < len ? p[i] : 0;
    if (p[0] == 0x1D) { uint8_t c = 0x1E; l2cap_send(4, &c, 1); return; }   /* indication: confirmed */
    if (p[0] == 0x01) { cen.att = CEN_ATT_FAILED; return; }     /* error response: not a MIDI controller we can use */
    switch (cen.att) {
    case CEN_ATT_SERVICE:
        if (p[0] != 0x07 || len < 5u) return;
        cen.svc_start = u16(p + 1); cen.svc_end = u16(p + 3); cen.att = CEN_ATT_CHAR; break;
    case CEN_ATT_CHAR:
        if (p[0] != 0x09 || len < 2u) return;
        for (i = 2; p[1] == 21u && i + 21u <= len; i += 21u) {
            unsigned k;
            for (k = 0; k < 16u && p[i + 5u + k] == uuid_midi_chr[k]; k++) { }
            if (k == 16u) cen.midi_handle = u16(p + i + 3u);
        }
        if (cen.midi_handle) { cen.att = CEN_ATT_DESC; break; }
        if (p[1] < 2u || len < 2u + p[1]) { cen.att = CEN_ATT_FAILED; return; }
        i = 2u + ((len - 2u) / p[1] - 1u) * p[1];               /* not yet: on from after the last one listed */
        cen.svc_start = (uint16_t)(u16(p + i) + 1u);
        if (cen.svc_start > cen.svc_end) { cen.att = CEN_ATT_FAILED; return; }
        break;
    case CEN_ATT_DESC:
        if (p[0] != 0x05 || len < 2u || p[1] != 1u) return;
        for (i = 2; i + 4u <= len; i += 4u) if (u16(p + i + 2u) == 0x2902 && !cen.cccd_handle) cen.cccd_handle = u16(p + i);
        if (!cen.cccd_handle) { cen.att = CEN_ATT_FAILED; return; }
        cen.att = CEN_ATT_ENABLE; break;
    case CEN_ATT_ENABLE:
        if (p[0] != 0x13) return;
        cen.att = CEN_ATT_READY; cen.links++; cen.known = 1; cen.fails = 0;
        if (cen.dbg_cfg[0] & 1u) { uint8_t r[5] = { 0x04, 1, 0, 0xFF, 0xFF }; cen.dbg_all = 1; cen.dbg_cccds = 0; cen.dbg_cl_n = 0; l2cap_send(4, r, 5); }   /* DEBUG */
        else { uint8_t r[3] = { 0x0A, (uint8_t)cen.midi_handle, (uint8_t)(cen.midi_handle >> 8) }; l2cap_send(4, r, 3); }   /* BLE-MIDI: the central reads it once */
        return;
    default: return;
    }
    cen_att_send();
}

/* ---- security: the controller (a Chocolate) asks for it (SMP security request) and sends MIDI only on an
 * encrypted link. LE legacy pairing, Just Works (no display, no keys; Core Vol 3 Part H 2.3), then encryption
 * with the short-term key; the controller hands over a long-term key, which encrypts its later connections
 * without pairing again. The core encrypts and decrypts (AES-CCM) once the session key and IV are in the
 * connection's control structure (as RivieraWaves' lld_con_enc_key_load does) and LINK bits 8/9 are set. */
#define C_SK 0x26u                       /* session key, 8 words, most significant first */
#define C_IV 0x36u                       /* IV, 4 words, least significant first */
#define C_CCMCNT 0x3Eu                   /* TX then RX packet counters, 3 words each */

static void cen_smp_send(const uint8_t *d, unsigned n) { l2cap_send(6, d, (uint8_t)n); }

static void cen_smp_fail(uint8_t reason)
{
    uint8_t r[2] = { 0x05, reason };
    cen_smp_send(r, 2); cen.smp = SMP_FAILED; cen.smp_reason = reason;
}

static void cen_rand_bytes(uint8_t *d, unsigned n) { unsigned i; for (i = 0; i < n; i++) d[i] = (uint8_t)(cen_rand() >> 13); }

/* LL_ENC_REQ with the key in cen.key: Rand and EDIV are 0 for a short-term key */
static void cen_enc_start(const uint8_t *rand8, uint16_t ediv)
{
    uint8_t r[23];
    unsigned i;
    r[0] = 0x03;
    for (i = 0; i < 8u; i++) r[1 + i] = rand8 ? rand8[i] : 0;
    r[9] = (uint8_t)ediv; r[10] = (uint8_t)(ediv >> 8);
    cen_rand_bytes(cen.skd, 8); cen_rand_bytes(cen.iv, 4);
    for (i = 0; i < 8u; i++) r[11 + i] = cen.skd[i];
    for (i = 0; i < 4u; i++) r[19 + i] = cen.iv[i];
    send(3, r, 23);
    cen.enc = ENC_WAIT_RSP;
}

static void cen_pair_start(void)
{
    static const uint8_t req[7] = { 0x01, 0x03, 0x00, 0x01, 0x10, 0x00, 0x01 };   /* no IO, no OOB, bonding;
                                                                                * 16-octet keys; its LTK */
    unsigned i;
    for (i = 0; i < 7u; i++) cen.preq[i] = req[i];
    cen_smp_send(req, 7); cen.smp = SMP_WAIT_RSP;
}

/* the controller asked for security: its long-term key if it gave us one, otherwise pairing */
static void cen_security(void)
{
    unsigned k;
    if (cen.smp != SMP_IDLE || cen.enc != ENC_OFF) return;
    for (k = 0; k < 6u && cen.bond_peer[k] == cen.peer[k]; k++) { }
    if (cen.bond && k == 6u) {
        for (k = 0; k < 16u; k++) cen.key[k] = cen.bond_ltk[k];
        cen.with_bond = 1; cen.smp = SMP_DONE; cen_enc_start(cen.bond_rand, cen.bond_ediv);
    } else { cen.with_bond = 0; cen_pair_start(); }
}

static int cen_smp(const uint8_t *p, unsigned len)
{
    uint8_t r[17], c[16];
    unsigned i;
    switch (p[0]) {
    case 0x0B: cen.sec_req = 1; if (cen.dbg_cfg[6] & 2u) cen_security();   /* ignored by default: the Chocolate hangs up after pairing */ return 1;       /* security request */
    case 0x02:                                                  /* pairing response */
        if (cen.smp != SMP_WAIT_RSP || len < 7u) return 1;
        for (i = 0; i < 7u; i++) cen.pres[i] = p[i];
        if (p[4] < 7u) { cen_smp_fail(0x06); return 1; }        /* encryption key size */
        for (i = 0; i < 16u; i++) c[i] = 0;                     /* Just Works: TK 0 */
        cen_rand_bytes(cen.mrand, 16);
        r[0] = 0x03; ble_c1(c, cen.mrand, cen.preq, cen.pres, 1u, our_addr, cen.peer_type, cen.peer, r + 1);
        cen_smp_send(r, 17); cen.smp = SMP_WAIT_CONFIRM; return 1;
    case 0x03:                                                  /* its confirm value */
        if (cen.smp != SMP_WAIT_CONFIRM || len < 17u) return 1;
        for (i = 0; i < 16u; i++) cen.sconfirm[i] = p[1 + i];
        r[0] = 0x04; for (i = 0; i < 16u; i++) r[1 + i] = cen.mrand[i];
        cen_smp_send(r, 17); cen.smp = SMP_WAIT_RANDOM; return 1;
    case 0x04:                                                  /* its random value: check it, the short-term key */
        if (cen.smp != SMP_WAIT_RANDOM || len < 17u) return 1;
        for (i = 0; i < 16u; i++) r[i] = 0;
        ble_c1(r, p + 1, cen.preq, cen.pres, 1u, our_addr, cen.peer_type, cen.peer, c);
        for (i = 0; i < 16u && c[i] == cen.sconfirm[i]; i++) { }
        if (i < 16u) { cen_smp_fail(0x04); return 1; }          /* confirm value failed */
        ble_s1(r, p + 1, cen.mrand, cen.key);
        if (cen.pres[4] < 16u) for (i = cen.pres[4]; i < 16u; i++) cen.key[i] = 0;   /* a shorter key: its top octets 0 */
        cen.smp = SMP_WAIT_ENC; cen_enc_start(0, 0); return 1;
    case 0x05: cen.smp = SMP_FAILED; cen.smp_reason = (uint8_t)(0x80u | (len > 1u ? p[1] : 0u)); return 1;   /* it gave up */
    case 0x06:                                                  /* encryption information: its long-term key */
        if (len < 17u) return 1;
        for (i = 0; i < 16u; i++) cen.bond_ltk[i] = p[1 + i];
        return 1;
    case 0x07:                                                  /* master identification: EDIV and Rand */
        if (len < 11u) return 1;
        cen.bond_ediv = u16(p + 1); for (i = 0; i < 8u; i++) cen.bond_rand[i] = p[3 + i];
        for (i = 0; i < 6u; i++) cen.bond_peer[i] = cen.peer[i];
        cen.bond = 1; cen.smp = SMP_DONE; return 1;
    default: return 1;                                          /* identity keys and the rest: not kept */
    }
}

/* an encrypted PDU from the controller: decrypted in place, its MIC removed; 0 if it failed (the link ends) */
static int cen_rx_decrypt(uint8_t *b, unsigned *len, uint16_t ph)
{
    if (*len < 5u) { cen.mic_err++; return 0; }
    if (!ble_ccm(cen.sk, cen.rx_ctr, cen.rx_dir, cen.iv, (uint8_t)ph, b, *len - 4u, b + *len - 4u, 1)) { cen.mic_err++; return 0; }
    cen.rx_ctr++; *len -= 4u;
    return 1;
}

/* L2CAP signalling and SMP from the controller, as the central */
static int cen_l2cap(unsigned cid, const uint8_t *p, unsigned len)
{
    uint8_t r[6];
    cen.dbg_last_ll[0] = (uint8_t)cid; cen.dbg_last_ll[1] = len ? p[0] : 0; cen.dbg_last_ll[2] = len > 1u ? p[1] : 0; cen.dbg_last_ll[3] = len > 4u ? p[4] : 0;
    cen.dbg_sig++;
    if (cid == 5 && len >= 4u && p[0] == 0x12) {               /* connection parameter update request: declined */
        unsigned j; for (j = 0; j < 12u; j++) cen.dbg_nlast[j] = j < len ? p[j] : 0;   /* DEBUG: what it asked for */
        if ((cen.dbg_cfg[0] & 0x40u) && len >= 12u && !cen.upd) {   /* off by default: the Chocolate only sends MIDI after a Command Reject */   /* accepted: the update, at an instant 8 events on */
            unsigned mn = u16(p + 4), mx = u16(p + 6), lat = u16(p + 8), to = u16(p + 10);
            if (mn >= 6u && mx >= mn && mx <= 3200u && lat < 500u && to >= 10u && to <= 3200u && (uint32_t)to * 4u > (1u + lat) * mx) {
                uint8_t u[12];
                r[0] = 0x13; r[1] = p[1]; r[2] = 2; r[3] = 0; r[4] = 0; r[5] = 0; l2cap_send(5, r, 6);
                cen.upd_interval = (uint16_t)mx; cen.upd_timeout = (uint16_t)to; cen.upd_instant = (uint16_t)(cn.evt + 8u);
                u[0] = 0x00; u[1] = 1; u[2] = 0; u[3] = 0; u[4] = (uint8_t)mx; u[5] = (uint8_t)(mx >> 8);
                u[6] = 0; u[7] = 0;                                 /* latency 0: it answers every event */
                u[8] = (uint8_t)to; u[9] = (uint8_t)(to >> 8); u[10] = (uint8_t)cen.upd_instant; u[11] = (uint8_t)(cen.upd_instant >> 8);
                send(3, u, 12); cen.upd = 1;
                return 1;
            }
        }
        if (!(cen.dbg_cfg[0] & 0x0Cu)) { r[0] = 0x01; r[1] = p[1]; r[2] = 2; r[3] = 0; r[4] = 0; r[5] = 0; l2cap_send(5, r, 6); return 1; }   /* command reject */
        if (cen.dbg_cfg[0] & 4u) { r[0] = 0x13; r[1] = p[1]; r[2] = 2; r[3] = 0; r[4] = 0; r[5] = 0; l2cap_send(5, r, 6); return 1; }   /* accepted (not applied) */
        if (cen.dbg_cfg[0] & 8u) return 1;                       /* no answer */
        r[0] = 0x13; r[1] = p[1]; r[2] = 2; r[3] = 0; r[4] = 1; r[5] = 0; l2cap_send(5, r, 6); return 1;
    }
    if (cid == 6 && len) return cen_smp(p, len);
    return 0;
}

/* LL control as the central: the encryption start (Core Vol 6 Part B 5.1.3) */
static int cen_ll(const uint8_t *p, unsigned len)
{
    uint8_t r[1], sk[16];
    unsigned i;
    switch (p[0]) {
    case 0x04:                                                  /* LL_ENC_RSP: SKDs, IVs; the session key */
        if (cen.enc != ENC_WAIT_RSP || len < 13u) return 1;
        for (i = 0; i < 8u; i++) cen.skd[8 + i] = p[1 + i];
        for (i = 0; i < 4u; i++) cen.iv[4 + i] = p[9 + i];
        cen.enc = ENC_WAIT_START; return 1;
    case 0x05:                                                  /* LL_START_ENC_REQ: encrypt from here on */
        if (cen.enc != ENC_WAIT_START) return 1;
        ble_e(cen.key, cen.skd, sk);
        if (!(cen.dbg_cfg[7] & 0x10u)) {                        /* the cipher in software: the core's assumes the peripheral role */
            for (i = 0; i < 16u; i++) cen.sk[i] = sk[i];
            cen.tx_ctr = cen.rx_ctr = 0;
            cen.tx_dir = (cen.dbg_cfg[7] & 0x40u) ? 0u : 1u; cen.rx_dir = (cen.dbg_cfg[7] & 0x80u) ? 1u : 0u;
            cen.sw_tx = cen.sw_rx = 1;
            if (cen.dbg_cfg[7] & 0x20u) {                       /* DEBUG: the core decrypts what it receives */
                for (i = 0; i < 6u; i++) EM16(CS_CONN + C_CCMCNT + 2u * i) = 0;
                for (i = 0; i < 4u; i++) EM16(CS_CONN + C_IV + 2u * i) = (uint16_t)(cen.iv[2u * i] | cen.iv[2u * i + 1u] << 8);
                for (i = 0; i < 8u; i++) EM16(CS_CONN + C_SK + 2u * i) = (uint16_t)(sk[14u - 2u * i] << 8 | sk[15u - 2u * i]);
                EM16(CS_CONN + C_LINK) = (uint16_t)(EM16(CS_CONN + C_LINK) | 0x100u);
                cen.sw_rx = 0;
            }
        } else {
            for (i = 0; i < 6u; i++) EM16(CS_CONN + C_CCMCNT + 2u * i) = 0;
            for (i = 0; i < 4u; i++) EM16(CS_CONN + C_IV + 2u * i) = (uint16_t)(cen.iv[2u * i] | cen.iv[2u * i + 1u] << 8);
            for (i = 0; i < 8u; i++) EM16(CS_CONN + C_SK + 2u * i) = (uint16_t)(sk[14u - 2u * i] << 8 | sk[15u - 2u * i]);
            EM16(CS_CONN + C_LINK) = (uint16_t)(EM16(CS_CONN + C_LINK) | 0x300u);
        }
        r[0] = 0x06; send(3, r, 1);                              /* LL_START_ENC_RSP, encrypted */
        cen.enc = ENC_WAIT_START_RSP; if (cen.dbg_enc_max < 3u) cen.dbg_enc_max = 3; return 1;
    case 0x06:                                                  /* LL_START_ENC_RSP: the link is encrypted */
        if (cen.enc != ENC_WAIT_START_RSP) return 1;
        cen.enc = ENC_ON; cen.dbg_enc_max = 4;
        if (cen.smp == SMP_WAIT_ENC) cen.smp = SMP_WAIT_KEYS;
        return 1;
    case 0x0D: case 0x11:                                       /* rejected: a key it lost; pair again */
        if (cen.enc == ENC_OFF) return 0;
        cen.enc = ENC_OFF;
        if (cen.with_bond) { cen.bond = 0; cen.smp = SMP_IDLE; cen_security(); }
        else { cen.smp = SMP_FAILED; cen.smp_reason = 0x40u | (len > 1u ? p[len > 2u && p[0] == 0x11 ? 2 : 1] & 0x3Fu : 0u); }
        return 1;
    default: return 0;
    }
}

/* channel selection #1: the data channel an event on unmapped channel u really used */
static unsigned cen_used_channel(unsigned u)
{
    unsigned i, idx;
    if (cn.map[u >> 3] & (1u << (u & 7u))) return u;
    idx = u % map_count(cn.map);
    for (i = 0; i < 37u; i++) if ((cn.map[i >> 3] & (1u << (i & 7u))) && !idx--) return i;
    return u;
}

/* The central chooses the channels. Wi-Fi and other 2.4 GHz traffic leave some rarely answered (a Chocolate
 * against the pedal, 30/11: two channels never, a third of them under 50 %, the lowest ones 90..100 %): after each
 * window, while under 85 % of the events were answered, the channels answered less than 40 % of the time leave
 * the map (LL_CHANNEL_MAP_IND). That took the same link from 63 % to 80..86 % in a minute. */
static void cen_map_review(void)
{
    uint8_t m[5], r[8];
    unsigned i, n = 0, ok = 0, left, changed = 0;
    for (i = 0; i < 37u; i++) { n += cen.ch_n[i]; ok += cen.ch_ok[i]; }
    for (i = 0; i < 5u; i++) m[i] = cn.map[i];
    left = map_count(m);
    if (n && ok * 100u < n * 85u)
        for (i = 0; i < 37u && left > CEN_MAP_MIN; i++)
            if ((m[i >> 3] & (1u << (i & 7u))) && cen.ch_n[i] >= 8u && cen.ch_ok[i] * 5u < cen.ch_n[i] * 2u) {
                m[i >> 3] &= (uint8_t)~(1u << (i & 7u)); left--; changed = 1;
            }
    for (i = 0; i < 37u; i++) cen.ch_n[i] = cen.ch_ok[i] = 0;
    cen.ch_events = 0;
    if (!changed) return;
    cen.map_instant = (uint16_t)(cn.evt + 24u);                 /* far enough for the request to arrive, repeats included */
    r[0] = 0x01; for (i = 0; i < 5u; i++) r[1 + i] = cen.new_map[i] = m[i];
    r[6] = (uint8_t)cen.map_instant; r[7] = (uint8_t)(cen.map_instant >> 8);
    send(3, r, 8);
    cen.map_pending = 1;
}

/* the central's connection event ended: the next one an interval on, on our own clock */
static void cen_after_event(int ran)
{
    uint32_t off;
    if (!ran) skip_channel();
    cn.unmapped = (uint8_t)((cn.unmapped + cn.hop) % 37u);
    if (ran) {                                                  /* the channel's record */
        unsigned ch = cen_used_channel(cn.unmapped);
        if (cen.ch_n[ch] < 255u) { cen.ch_n[ch]++; if (cn.got_rx) cen.ch_ok[ch]++; }
        cen.ch_events++;
    }
    if (ran && cn.got_rx) { cn.since_rx = 0; ble.synced++; }
    else { cn.since_rx++; if (ran) ble.missed++; }
    cn.got_rx = 0;
    cn.evt++;
    if (!cn.ever_rx && cn.evt >= 6u) {                          /* never got going; twice: forget the learned map */
        if (++cen.fails >= 2u) { cen.map_valid = 0; cen.fails = 0; }
        conn_end(0x3E); return;
    }
    if ((uint32_t)cn.since_rx * cn.interval * 625u >= (uint32_t)cn.timeout * 10000u) { conn_end(0x08); return; }
    if (cen.upd && cn.evt == (uint16_t)(cen.upd_instant + 1u)) {   /* the instant's event ran at the old spacing; from here the new one */
        cn.interval = (uint16_t)(2u * cen.upd_interval); cn.timeout = cen.upd_timeout; ble.interval = cn.interval; ble.updates++; cen.upd = 0;
    }
    if (cen.map_pending && (uint16_t)(cn.evt - cen.map_instant) < 0x8000u) {   /* the new map, from this event on */
        unsigned i;
        for (i = 0; i < 5u; i++) cn.map[i] = cen.map[i] = cen.new_map[i];
        set_map(cn.map); cen.map_valid = 1; cen.map_pending = 0;
    }
    if (cn.ever_rx && cen.att == CEN_ATT_IDLE &&                 /* the discovery: once encrypted, or when it asked for none */
        (cen.enc == ENC_ON || cen.smp == SMP_FAILED || ((!cen.sec_req || !(cen.dbg_cfg[6] & 2u)) && cn.evt >= CEN_SEC_WAIT))) { cen.att = CEN_ATT_SERVICE; cen_att_send(); }
    if (cen.att != CEN_ATT_READY && (cen.att == CEN_ATT_FAILED || cn.evt > CEN_ATT_EVENTS)) { conn_end(0x22); return; }   /* no MIDI here */
    if (cen.att == CEN_ATT_READY && !cen.map_pending && cen.ch_events >= CEN_MAP_WINDOW) cen_map_review();
    off = cn.fine + (uint32_t)cn.interval * 625u;
    cn.base = (cn.base + off / 625u) & SLOT_MASK; cn.fine = (uint16_t)(off % 625u);
    cen_conn_schedule(cn.base);
}

/* Main loop: the core reported an error (BLE + 0x60 says which) and no longer schedules events: start it again
 * in the same mode (gp5_bt_set_enabled resets the core) */
static void cen_recover(void)
{
    unsigned mode = frost_ble_mode;
    cen.recoveries++;
    gp5_bt_set_enabled(0);
    gp5_bt_set_enabled((int)mode);
}

/* 7E 23 [mode 0..2]: Bluetooth status (firmware/controller/media_io.c, tools/probe_ble.py). The optional mode
 * is volatile, like 7E 21's monitoring switch: the saved BLUETOOTH setting returns at the next start. */
unsigned frost_ble_host(const uint8_t *q, unsigned n, uint8_t *p, unsigned max)
{
    unsigned i, k;
    uint32_t w[10];
    if (n >= 4u && q[2] == 0xF0) {                              /* DEBUG: F0 idx lo hi set a variant; F1 lo hi n peek; F2 lo hi b0 b1 poke */
        if (n == 6u && q[3] < 8u) cen.dbg_cfg[q[3]] = (uint16_t)(q[4] | q[5] << 8);
        p[0] = 0x7e; p[1] = 0x23; p[2] = 0xF0;
        for (i = 0, k = 3; i < 8u; i++) { p[k++] = (uint8_t)cen.dbg_cfg[i]; p[k++] = (uint8_t)(cen.dbg_cfg[i] >> 8); }
        p[k++] = cen.dbg_enc_max; p[k++] = cen.mic_err; p[k++] = cen.smp; p[k++] = cen.enc;
        for (i = 0; i < 8u; i++) { p[k++] = (uint8_t)cen.dbg_stat[i]; p[k++] = (uint8_t)(cen.dbg_stat[i] >> 8); }
        p[k++] = (uint8_t)EM16(CS_CONN + C_LINK); p[k++] = (uint8_t)(EM16(CS_CONN + C_LINK) >> 8);
        if (n == 4u && q[3] == 1u) { cen.dbg_enc_max = 0; cen.mic_err = 0; }
        return k;
    }
    if (n == 6u && q[2] == 0xF1 && q[5] <= 90u) { unsigned off = (unsigned)(q[3] | q[4] << 8); p[0] = 0x7e; p[1] = 0x23; p[2] = 0xF1; for (i = 0; i < q[5] && off + i < 0x1000u; i++) p[3 + i] = EM8(off + i); return 3u + q[5]; }
    if (n == 3u && q[2] == 0xF3) {                              /* DEBUG: e(key, skd) by the core's AES engine and ours */
        uint8_t sw[16]; uint32_t t = 0;
        for (i = 0; i < 16u; i++) EM8(0xF60u + i) = cen.skd[i];
        R32(BLE + 0xC4) = (uint32_t)cen.key[0] | (uint32_t)cen.key[1] << 8 | (uint32_t)cen.key[2] << 16 | (uint32_t)cen.key[3] << 24;
        R32(BLE + 0xC8) = (uint32_t)cen.key[4] | (uint32_t)cen.key[5] << 8 | (uint32_t)cen.key[6] << 16 | (uint32_t)cen.key[7] << 24;
        R32(BLE + 0xCC) = (uint32_t)cen.key[8] | (uint32_t)cen.key[9] << 8 | (uint32_t)cen.key[10] << 16 | (uint32_t)cen.key[11] << 24;
        R32(BLE + 0xD0) = (uint32_t)cen.key[12] | (uint32_t)cen.key[13] << 8 | (uint32_t)cen.key[14] << 16 | (uint32_t)cen.key[15] << 24;
        R32(BLE + 0xD4) = 0xF60u; R32(BLE + 0xC0) = 1u;
        while ((R32(BLE + 0xC0) & 1u) && ++t < 100000u) { }
        ble_e(cen.key, cen.skd, sw);
        p[0] = 0x7e; p[1] = 0x23; p[2] = 0xF3; k = 3;
        for (i = 0; i < 16u; i++) p[k++] = EM8(0xF70u + i);
        for (i = 0; i < 16u; i++) p[k++] = sw[i];
        for (i = 0; i < 16u; i++) p[k++] = cen.key[i];
        for (i = 0; i < 16u; i++) p[k++] = cen.skd[i];
        for (i = 0; i < 8u; i++) p[k++] = cen.iv[i];
        p[k++] = (uint8_t)t; p[k++] = (uint8_t)(t >> 8); p[k++] = cen.pres[4]; p[k++] = cen.pres[1];
        return k;
    }
    if (n == 3u && q[2] == 0xF5) {                              /* DEBUG: the notifying handles */
        p[0] = 0x7e; p[1] = 0x23; p[2] = 0xF5; k = 3;
        p[k++] = cen.dbg_all; p[k++] = cen.dbg_cccds; p[k++] = cen.dbg_nh_n;
        for (i = 0; i < 6u; i++) { p[k++] = (uint8_t)cen.dbg_nh[i]; p[k++] = (uint8_t)(cen.dbg_nh[i] >> 8); p[k++] = (uint8_t)cen.dbg_nh_cnt[i]; p[k++] = (uint8_t)(cen.dbg_nh_cnt[i] >> 8); }
        for (i = 0; i < 12u; i++) p[k++] = cen.dbg_nlast[i];
        return k;
    }
    if (n == 3u && q[2] == 0xF6) {                              /* DEBUG: the last 16 non-empty packets received, raw */
        p[0] = 0x7e; p[1] = 0x23; p[2] = 0xF6; p[3] = (uint8_t)cen.dbg_ring_n; p[4] = (uint8_t)(cen.dbg_ring_n >> 8); k = 5;
        for (i = 0; i < 11u; i++) { unsigned j, e = (cen.dbg_ring_n + 16u - 11u + i) % 16u; for (j = 0; j < 8u; j++) p[k++] = cen.dbg_ring[e][j]; }
        return k;
    }
    if ((n == 7u || n == 11u) && q[2] == 0xF7) {                /* DEBUG: F7 a0..a3 [v0..v3] read / write 32 bits at a peripheral address (0x4000xxxx) */
        uint32_t a = (uint32_t)q[3] | (uint32_t)q[4] << 8 | (uint32_t)q[5] << 16 | (uint32_t)q[6] << 24, v;
        if ((a & 0xFFF00003u) != 0x40000000u) return 0;
        if (n == 11u) R32(a) = (uint32_t)q[7] | (uint32_t)q[8] << 8 | (uint32_t)q[9] << 16 | (uint32_t)q[10] << 24;
        v = R32(a);
        p[0] = 0x7e; p[1] = 0x23; p[2] = 0xF7; p[3] = (uint8_t)v; p[4] = (uint8_t)(v >> 8); p[5] = (uint8_t)(v >> 16); p[6] = (uint8_t)(v >> 24);
        return 7;
    }
    if (n == 4u && q[2] == 0xF4) {                              /* DEBUG: the crystal trim (0..31; SDK default 0x18) */
        unsigned t = q[3] & 0x1Fu;
        BIT_SET(0x40021070u, 0x3FFu, t | t << 5);
        p[0] = 0x7e; p[1] = 0x23; p[2] = 0xF4; p[3] = (uint8_t)(R32(0x40021070u) & 0x1Fu); p[4] = (uint8_t)((R32(0x40021070u) >> 5) & 0x1Fu);
        return 5;
    }
    if (n == 7u && q[2] == 0xF2) { unsigned off = (unsigned)(q[3] | q[4] << 8); if (off < 0x1000u && !(off & 1u)) EM16(off) = (uint16_t)(q[5] | q[6] << 8); p[0] = 0x7e; p[1] = 0x23; p[2] = 0xF2; return 3; }
    if (n > 3u || max < 100u || (n == 3u && q[2] > FROST_BLE_CONTROLLER)) return 0;
    if (n == 3u) gp5_bt_set_enabled(q[2]);
    p[0] = 0x7e; p[1] = 0x23; p[2] = 1;
    p[3] = (uint8_t)frost_ble_mode; p[4] = (uint8_t)ble.state; p[5] = cen.role; p[6] = cen.att; p[7] = ble.last_reason;
    p[8] = (uint8_t)(cen.role ? map_count(cn.map) : 0u); p[9] = (uint8_t)(cen.known | cen.have << 1);
    for (i = 0; i < 6u; i++) p[10 + i] = cen.peer[i];
    p[16] = cen.peer_type;
    for (i = 0; i < 5u; i++) p[17 + i] = cen.role ? cn.map[i] : 0;
    p[22] = p[23] = 0;
    w[0] = cen.adv_seen; w[1] = cen.target_seen; w[2] = cen.req_sent; w[3] = cen.links; w[4] = ble.connects;
    w[5] = ble.disconnects; w[6] = ble.synced; w[7] = ble.missed; w[8] = cen.notifications;
    w[9] = cen.errors | (uint32_t)cen.recoveries << 16;
    for (i = 0, k = 24; i < 10u; i++) { p[k++] = (uint8_t)w[i]; p[k++] = (uint8_t)(w[i] >> 8); p[k++] = (uint8_t)(w[i] >> 16); p[k++] = (uint8_t)(w[i] >> 24); }
    w[0] = ble.rx_dup; w[1] = ble.att_rx; w[2] = ble.ll_rx; w[3] = cen.dbg_notify_other;
    for (i = 0; i < 4u; i++) { p[k++] = (uint8_t)w[i]; p[k++] = (uint8_t)(w[i] >> 8); p[k++] = (uint8_t)(w[i] >> 16); p[k++] = (uint8_t)(w[i] >> 24); }
    p[k++] = cen.smp; p[k++] = cen.enc; p[k++] = cen.smp_reason; p[k++] = cen.mic_err; p[k++] = (uint8_t)(cen.bond | cen.with_bond << 1 | cen.sec_req << 2); p[k++] = cen.pres[3];
    for (i = 0; i < 6u; i++) p[k++] = cen.dbg_last_att[i];
    for (i = 0; i < 4u; i++) p[k++] = cen.dbg_last_ll[i];
    p[k++] = (uint8_t)cen.midi_handle; p[k++] = (uint8_t)cen.cccd_handle; p[k++] = (uint8_t)cen.dbg_att_other; p[k++] = cen.dbg_sig;
    return k;
}

#endif
