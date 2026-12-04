"""Backport the locked OpenGP5 1.0 USB/BLE drivers onto Frost's base platform.

The two source pins stay independent: Frost keeps its UART/storage/recovery
adaptations and its single SPI/IR IRQ. No device access or generated source
is stored in the product checkout.
"""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

ROOT=Path(__file__).resolve().parents[1]
FILES=('usb_audio.c','usb_audio.h','usb_resample.h','usb_midi.c','usb_midi.h',
       'hal/usb.c','hal/usb.h','proto.c','proto.h','gp5_log.c',
       'bt/radio.c','bt/radio.h','bt/ble.c','bt/ble.h','bt/gp5_bt.c')

def validate(source):
    source=source.resolve()
    lock=json.loads((ROOT/'dependencies.lock.json').read_text())['OpenGP5Media']
    revision=subprocess.check_output(['git','-C',str(source),'rev-parse','HEAD'],text=True).strip()
    if revision!=lock['commit']:raise ValueError('Media source differs from dependencies.lock.json')
    if subprocess.check_output(['git','-C',str(source),'status','--porcelain'],text=True).strip():
        raise ValueError('Use a clean pinned OpenGP5 media checkout')
    return source,revision

def replace(s,old,new):
    if s.count(old)!=1:raise ValueError('Media integration anchor mismatch: '+old[:100])
    return s.replace(old,new)

def apply(stage,source):
    source,revision=validate(source)
    app=stage/'platform/nds32';up=source/'platform/nds32'
    hashes={}
    for name in FILES:
        original=(up/name).read_bytes();hashes[name]=hashlib.sha256(original).hexdigest()
        p=app/name;p.parent.mkdir(parents=True,exist_ok=True)
        s=original.decode('utf-8').replace('\r\n','\n')
        # The base linker has ample ordinary RAM but no .lowram region.
        s=s.replace('#define LOWRAM __attribute__((section(".lowram")))','#define LOWRAM')
        if name=='usb_midi.c':
            s=replace(s,'"OpenGP5", "OpenGP5", USB_SERIAL, 0, "OpenGP5 MIDI"',
                      '"Frost", "GP-5 Open FW", "F144", 0, "Frost MIDI"')
        if name=='bt/gp5_bt.c':
            s=replace(s,"0x08, 0x09, 'O', 'p', 'e', 'n', 'G', 'P', '5'", "0x06, 0x09, 'F', 'r', 'o', 's', 't'")
            s=s.replace('advertising as OpenGP5','advertising as Frost')
        if name=='bt/ble.h':
            s=replace(s,'void ble_poll(void);','void gp5_bt_set_enabled(int on);\nvoid ble_poll(void);')
            # Controller mode (media_ble_central.inc): scanning and initiating follow the upstream states.
            s=replace(s,'BLE_CONNECTED = 2 };','BLE_CONNECTED = 2, BLE_SCANNING = 3, BLE_INITIATING = 4 };')
        if name=='bt/radio.c':
            # Range: stock Valeton V1.0.6 (@0x842fa) ends with radio register 0x32 bit 4 set, bit 3 clear (0x13)
            s=replace(s,'    rf_wr(0x32, 0x001B);\n    R16(0x4000C898u) = 0x018C;\n',
                '    rf_wr(0x32, 0x001B);\n    R16(0x4000C898u) = 0x018C;\n    rf_wr(0x32, (uint16_t)((rf_rd(0x32) | 0x10u) & ~0x08u));\n')
        if name=='bt/ble.c':
            # Range: the modem as stock Valeton V1.0.6 sets it (rf_init @0x8464e..0x846ec), except MDM_C+0x04 (no
            # difference measured at 1.5 m); with OpenGP5's SDK values the link to a Chocolate at 1.5 m drops in seconds
            s=replace(s,'    R32(MDM_B + 0x844) = 0x37;\n','    R32(MDM_B + 0x840) = 0x40B0u;\n    R32(MDM_B + 0x844) = 0x37;\n')
            s=replace(s,'R32(MDM_C + 0x40) = 0x41;','R32(MDM_C + 0x40) = 0x48;')
            s=replace(s,'    R32(MDM_C + 0x04) = 0x50C0;\n','    R32(MDM_C + 0x04) = 0x50C0;\n    R32(MDM_C + 0x08) = 0x3949;\n')
            s=replace(s,'int ble_start(const uint8_t addr[6]',
                'static unsigned frost_ble_ready;\nint ble_start(const uint8_t addr[6]')
            # Initialize RF before audio starts, but wait for saved settings
            # before scheduling advertising. ON/OFF never calls radio_start.
            s=replace(s,'BIT_SET(BLE + 0x00, 1u << 8, 1u << 8);',
                'BIT_SET(BLE + 0x00, 1u << 8, 0);')
            s=replace(s,'    ble.state = BLE_ADVERTISING;\n    adv_schedule(slot_now());\n    return 0;',
                '    ble.state = BLE_OFF;\n    frost_ble_ready = 1;\n    return 0;')
            s=replace(s,'void ble_poll(void) {',
                '#include "media_ble_central.inc"\n#include "media_bluetooth.inc"\nvoid ble_poll(void) {')
            # Controller mode: the central role's hooks. Its state and prototypes come before the event
            # code; advertising's schedule becomes the scan's, and the connection's events its own.
            s=replace(s,'static uint32_t adv_next;',
                '#define FROST_BLE_CENTRAL_DECLARATIONS\n#include "media_ble_central.inc"\n#undef FROST_BLE_CENTRAL_DECLARATIONS\nstatic uint32_t adv_next;')
            s=replace(s,'static void adv_schedule(uint32_t after)\n{\n',
                'static void adv_schedule(uint32_t after)\n{\n    if (frost_ble_mode >= FROST_BLE_CONTROLLER) { cen_schedule(after); return; }\n')
            s=replace(s,'static void conn_after_event(int ran)\n{\n    uint32_t n, start;\n',
                'static void conn_after_event(int ran)\n{\n    uint32_t n, start;\n    if (cen.role) { cen_after_event(ran); return; }\n')
            s=replace(s,'        if (ble.state == BLE_ADVERTISING) {\n            if ((ph & 0xFu) == 5u && len >= 34u) {',
                '        if (ble.state >= BLE_SCANNING) { if (!(stat & 1u)) cen_adv_rx(buf, len, ph); }\n        else if (ble.state == BLE_ADVERTISING) {\n            if ((ph & 0xFu) == 5u && len >= 34u) {')
            s=replace(s,'    else if (was == BLE_ADVERTISING && ble.state == BLE_ADVERTISING && !ev.pending) adv_schedule(fin);',
                '    else if (was == BLE_ADVERTISING && ble.state == BLE_ADVERTISING && !ev.pending) adv_schedule(fin);\n    else if (was >= BLE_SCANNING && ble.state >= BLE_SCANNING && !ev.pending) cen_event_end(fin);')
            # A scheduling error (BLE + 0x60 bits 4..7) halts the core for good: the main loop restarts it.
            s=replace(s,'    plog(0x82, (uint32_t)p[0] << 16 | (len > 1 ? p[1] : 0) << 8 | len);   /* debug: LL control in: opcode, 2nd byte, length */',
                '    for (unsigned j = 0; j < 4u; j++) cen.dbg_last_ll[j] = j < len ? p[j] : 0;\n    if (cen.role && cen_ll(p, len)) return;')
            s=replace(s,'        if (stat & 0x1Eu) { ble.rx_err++; continue; }',
                '        if (cen.role && cen.att == CEN_ATT_READY && (ph >> 8) && ((ph & 3u) != 1u || (ph >> 8))) { uint8_t *e = cen.dbg_ring[cen.dbg_ring_n++ % 16u]; e[0] = (uint8_t)stat; e[1] = (uint8_t)ph; e[2] = (uint8_t)(ph >> 8); for (unsigned j = 0; j < 5u; j++) e[3 + j] = buf[j]; }\n        if (stat & 0x10u) cen.mic_err++;\n        if (cen.role) { for (unsigned j = 0; j < 7u; j++) if (stat & (1u << j)) cen.dbg_stat[j]++; if (!(stat & 0x7Fu)) cen.dbg_stat[7]++; }\n        if (stat & 0x1Eu) { ble.rx_err++; continue; }')
            s=replace(s,'    if (plen > len - 4u) return;                                /* fragmented: not with a 23-byte MTU */',
                '    if (plen > len - 4u) return;                                /* fragmented: not with a 23-byte MTU */\n    if (cen.role && cid != 4 && cen_l2cap(cid, p + 4, plen)) return;')
            s=replace(s,'    if (lst_n && lst[lst_n - 1u] < TXD_EMPTY && empty_busy != 3u) {',
                '    if (lst_n && lst[lst_n - 1u] < TXD_EMPTY && empty_busy != 3u && !(cen.role && (cen.dbg_cfg[7] & 8u) && (EM16(CS_CONN + C_LINK) & 0x200u))) {')
            # Encryption done in software as the central: four more octets (the MIC) per PDU.
            s=replace(s,'static struct { uint8_t len, llid, data[27]; } txq[TXQ];','static struct { uint8_t len, llid, data[31]; } txq[TXQ];')
            s=replace(s,'    for (unsigned k = 0; k < len; k++) txq[i].data[k] = d[k];\n    txq_n++;',
                '    for (unsigned k = 0; k < len; k++) txq[i].data[k] = d[k];\n    if (cen.role && cen.sw_tx && len) { (void)ble_ccm(cen.sk, cen.tx_ctr++, cen.tx_dir, cen.iv, llid, txq[i].data, len, txq[i].data + len, 0); txq[i].len = (uint8_t)(len + 4u); }\n    txq_n++;')
            s=replace(s,'        } else if (len) {\n            if ((ph & 3u) == 3u) ll_ctrl(buf, len);',
                '        } else if (len) {\n            if (cen.role && cen.sw_rx) { unsigned n = len; if (!cen_rx_decrypt(buf, &n, ph)) continue; len = (uint16_t)n; }\n            if ((ph & 3u) == 3u) ll_ctrl(buf, len);')
            s=replace(s,'    if (st & (1u << 5)) ble.errors++;',
                '    if (st & (1u << 5)) { uint32_t e = R32(BLE + 0x60); ble.errors++; cen.errors |= (uint16_t)e; if (e & 0xF0u) cen.fault = 1; }')
            s=replace(s,'        return;                                                 /* commands, confirmations: nothing to answer */',
                '        cen_att(p, len); return;                                /* a client\'s answers; commands, confirmations */')
            s=replace(s,'    if (ble.state == BLE_ADVERTISING) {\n        /* advertising whose events stopped',
                '    if (ble.state == BLE_ADVERTISING || ble.state >= BLE_SCANNING) {\n        /* advertising whose events stopped')
            s=replace(s,'        if (ble.state == BLE_ADVERTISING && ble.events == seen) {',
                '        if ((ble.state == BLE_ADVERTISING || ble.state >= BLE_SCANNING) && ble.events == seen) {')
            s=replace(s,'    uint32_t now = gp5_ms(), on;',
                '    uint32_t now = gp5_ms(), on;\n    if (ble.state == BLE_OFF) return;\n    if (cen.fault) { cen_recover(); return; }')
            s=replace(s,'    tr(0x10 | was, st);',
                '    if (was == BLE_OFF) return;\n    tr(0x10 | was, st);')
            s=replace(s,'    tr(0x20, st);',
                '    if (ble.state == BLE_OFF) return;\n    tr(0x20, st);')
        if name=='proto.c':
            # A USB SysEx and a BLE SysEx may be interleaved. Their parser
            # storage must remain separate while replies follow proto_port.
            s=replace(s,'static uint8_t nib[2 * (4 + PROTO_REQ_MAX)];',
                      'static uint8_t port_nib[2][2 * (4 + PROTO_REQ_MAX)];\n#define nib port_nib[proto_port]')
            s=replace(s,'static unsigned nnib;', 'static unsigned port_nnib[2];\n#define nnib port_nnib[proto_port]')
            s=replace(s,'static uint8_t in_frame;', 'static uint8_t port_in_frame[2];\n#define in_frame port_in_frame[proto_port]')
            s=replace(s,'        proto_reply(0x01, 0, ack, 3);',
                      '        if (proto_port) return PROTO_NONE; /* flashing is USB-only */\n        proto_reply(0x01, 0, ack, 3);')
        p.write_text(s,encoding='utf-8',newline='\n')
    shutil.copy2(source/'platform/dsp/gp5_fmt.h',app/'gp5_fmt.h')
    # Add only the API declarations the imported drivers use. Frost's own
    # firmware API and defaults remain those of the base platform.
    p=app/'gp5_firmware.h';s=p.read_text();s+='''
#ifndef FROST_MEDIA_PLATFORM_API
#define FROST_MEDIA_PLATFORM_API
#define GP5_SAMPLE_RATE 44100u
#define GP5_BLOCK 64u
#define GP5_CTL_MHZ 288u
void gp5_log(const char *,...);
void gp5_bt_start(void);
void ble_poll(void);
uint32_t gp5_ms(void);
#endif
''';p.write_text(s,newline='\n')
    p=app/'dsp_ctl.h';s=p.read_text();s+='\nextern volatile uint8_t dsp_ctl_direct_off;\n';p.write_text(s,newline='\n')
    p=app/'main.c';s=p.read_text()
    s=replace(s,'#include "led.h"', '#include "led.h"\n#include "usb_audio.h"')
    s=replace(s,'    int dsp_show = 0, host_asked, status = 0;',
              '    unsigned asked_port=0;\n    int dsp_show = 0, host_asked, status = 0;')
    s=replace(s,'        n = usb_midi_read(mbuf);\n        host_asked = 0;',
              '        usb_audio_poll();ble_poll();\n        host_asked = 0;\n        for(unsigned port=0;port<2u;++port){\n        proto_port=(uint8_t)port;\n        n=port?gp5_midi_port_read(mbuf,sizeof mbuf):usb_midi_read(mbuf);')
    s=replace(s,'if (proto_req[1] == 0x00) host_asked = 1;',
              'if (proto_req[1] == 0x00) { host_asked = 1;asked_port=port; }')
    s=replace(s,'        dsp_link_poll();', '        }\n        proto_port=0;\n        dsp_link_poll();')
    s=replace(s,'                proto_reply(0x01, 0, pl, 7);',
              '                proto_port=(uint8_t)asked_port;proto_reply(0x01, 0, pl, 7);proto_port=0;')
    # Start radio after the tick and interrupt mask, before the DSP/IR link
    # starts. It calibrates for about 1.1 s; never inside the audio callback.
    s=replace(s,'    usb_midi_init();','    gp5_bt_start();\n    usb_midi_init();')
    p.write_text(s,newline='\n')
    p=app/'start/irq.c';s=p.read_text();s=replace(s,'extern void Timer2Interrupt(void);',
        'extern void gp5_usb_irq(void);\nextern void gp5_bt_irq(void);\nextern void gp5_ble_irq(void);\nextern void Timer2Interrupt(void);')
    s=replace(s,'    [GP5_IRQ_TIMER2] = H(Timer2Interrupt),',
        '    [GP5_IRQ_TIMER2] = H(Timer2Interrupt),\n    [GP5_IRQ_USB] = H(gp5_usb_irq),\n    [18] = H(gp5_bt_irq),\n    [19] = H(gp5_ble_irq),')
    p.write_text(s,newline='\n')
    p=app/'build.sh';s=p.read_text();s=replace(s,'# Platform (start-up,',
        'CF="$CF -DFROST_USB_AUDIO=1 -DGP5_USB_AUDIO=1 -DGP5_USB_PLAY_AT=166u -DGP5_USB_REC_AT=166u"\n\n# Platform (start-up,')
    s=replace(s,'"$APP/main.c"', '"$APP/usb_audio.c" "$APP/gp5_log.c" "$APP/bt/radio.c" "$APP/bt/ble.c" "$APP/bt/gp5_bt.c" "$APP/main.c"')
    p.write_text(s,newline='\n')
    p=stage/'platform/dsp/responder.c';p.write_text('#define FROST_USB_AUDIO 1\n'+p.read_text(),newline='\n')
    p=stage/'firmwares/frost/nds32/firmware.c';p.write_text('#define FROST_USB_AUDIO 1\n'+p.read_text(),newline='\n')
    return dict(commit=revision,source_sha256=hashes,usb_audio='stereo-16bit-44100',bluetooth='BLE-MIDI',
                recording='post-effects/pre-master/pre-playback',physical_validation=False)
