/* BLE central role for a MIDI controller that is itself only a peripheral (M-VAVE Chocolate, "FootCtrl").
 * Included twice by the media BLE driver (tools/media_compat.py): once with FROST_BLE_CENTRAL_DECLARATIONS
 * before the event code, once for the bodies before ble_poll. Controller mode replaces advertising: scan for
 * the controller's name, send CONNECT_REQ, run the connection as the central, subscribe to its BLE-MIDI
 * characteristic and pass its notifications to the same MIDI path a phone's writes use.
 * Control structure 1 (advertising in peripheral mode) scans and initiates; control structure 0 is the link.
 * Format codes and initiator fields follow the RivieraWaves BLE core's public register headers. */
#ifdef FROST_BLE_CENTRAL_DECLARATIONS

enum { FROST_BLE_OFF, FROST_BLE_PERIPHERAL, FROST_BLE_CONTROLLER };
enum { CEN_ATT_IDLE, CEN_ATT_SERVICE, CEN_ATT_CHAR, CEN_ATT_DESC, CEN_ATT_ENABLE, CEN_ATT_READY, CEN_ATT_FAILED };
enum { CFG_SCAN_WIN, CFG_SCAN_PERIOD, CFG_INIT_FORMAT, CFG_INTERVAL, CFG_WINSIZE, CFG_WINOFFSET, CFG_IRQ_DELAY,
       CFG_AIM, CFG_SWEEP, CFG_CS_WINOFFSET, CFG_PEER_AT, CFG_PEER_TYPE_AT, CFG_FLAGS, CFG_TIMEOUT, CFG_CNTL_HIGH,
       CFG_MASTER_RXWIN, CFG_N };
#define CEN_FLAG_HW_OFFSET 1u            /* the anchor uses the window offset the core reports (CS + 0x3E) */
#define CEN_FLAG_CS_INTERVAL 2u          /* the initiating CS also gets the connection interval (CS + 0x1C) */
#define CEN_FLAG_NO_CONNECT 4u           /* scan only: never initiate (diagnostics) */
#define CEN_FLAG_EMPTY_TX 8u             /* keep an empty packet chained in every central event */
#define CEN_FLAG_FIXED_MAP 16u           /* never change the channel map */
#define CEN_MAP_WINDOW (37u * 16u)       /* events between looks at the channels: each used about 16 times */
#define CEN_MAP_MIN 20u                  /* channels always kept */
#define CEN_ADV_N 8u
#define CEN_TRACE_N 128u

static unsigned frost_ble_mode;          /* FROST_BLE_* */
static uint16_t cen_cfg[CFG_N] = {
    [CFG_SCAN_WIN] = 16, [CFG_SCAN_PERIOD] = 20, [CFG_INIT_FORMAT] = 0x0F, [CFG_INTERVAL] = 12, [CFG_WINSIZE] = 8,
    [CFG_WINOFFSET] = 0, [CFG_IRQ_DELAY] = 60, [CFG_AIM] = 1250, [CFG_SWEEP] = 0, [CFG_CS_WINOFFSET] = 10,
    [CFG_PEER_AT] = 0x26, [CFG_PEER_TYPE_AT] = 0x2C, [CFG_FLAGS] = CEN_FLAG_HW_OFFSET, [CFG_TIMEOUT] = 200, [CFG_CNTL_HIGH] = 0xF000,
    [CFG_MASTER_RXWIN] = 0 };
static struct {
    uint8_t role;                        /* 1 while the connection is ours as the central */
    uint8_t have;                        /* a controller was heard: peer, peer_type */
    uint8_t peer[6], peer_type, peer_rssi, peer_pdu, peer_ch;
    uint8_t att, att_error;              /* CEN_ATT_*; the last ATT error code */
    uint16_t svc_start, svc_end, midi_handle, cccd_handle;
    uint16_t init_events;                /* initiating events since the controller was heard */
    uint16_t attempt;                    /* connection attempts (the anchor sweep) */
    uint32_t adv_seen, target_seen, req_sent, links, link_lost, notifications;
    uint32_t rng;
    uint32_t early[4];                   /* the link's first 128 events: bit set = a packet came back */
    uint16_t err_type;                   /* the core's error types seen (BLE + 0x60) */
    uint8_t fault;                       /* the core reported an error: restart it from the main loop */
    uint8_t known;                       /* peer is a controller that linked before: scan passively, by address */
    uint8_t fails;                       /* connections in a row that never got going */
    uint8_t ch_n[37], ch_ok[37];         /* this window: events on each channel, and those answered */
    uint16_t ch_events;
    uint8_t map[5], map_valid;           /* the channel map learned: the next connection starts with it */
    uint8_t new_map[5], map_pending; uint16_t map_instant; uint16_t map_changes;
    uint16_t recoveries;
    struct { uint8_t addr[6], flags, rssi, ch, count, name[8]; } adv[CEN_ADV_N];
    uint32_t trace[CEN_TRACE_N], trace_n;
} cen;

static void cen_tr(uint32_t code, uint32_t v);
static void cen_recover(void);
static void cen_schedule(uint32_t after);
static void cen_adv_rx(const uint8_t *p, unsigned len, uint16_t ph, uint16_t chass);
static void cen_event_end(uint32_t fin);
static void cen_after_event(int ran);
static void cen_att(const uint8_t *p, unsigned len);

#else

#define CS_SCAN CS_ADV
#define TXD_REQ 0u                       /* TX descriptor 0: SCAN_REQ or CONNECT_REQ */

static void cen_tr(uint32_t code, uint32_t v)
{
    cen.trace[cen.trace_n % CEN_TRACE_N] = code << 24 | (v & 0xFFFFFFu);
    cen.trace_n++;
}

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
    uint32_t d = aa ^ 0x8E89BED6u, t;
    unsigned i, run = 1, trans = 0, top = 0;
    if (!(d & (d - 1u))) return 0;                              /* the advertising one, or one bit from it */
    if ((aa & 0xFFu) == ((aa >> 8) & 0xFFu) && (aa & 0xFFFFu) == (aa >> 16)) return 0;   /* four equal octets */
    for (i = 1; i < 32u; i++) {
        if (((aa >> i) & 1u) == ((aa >> (i - 1u)) & 1u)) { if (++run > 6u) return 0; }
        else { run = 1; trans++; if (i >= 27u) top++; }
    }
    t = trans;
    return t <= 24u && top >= 2u;
}

static void cen_scan_setup(unsigned format)
{
    unsigned i;
    uint16_t win = cen_cfg[CFG_SCAN_WIN];
    EM16(CS_SCAN + C_CNTL) = (uint16_t)(cen_cfg[CFG_CNTL_HIGH] | format);
    EM16(CS_SCAN + C_LINK) = (uint16_t)(1u | 2u << 12);
    EM16(CS_SCAN + C_SYNCL) = 0xBED6; EM16(CS_SCAN + C_SYNCH) = 0x8E89;
    EM16(CS_SCAN + C_CRC0) = 0x5555; EM16(CS_SCAN + C_CRC1) = 0x0055;
    EM16(CS_SCAN + C_FILT) = 0;
    EM16(CS_SCAN + C_HOP) = 0x8027;
    EM16(CS_SCAN + C_TXRX) = TXPWR;
    EM16(CS_SCAN + C_RXWIN) = (uint16_t)(0x8000u | win);       /* the scan window, in slots */
    EM16(CS_SCAN + C_TXDESC) = 0;
    EM16(CS_SCAN + C_MINEVT) = 0;
    EM16(CS_SCAN + C_MAXEVT) = win;
    EM16(CS_SCAN + C_RXMAXB) = 0; EM16(CS_SCAN + C_RXMAXT) = 0;
    for (i = 0x26u; i <= 0x2Cu; i += 2u) EM16(CS_SCAN + i) = 0;
    for (i = 0x4Eu; i <= 0x56u; i += 2u) EM16(CS_SCAN + i) = 0;
    EM16(CS_SCAN + C_PRIO) = 8;
}

static void cen_scan_start(void)
{
    unsigned active = !cen.known;                               /* its name is in the scan response */
    cen_scan_setup(active ? 0x09u : 0x08u);
    if (active) {                                               /* SCAN_REQ: the core fills in both addresses */
        EM16(TXD(TXD_REQ) + 2) = (uint16_t)(3u | 1u << 6 | 12u << 8);
        EM16(TXD(TXD_REQ) + 4) = (uint16_t)TXBUF(TXD_REQ);
        EM16(TXD(TXD_REQ) + 6) = 0;
        EM16(TXD(TXD_REQ)) = (uint16_t)TXD(TXD_REQ);            /* used again every time */
        EM16(CS_SCAN + C_TXDESC) = (uint16_t)TXD(TXD_REQ);
    }
    cen.have = 0; cen.init_events = 0;
    ble.state = BLE_SCANNING;
}

/* CONNECT_REQ for the controller that was heard: the core sends it after that address's next ADV_IND */
static void cen_init_start(void)
{
    unsigned i, at = cen_cfg[CFG_PEER_AT], hop;
    uint32_t aa = 0, crc;
    uint16_t iv = cen_cfg[CFG_INTERVAL], to = cen_cfg[CFG_TIMEOUT], b = (uint16_t)TXBUF(TXD_REQ);
    for (i = 0; i < 64u && !cen_aa_ok(aa = cen_rand()); i++) { }
    if (i == 64u) aa = 0x50654A3Bu;
    crc = cen_rand() & 0xFFFFFFu; hop = 5u + cen_rand() % 12u;
    cen_scan_setup(cen_cfg[CFG_INIT_FORMAT]);
    EM16(CS_SCAN + at) = (uint16_t)(cen.peer[0] | cen.peer[1] << 8);
    EM16(CS_SCAN + at + 2u) = (uint16_t)(cen.peer[2] | cen.peer[3] << 8);
    EM16(CS_SCAN + at + 4u) = (uint16_t)(cen.peer[4] | cen.peer[5] << 8);
    EM16(CS_SCAN + cen_cfg[CFG_PEER_TYPE_AT]) = cen.peer_type;
    EM16(CS_SCAN + C_MINEVT) = cen_cfg[CFG_CS_WINOFFSET];       /* the initiator's window offset field */
    if (cen_cfg[CFG_FLAGS] & CEN_FLAG_CS_INTERVAL) EM16(CS_SCAN + C_CHMAP0) = iv;
    EM8(b + 0) = (uint8_t)aa; EM8(b + 1) = (uint8_t)(aa >> 8); EM8(b + 2) = (uint8_t)(aa >> 16); EM8(b + 3) = (uint8_t)(aa >> 24);
    EM8(b + 4) = (uint8_t)crc; EM8(b + 5) = (uint8_t)(crc >> 8); EM8(b + 6) = (uint8_t)(crc >> 16);
    EM8(b + 7) = (uint8_t)cen_cfg[CFG_WINSIZE];
    EM8(b + 8) = (uint8_t)cen_cfg[CFG_WINOFFSET]; EM8(b + 9) = (uint8_t)(cen_cfg[CFG_WINOFFSET] >> 8);
    EM8(b + 10) = (uint8_t)iv; EM8(b + 11) = (uint8_t)(iv >> 8);
    EM8(b + 12) = 0; EM8(b + 13) = 0;                           /* latency */
    EM8(b + 14) = (uint8_t)to; EM8(b + 15) = (uint8_t)(to >> 8);
    if (!cen.map_valid) { for (i = 0; i < 4u; i++) cen.map[i] = 0xFF; cen.map[4] = 0x1F; }   /* all 37 data channels */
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
    EM16(CS_CONN + C_RXWIN) = cen_cfg[CFG_MASTER_RXWIN];
    EM16(CS_CONN + C_PRIO) = 8;
    cn.interval = (uint16_t)(2u * iv); cn.latency = 0; cn.timeout = to; cn.ppm = 0; cn.hop = (uint8_t)hop;
    cen.init_events = 0;
    ble.state = BLE_INITIATING;
    cen_tr(0x01, aa); cen_tr(0x02, hop << 16 | iv);
}

/* advertising replaced: the next scanning or initiating event (adv_schedule calls this in controller mode) */
static void cen_schedule(uint32_t after)
{
    uint32_t next;
    cen.role = 0;
    if (ble.state != BLE_SCANNING && ble.state != BLE_INITIATING) cen_scan_start();
    next = (after + cen_cfg[CFG_SCAN_PERIOD]) & SLOT_MASK;
    if (slot_diff(next, slot_now()) < 3) next = (slot_now() + 4u) & SLOT_MASK;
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

/* an advertising-channel packet heard while scanning or initiating: p = AdvA, then the advertising data */
static void cen_adv_rx(const uint8_t *p, unsigned len, uint16_t ph, uint16_t chass)
{
    unsigned type = ph & 0xFu, txadd = (ph >> 6) & 1u, i, k, slot = CEN_ADV_N, match;
    if (len < 6u || (type != 0u && type != 2u && type != 4u && type != 6u)) return;
    cen.adv_seen++;
    match = cen_name_is(p + 6, len - 6u);
    if (!match && cen.known) { for (k = 0; k < 6u && cen.peer[k] == p[k]; k++) { } match = k == 6u; }
    for (i = 0; i < CEN_ADV_N; i++) {
        for (k = 0; k < 6u && cen.adv[i].addr[k] == p[k]; k++) { }
        if (k == 6u && cen.adv[i].count) { slot = i; break; }
    }
    if (slot == CEN_ADV_N) {                                    /* a new address: the least heard entry goes */
        slot = 0;
        for (i = 1; i < CEN_ADV_N; i++) if (cen.adv[i].count < cen.adv[slot].count) slot = i;
        if (cen.adv[slot].flags & 0x80u && !match) return;     /* (never the controller's) */
        for (k = 0; k < 6u; k++) cen.adv[slot].addr[k] = p[k];
        for (k = 0; k < 8u; k++) cen.adv[slot].name[k] = 0;
        cen.adv[slot].count = 0; cen.adv[slot].flags = 0;
    }
    cen.adv[slot].flags = (uint8_t)((cen.adv[slot].flags & 0x80u) | (match ? 0x80u : 0u) | txadd << 4 | type);
    cen.adv[slot].rssi = (uint8_t)chass; cen.adv[slot].ch = (uint8_t)((chass >> 8) & 0x3Fu);
    if (cen.adv[slot].count < 255u) cen.adv[slot].count++;
    for (i = 6; i + 1u < len; i += 1u + p[i]) {                 /* its name, for the report */
        if (!p[i] || i + 1u + p[i] > len) break;
        if (p[i + 1u] == 0x08u || p[i + 1u] == 0x09u)
            for (k = 0; k < 8u && k + 1u < p[i]; k++) cen.adv[slot].name[k] = p[i + 2u + k];
    }
    if (!(cen.adv[slot].flags & 0x80u)) return;
    cen.target_seen++;
    if (type != 0u || cen.have) return;                         /* connect on its ADV_IND */
    for (k = 0; k < 6u; k++) cen.peer[k] = p[k];
    cen.peer_type = (uint8_t)txadd; cen.peer_rssi = (uint8_t)chass; cen.peer_pdu = (uint8_t)type;
    cen.peer_ch = (uint8_t)((chass >> 8) & 0x3Fu);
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

/* CONNECT_REQ went out in the event that just ended: the connection's first event, inside the transmit window */
static void cen_link_start(void)
{
    uint32_t k = 0, slot, pos, us, flags = cen_cfg[CFG_FLAGS];
    uint32_t off = (flags & CEN_FLAG_HW_OFFSET) ? EM16(CS_SCAN + 0x3Eu) : cen_cfg[CFG_WINOFFSET];
    R32(BLE + 0x1C) |= 1u << 31;                                /* the BLE time now: slot and fine counter */
    while ((R32(BLE + 0x1C) & (1u << 31)) && ++k < 10000u) { }
    slot = R32(BLE + 0x1C) & SLOT_MASK;
    pos = 624u - (R32(BLE + 0x20) & 0x3FFu);
    cen_tr(0x10, slot); cen_tr(0x11, pos);
    cen_tr(0x12, EM16(CS_SCAN + C_SYNC0) | (uint32_t)(EM16(CS_SCAN + C_SYNC1) & 0xFFu) << 16);
    cen_tr(0x13, EM16(CS_SCAN + C_FSYNC));
    cen_tr(0x14, (uint32_t)EM16(CS_SCAN + 0x3Eu) << 8 | (EM16(CS_SCAN + C_MINEVT) & 0xFFu));
    cen_tr(0x15, (uint32_t)EM8(TXBUF(TXD_REQ) + 7) << 16 | EM8(TXBUF(TXD_REQ) + 8) | (uint32_t)EM8(TXBUF(TXD_REQ) + 9) << 8);
    cen_tr(0x16, ev.slot);
    /* from the request's end: 1.25 ms, the window offset, then the aim into the window; swept over attempts */
    us = pos + 1250u + off * 1250u + cen_cfg[CFG_AIM] + (uint32_t)cen.attempt * cen_cfg[CFG_SWEEP];
    us = us >= cen_cfg[CFG_IRQ_DELAY] ? us - cen_cfg[CFG_IRQ_DELAY] : 0u;
    cn.base = (slot + us / 625u) & SLOT_MASK; cn.fine = (uint16_t)(us % 625u);
    cn.evt = 0; cn.since_rx = 0; cn.upd = 0; cn.map_upd = 0; cn.version_sent = 0; cn.ever_rx = 0; cn.got_rx = 0;
    cn.since_sync = 0; cn.tw_us = 0; cn.unmapped = 0;
    try_.err0 = ble.rx_err; try_.none0 = ble.rx_none; try_.ok0 = ble.rx_ok; try_.miss0 = ble.missed; try_.late0 = ble.late;
    tx_reset();
    cccd[0] = cccd[1] = 0; ble.midi_notify = 0;
    cen.role = 1; cen.att = CEN_ATT_IDLE; cen.att_error = 0; cen.attempt++; cen.req_sent++;
    cen.midi_handle = cen.cccd_handle = 0;
    for (k = 0; k < 37u; k++) cen.ch_n[k] = cen.ch_ok[k] = 0;
    cen.ch_events = 0; cen.map_pending = 0;
    cen.early[0] = cen.early[1] = cen.early[2] = cen.early[3] = 0;
    ble.state = BLE_CONNECTED; ble.connects++; ble.first_synced = 0; ble.interval = cn.interval;
    cen_tr(0x17, cn.base); cen_tr(0x18, cn.fine);
    cen_conn_schedule(cn.base);
}

/* a scanning or initiating event ended (its packets already handled) */
static void cen_event_end(uint32_t fin)
{
    if (ble.state == BLE_INITIATING) {
        cen_tr(0x20, (uint32_t)EM16(TXD(TXD_REQ)) << 8 | (cen.init_events & 0xFFu));
        if (EM16(TXD(TXD_REQ)) & 0x8000u) { cen_link_start(); return; }
        if (++cen.init_events > 150u) cen_scan_start();         /* it stopped advertising: look again */
    } else if (cen.have && !(cen_cfg[CFG_FLAGS] & CEN_FLAG_NO_CONNECT)) cen_init_start();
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

/* ATT as a client: the controller's answers and notifications (att()'s default case) */
static void cen_att(const uint8_t *p, unsigned len)
{
    unsigned i;
    if (!cen.role || !len) return;
    if (p[0] == 0x1B) {                                         /* handle value notification */
        if (len > 3u && u16(p + 1) == cen.midi_handle) { cen.notifications++; midi_in(p + 3, len - 3u); }
        return;
    }
    if (p[0] == 0x1D) { uint8_t c = 0x1E; l2cap_send(4, &c, 1); return; }   /* indication: confirmed */
    cen_tr(0x30, (uint32_t)cen.att << 16 | (uint32_t)p[0] << 8 | (len > 4u ? p[4] : 0u));
    if (p[0] == 0x01) { cen.att_error = len > 4u ? p[4] : 0xFFu; cen.att = CEN_ATT_FAILED; return; }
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
        cen.att = CEN_ATT_READY; cen.links++; cen.attempt = 0; cen.known = 1; cen.fails = 0; return;
    default: return;
    }
    cen_att_send();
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

/* The central chooses the channels. Wi-Fi and other 2.4 GHz traffic leave some of them rarely answered (measured
 * with a Chocolate against the pedal: a few never, a third under 50 %): after each window, while under 85 % of the
 * events were answered, the channels answered less than 40 % of the time leave the map (LL_CHANNEL_MAP_IND). */
static void cen_map_review(void)
{
    uint8_t m[5], r[8];
    unsigned i, n = 0, ok = 0, left, changed = 0;
    for (i = 0; i < 37u; i++) { n += cen.ch_n[i]; ok += cen.ch_ok[i]; }
    for (i = 0; i < 5u; i++) m[i] = cn.map[i];
    left = map_count(m);
    if (n && ok * 100u < n * 85u && !(cen_cfg[CFG_FLAGS] & CEN_FLAG_FIXED_MAP))
        for (i = 0; i < 37u && left > CEN_MAP_MIN; i++)
            if ((m[i >> 3] & (1u << (i & 7u))) && cen.ch_n[i] >= 8u && cen.ch_ok[i] * 5u < cen.ch_n[i] * 2u) {
                m[i >> 3] &= (uint8_t)~(1u << (i & 7u)); left--; changed = 1;
            }
    cen_tr(0x50, n << 12 | ok);
    for (i = 0; i < 37u; i++) cen.ch_n[i] = cen.ch_ok[i] = 0;
    cen.ch_events = 0;
    if (!changed) return;
    cen.map_instant = (uint16_t)(cn.evt + 24u);                 /* far enough for the request to arrive, repeats included */
    r[0] = 0x01; for (i = 0; i < 5u; i++) r[1 + i] = cen.new_map[i] = m[i];
    r[6] = (uint8_t)cen.map_instant; r[7] = (uint8_t)(cen.map_instant >> 8);
    send(3, r, 8);
    cen.map_pending = 1; cen.map_changes++;
    cen_tr(0x51, (uint32_t)m[0] | (uint32_t)m[1] << 8 | (uint32_t)m[2] << 16); cen_tr(0x52, (uint32_t)m[3] | (uint32_t)m[4] << 8 | left << 16);
}

/* the central's connection event ended: the next one an interval on, on our own clock */
static void cen_after_event(int ran)
{
    uint32_t off;
    if (cn.evt < 6u) {
        try_.ch[cn.evt] = (uint8_t)(EM16(CS_CONN + C_HOP) & 0x3Fu);
        try_.fs[cn.evt] = (uint8_t)((ran ? 1u : 0u) | ((EM16(CS_CONN + C_FSYNC) & 0x8000u) ? 2u : 0u) | (cn.got_rx ? 4u : 0u));
        cen_tr(0x40 + cn.evt, (uint32_t)try_.fs[cn.evt] << 21 | (uint32_t)try_.ch[cn.evt] << 15 | (EM16(CS_CONN + C_FSYNC) & 0x7FFFu));
    }
    if (cn.evt < 128u && ran && cn.got_rx) cen.early[cn.evt >> 5] |= 1u << (cn.evt & 31u);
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
    if (cen.map_pending && (uint16_t)(cn.evt - cen.map_instant) < 0x8000u) {   /* the new map, from this event on */
        unsigned i;
        for (i = 0; i < 5u; i++) cn.map[i] = cen.map[i] = cen.new_map[i];
        set_map(cn.map); cen.map_valid = 1; cen.map_pending = 0;
    }
    if (cen.att == CEN_ATT_READY && !cen.map_pending && cen.ch_events >= CEN_MAP_WINDOW) cen_map_review();
    if ((uint32_t)cn.since_rx * cn.interval * 625u >= (uint32_t)cn.timeout * 10000u) { cen.link_lost++; conn_end(0x08); return; }
    if (cn.ever_rx && cen.att == CEN_ATT_IDLE) { cen.att = CEN_ATT_SERVICE; cen_att_send(); }
    if ((cen_cfg[CFG_FLAGS] & CEN_FLAG_EMPTY_TX) && !lst_n && !txq_n) {   /* something to open the next event with */
        EM16(TXD(TXD_EMPTY) + 2) = 1u; EM16(TXD(TXD_EMPTY) + 4) = 0; EM16(TXD(TXD_EMPTY) + 6) = 0;
        empty_busy |= 1u; chain_add(TXD_EMPTY);
    }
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

/* 7E 23: Bluetooth status and development access (firmware/controller/media_io.c).
 * [sub]: 0 status; 1 [mode] set the mode, not saved; 2 [space][lo][hi][n] read (0 exchange memory bytes,
 * 1 BLE core words, 2 BT core words); 3 [space][lo][hi][b0..b3] write (exchange memory: 16 bits);
 * 4 [index][lo][hi] set a tuning value; 5 [from lo][from hi] the trace; 6 [index] an advertiser heard;
 * 7 the link's first events; 8 restart the core. */
unsigned frost_ble_host(const uint8_t *q, unsigned n, uint8_t *p, unsigned max)
{
    unsigned sub = n > 2u ? q[2] : 0u, i, k = 3, off = n > 5u ? (unsigned)(q[4] | q[5] << 8) : 0u;
    uint32_t w[18];
    if (max < 96u) return 0;
    p[0] = 0x7e; p[1] = 0x23; p[2] = (uint8_t)sub;
    switch (sub) {
    case 1:
        if (n < 4u || q[3] > FROST_BLE_CONTROLLER) return 0;
        gp5_bt_set_enabled(q[3]);
        /* fall through */
    case 0:
        w[0] = frost_ble_mode | ble.state << 8 | (uint32_t)cen.role << 16 | (uint32_t)cen.att << 24;
        w[1] = ble.events; w[2] = ble.rx_ok; w[3] = ble.rx_err; w[4] = ble.late; w[5] = ble.errors;
        w[6] = ble.connects; w[7] = ble.disconnects | (uint32_t)ble.last_reason << 24; w[8] = ble.midi_rx;
        w[9] = cen.adv_seen; w[10] = cen.target_seen; w[11] = cen.req_sent; w[12] = cen.links;
        w[13] = ble.ll_rx; w[14] = ble.att_rx; w[15] = ble.tx_ok; w[16] = ble.rx_none; w[17] = cen.trace_n;
        for (i = 0; i < 18u; i++) { p[k++] = (uint8_t)w[i]; p[k++] = (uint8_t)(w[i] >> 8); p[k++] = (uint8_t)(w[i] >> 16); p[k++] = (uint8_t)(w[i] >> 24); }
        for (i = 0; i < 6u; i++) p[k++] = cen.peer[i];
        p[k++] = cen.peer_type; p[k++] = cen.peer_rssi; p[k++] = (uint8_t)(cen.have | cen.peer_ch << 1); p[k++] = cen.att_error;
        p[k++] = (uint8_t)cen.midi_handle; p[k++] = (uint8_t)cen.cccd_handle; p[k++] = (uint8_t)cen.attempt; p[k++] = (uint8_t)cen.notifications;
        p[k++] = (uint8_t)cen.err_type; p[k++] = (uint8_t)(cen.err_type >> 8);
        p[k++] = (uint8_t)cen.recoveries;
        return k;
    case 2: {
        unsigned space = n > 3u ? q[3] : 0u, count = n > 6u ? q[6] : 0u;
        if (space == 0u) {
            if (count > 80u || off + count > EM_SIZE) return 0;
            for (i = 0; i < count; i++) p[k++] = EM8(off + i);
        } else {
            if (space > 2u || count > 20u || (off & 3u) || off + 4u * count > 0x200u) return 0;
            for (i = 0; i < count; i++) {
                uint32_t v = R32((space == 1u ? BLE : BT) + off + 4u * i);
                p[k++] = (uint8_t)v; p[k++] = (uint8_t)(v >> 8); p[k++] = (uint8_t)(v >> 16); p[k++] = (uint8_t)(v >> 24);
            }
        }
        return k;
    }
    case 3: {
        unsigned space = n > 3u ? q[3] : 0u;
        uint32_t v;
        if (n < 10u) return 0;
        v = (uint32_t)q[6] | (uint32_t)q[7] << 8 | (uint32_t)q[8] << 16 | (uint32_t)q[9] << 24;
        if (space == 0u) { if ((off & 1u) || off + 2u > EM_SIZE) return 0; EM16(off) = (uint16_t)v; }
        else { if (space > 2u || (off & 3u) || off + 4u > 0x200u) return 0; R32((space == 1u ? BLE : BT) + off) = v; }
        return k;
    }
    case 4:
        if (n < 6u || q[3] >= CFG_N) return 0;
        cen_cfg[q[3]] = (uint16_t)off;
        for (i = 0; i < CFG_N; i++) { p[k++] = (uint8_t)cen_cfg[i]; p[k++] = (uint8_t)(cen_cfg[i] >> 8); }
        return k;
    case 5: {
        uint32_t from = n > 4u ? (uint32_t)(q[3] | q[4] << 8) : 0u, total = cen.trace_n;
        uint32_t first = total > CEN_TRACE_N ? total - CEN_TRACE_N : 0u;
        if (from < (first & 0xFFFFu) && total <= 0xFFFFu) from = first;
        p[k++] = (uint8_t)from; p[k++] = (uint8_t)(from >> 8); p[k++] = (uint8_t)total; p[k++] = (uint8_t)(total >> 8);
        for (i = 0; i < 22u && from + i < (total & 0xFFFFu); i++) {
            uint32_t v = cen.trace[(from + i) % CEN_TRACE_N];
            p[k++] = (uint8_t)v; p[k++] = (uint8_t)(v >> 8); p[k++] = (uint8_t)(v >> 16); p[k++] = (uint8_t)(v >> 24);
        }
        return k;
    }
    case 6:
        if (n < 4u || q[3] >= CEN_ADV_N) return 0;
        for (i = 0; i < 6u; i++) p[k++] = cen.adv[q[3]].addr[i];
        p[k++] = cen.adv[q[3]].flags; p[k++] = cen.adv[q[3]].rssi; p[k++] = cen.adv[q[3]].ch; p[k++] = cen.adv[q[3]].count;
        for (i = 0; i < 8u; i++) p[k++] = cen.adv[q[3]].name[i];
        return k;
    case 7:
        for (i = 0; i < 4u; i++) { p[k++] = (uint8_t)cen.early[i]; p[k++] = (uint8_t)(cen.early[i] >> 8); p[k++] = (uint8_t)(cen.early[i] >> 16); p[k++] = (uint8_t)(cen.early[i] >> 24); }
        p[k++] = (uint8_t)cn.evt; p[k++] = (uint8_t)(cn.evt >> 8);
        p[k++] = (uint8_t)ble.synced; p[k++] = (uint8_t)(ble.synced >> 8); p[k++] = (uint8_t)(ble.synced >> 16); p[k++] = (uint8_t)(ble.synced >> 24);
        p[k++] = (uint8_t)ble.missed; p[k++] = (uint8_t)(ble.missed >> 8); p[k++] = (uint8_t)(ble.missed >> 16); p[k++] = (uint8_t)(ble.missed >> 24);
        for (i = 0; i < 5u; i++) p[k++] = cn.map[i];
        p[k++] = (uint8_t)cen.map_changes; p[k++] = cen.known; p[k++] = (uint8_t)map_count(cn.map);
        return k;
    case 8:                                                     /* restart the core, same mode */
        cen_recover();
        return k;
    default: return 0;
    }
}

#endif
