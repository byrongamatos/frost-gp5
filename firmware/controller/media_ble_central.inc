/* BLE central role for a MIDI controller that is itself only a peripheral (M-VAVE Chocolate, "FootCtrl").
 * Included twice by the media BLE driver (tools/media_compat.py): once with FROST_BLE_CENTRAL_DECLARATIONS
 * before the event code, once for the bodies before ble_poll. Controller mode replaces advertising: scan for
 * the controller's name, send CONNECT_REQ, run the connection as the central, subscribe to its BLE-MIDI
 * characteristic and pass its notifications to the MIDI path a phone's writes use (midi_in).
 * Control structure 1 (advertising in peripheral mode) scans and initiates; control structure 0 is the link.
 * The format codes and the initiator's fields are the RivieraWaves BLE core's (its public register headers);
 * the timing was measured on a GP-5 with an original Chocolate (30/11). docs/Midi%20Command.md. */
#ifdef FROST_BLE_CENTRAL_DECLARATIONS

enum { FROST_BLE_OFF, FROST_BLE_PERIPHERAL, FROST_BLE_CONTROLLER };
enum { CEN_ATT_IDLE, CEN_ATT_SERVICE, CEN_ATT_CHAR, CEN_ATT_DESC, CEN_ATT_ENABLE, CEN_ATT_READY, CEN_ATT_FAILED };
#define CEN_SCAN_WIN 16u                 /* slots the receiver is open in a scanning or initiating event (10 ms) */
#define CEN_SCAN_PERIOD 24u              /* slots from one such event to the next: 5 ms between them. With 2.5 ms the
                                          * next one was sometimes armed too late for the core, which then stops
                                          * for good (BLE + 0x60 bit 6, about once a minute) */
#define CEN_INTERVAL 12u                 /* connection interval, 1.25 ms units: 15 ms (BLE-MIDI asks for 15 or less) */
#define CEN_WINSIZE 8u                   /* transmit window, 1.25 ms units: the longest allowed */
#define CEN_TIMEOUT 200u                 /* supervision time-out, 10 ms units */
#define CEN_AIM_US 1250u                 /* the first event, this far into the transmit window */
#define CEN_ATT_EVENTS 400u              /* events a controller has to answer the discovery in (6 s) */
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
    EM16(CS_SCAN + C_TXRX) = TXPWR;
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
    EM16(CS_CONN + C_TXRX) = TXPWR;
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
    next = (after + CEN_SCAN_PERIOD) & SLOT_MASK;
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
    cen.midi_handle = cen.cccd_handle = 0;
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
        return;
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
        { uint8_t r[3] = { 0x0A, (uint8_t)cen.midi_handle, (uint8_t)(cen.midi_handle >> 8) }; l2cap_send(4, r, 3); }   /* BLE-MIDI: the central reads it once */
        return;
    default: return;
    }
    cen_att_send();
}

/* L2CAP signalling and SMP from the controller, as the central: a connection parameter update request gets an
 * answer (declined), a security request gets "pairing not supported" */
static int cen_l2cap(unsigned cid, const uint8_t *p, unsigned len)
{
    uint8_t r[6];
    cen.dbg_last_ll[0] = (uint8_t)cid; cen.dbg_last_ll[1] = len ? p[0] : 0; cen.dbg_last_ll[2] = len > 1u ? p[1] : 0; cen.dbg_last_ll[3] = len > 4u ? p[4] : 0;
    if (cen.dbg_sig < 3u) { cen.dbg_last_notify[2u * cen.dbg_sig] = (uint8_t)cid; cen.dbg_last_notify[2u * cen.dbg_sig + 1u] = len ? p[0] : 0; }
    cen.dbg_sig++;
    if (cid == 5 && len >= 4u && p[0] == 0x12) { r[0] = 0x13; r[1] = p[1]; r[2] = 2; r[3] = 0; r[4] = 1; r[5] = 0; l2cap_send(5, r, 6); return 1; }
    if (cid == 6 && len && p[0] == 0x0B) return 1;              /* (debug: left unanswered) */
    return 0;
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
    if (cen.map_pending && (uint16_t)(cn.evt - cen.map_instant) < 0x8000u) {   /* the new map, from this event on */
        unsigned i;
        for (i = 0; i < 5u; i++) cn.map[i] = cen.map[i] = cen.new_map[i];
        set_map(cn.map); cen.map_valid = 1; cen.map_pending = 0;
    }
    if (cn.ever_rx && cen.att == CEN_ATT_IDLE) { cen.att = CEN_ATT_SERVICE; cen_att_send(); }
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
    for (i = 0; i < 6u; i++) p[k++] = cen.dbg_last_notify[i];
    for (i = 0; i < 6u; i++) p[k++] = cen.dbg_last_att[i];
    for (i = 0; i < 4u; i++) p[k++] = cen.dbg_last_ll[i];
    p[k++] = (uint8_t)cen.midi_handle; p[k++] = (uint8_t)cen.cccd_handle; p[k++] = (uint8_t)cen.dbg_att_other; p[k++] = cen.dbg_sig;
    return k;
}

#endif
