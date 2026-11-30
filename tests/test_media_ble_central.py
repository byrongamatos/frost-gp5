"""Controller mode: Frost as the BLE central for a controller that only advertises (M-VAVE Chocolate)."""
import ctypes as ct
import os
from pathlib import Path
import struct
import sys
import unittest
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from host import build
import probe_ble

ADDR=bytes([0x62,0x23,0xB8,0x17,0xE0,0xB2])             # as on air: least significant byte first
ADV=ADDR+bytes([2,1,6,3,3,0x12,0x18])                    # flags, the HID service: no name
RSP=ADDR+bytes([9,9])+b'FootCtrl'
CS0,CS1,TXD0,TXBUF0=0x0B6,0x110,0x22A,0x39A
STATE,HAVE,ROLE,ATT,SLOT,SCS,BASE,FINE,INTERVAL,TIMEOUT,HOP,ENDED,REASON,KNOWN,MAPVALID,PENDING,INSTANT=0,1,2,3,4,5,7,8,9,10,11,12,13,14,15,16,17
EVT,CONNECTS,LINKS,NOTES,MODECALLS,LASTMODE,RECOVERIES,MIDIH,CCCDH,SYNCED,MISSED,TARGET,ADVS,CHANNELS=19,20,21,22,23,24,25,26,27,28,29,30,31,32

class CentralTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib=ct.CDLL(str(build(ROOT/('build/media_ble_central.dll' if os.name=='nt' else 'build/media_ble_central.so'),ROOT/'tests/media_ble_central_host.c')))
        cls.lib.aa_ok.argtypes=[ct.c_uint32]
    def setUp(self):self.lib.reset()
    def g(self,i):return self.lib.get(i)
    def sent(self):
        out=[]
        for i in range(self.lib.sent_count()):
            b=ct.create_string_buffer(32);v=self.lib.sent_at(i,b);out.append((v>>8,b.raw[:v&255]))
        return out
    def found(self):
        c=self.lib;c.start();c.advert(ADV,len(ADV),0x00);c.advert(RSP,len(RSP),0x04);c.event_end()
    def linked(self,offset=3):
        c=self.lib;self.found();c.request_sent(2000,624-100,offset)
    def discovered(self):
        c=self.lib;self.linked();c.link_event(1,1);c.clear_sent()
        c.att_in(bytes([0x07,0x70,0,0x73,0]),5)
        c.att_in(bytes([0x09,21,0x71,0,0x16,0x72,0])+bytes([0xF3,0x6B,0x10,0x9D,0x66,0xF2,0xA9,0xA1,0x12,0x41,0x68,0x38,0xDB,0xE5,0x72,0x77]),23)
        c.att_in(bytes([0x05,1,0x73,0,0x02,0x29]),6)
        c.att_in(bytes([0x13]),1)

    def test_access_address_rules(self):
        ok=self.lib.aa_ok
        for bad in (0x8E89BED6,0x8E89BED7,0x8E89BEDE,0xAAAAAAAA,0x12121212,0x0000FFFF,0x7F00AA55,0x00555555,0x01020304):
            self.assertFalse(ok(bad),hex(bad))
        for good in (0x50654A3B,0xAF9A8D71,0x71764129):
            self.assertTrue(ok(good),hex(good))

    def test_name_is_found_in_advertising_data_only_when_well_formed(self):
        n=self.lib.name_is
        self.assertTrue(n(bytes([9,9])+b'FootCtrl',10))
        self.assertTrue(n(bytes([2,1,6,13,8])+b'FootCtrlPlus',18))
        self.assertFalse(n(bytes([8,9])+b'FootCtr',9))
        self.assertFalse(n(bytes([6,9])+b'Frost',7))
        self.assertFalse(n(bytes([9,0xFF])+b'FootCtrl',10))
        self.assertFalse(n(bytes([20,9])+b'FootCtrl',10))          # a length past the packet's end
        self.assertFalse(n(bytes([0,9])+b'FootCtrl',10))

    def test_scans_actively_until_the_named_controller_answers(self):
        c=self.lib;c.start()
        self.assertEqual((self.g(STATE),c.em16(CS1)),(3,0xF009))
        self.assertEqual((c.em16(CS1+0x14),c.em16(CS1+0x16),c.em16(TXD0+2)),(0x8010,TXD0,3|1<<6|12<<8))
        self.assertEqual((self.g(SCS),self.g(SLOT)),(CS1,1020))
        c.advert(ADV,len(ADV),0x00);self.assertEqual(self.g(HAVE),0)       # no name in its ADV_IND
        other=bytes([9,8,7,6,5,4,9,9])+b'Spark 40';c.advert(other,len(other),0x04);self.assertEqual(self.g(HAVE),0)
        c.advert(RSP,len(RSP),0x04);self.assertEqual((self.g(HAVE),self.g(TARGET),self.g(ADVS)),(1,1,3))

    def test_connect_request_and_central_control_structure(self):
        c=self.lib;self.found()
        self.assertEqual((self.g(STATE),c.em16(CS1)),(4,0xF00F))
        self.assertEqual([c.em16(CS1+0x26+2*i) for i in range(4)],[0x2362,0x17B8,0xB2E0,0])
        self.assertEqual((c.em16(CS1+0x18),c.em16(CS1+0x16),c.em16(TXD0)),(10,TXD0,0))
        self.assertEqual(c.em16(TXD0+2),5|1<<6|34<<8)                     # CONNECT_REQ, our address random, its public
        d=bytes(c.em8(TXBUF0+i) for i in range(22))
        aa,=struct.unpack_from('<I',d,0);crc=d[4]|d[5]<<8|d[6]<<16
        self.assertTrue(c.aa_ok(aa))
        self.assertEqual((d[7],d[8:10],d[10:12],d[12:14],d[14:16],d[16:21]),(8,b'\0\0',b'\x0c\0',b'\0\0',b'\xc8\0',b'\xff\xff\xff\xff\x1f'))
        self.assertTrue(5<=d[21]<=16)
        self.assertEqual((c.em16(CS0),c.em16(CS0+0x06)|c.em16(CS0+0x08)<<16,c.em16(CS0+0x0A)|c.em16(CS0+0x0C)<<16),(2,aa,crc))
        self.assertEqual((c.em16(CS0+0x10),self.g(INTERVAL),self.g(TIMEOUT),self.g(HOP)),(0x8000|d[21]<<8,24,200,d[21]))

    def test_random_address_controller_sets_the_request_header_bit(self):
        c=self.lib;c.start();c.advert(RSP,len(RSP),0x44);c.event_end()
        self.assertEqual((c.em16(CS1+0x2C),c.em16(TXD0+2)),(1,5|1<<6|1<<7|34<<8))

    def test_first_event_is_inside_the_transmit_window_the_core_reported(self):
        c=self.lib;self.linked(offset=3)
        # 100 us into slot 2000; + 1.25 ms + 3 x 1.25 ms + 1.25 ms aim - 60 us = 6290 us later: 10 slots and 40 us
        self.assertEqual((self.g(STATE),self.g(ROLE),self.g(BASE),self.g(FINE)),(2,1,2010,40))
        self.assertEqual((self.g(SCS),self.g(SLOT),c.em16(CS0+0x02),self.g(CONNECTS)),(CS0,2010,40,1))

    def test_initiating_gives_up_and_scans_again_when_the_controller_went_quiet(self):
        c=self.lib;self.found()
        for _ in range(151):c.event_end()
        self.assertEqual((self.g(STATE),self.g(HAVE),c.em16(CS1)),(3,0,0xF009))

    def test_discovery_subscribes_then_notifications_reach_midi(self):
        c=self.lib;self.linked()
        note=bytes([0x1B,0x72,0,0xAB,0xE2,0xC0,0x02])
        c.att_in(note,len(note));self.assertEqual(self.g(NOTES),0)       # not before the discovery is done
        c.link_event(1,1)
        self.assertEqual(self.sent(),[(4,bytes([0x06,1,0,0xFF,0xFF,0x00,0x28,0x00,0xC7,0xC4,0x4E,0xE3,0x6C,0x51,0xA7,0x33,0x4B,0xE8,0xED,0x5A,0x0E,0xB8,0x03]))])
        c.clear_sent();c.att_in(bytes([0x07,0x70,0,0x73,0]),5)
        self.assertEqual(self.sent(),[(4,bytes([0x08,0x70,0,0x73,0,0x03,0x28]))])
        c.clear_sent()
        c.att_in(bytes([0x09,21,0x71,0,0x16,0x72,0])+bytes([0xF3,0x6B,0x10,0x9D,0x66,0xF2,0xA9,0xA1,0x12,0x41,0x68,0x38,0xDB,0xE5,0x72,0x77]),23)
        self.assertEqual(self.sent(),[(4,bytes([0x04,0x73,0,0x73,0]))])
        c.clear_sent();c.att_in(bytes([0x05,1,0x73,0,0x02,0x29]),6)
        self.assertEqual(self.sent(),[(4,bytes([0x12,0x73,0,1,0]))])
        c.att_in(bytes([0x13]),1)
        self.assertEqual((self.g(ATT),self.g(LINKS),self.g(KNOWN),self.g(MIDIH),self.g(CCCDH)),(5,1,1,0x72,0x73))
        c.att_in(note,len(note));b=ct.create_string_buffer(32)
        self.assertEqual((self.g(NOTES),c.midi(b),b.raw[:4]),(1,4,bytes([0xAB,0xE2,0xC0,0x02])))
        other=bytes([0x1B,0x20,0,0x80,0x80,0x90,1,2]);c.att_in(other,len(other));self.assertEqual(self.g(NOTES),1)

    def test_characteristic_listed_after_others_is_searched_for(self):
        c=self.lib;self.linked();c.link_event(1,1);c.att_in(bytes([0x07,0x60,0,0x73,0]),5);c.clear_sent()
        c.att_in(bytes([0x09,7,0x61,0,0x02,0x62,0,0x29,0x2A,0x63,0,0x02,0x64,0,0x24,0x2A]),16)   # two 16-bit ones first
        self.assertEqual((self.g(ATT),self.sent()),(2,[(4,bytes([0x08,0x64,0,0x73,0,0x03,0x28]))]))

    def test_controller_without_the_midi_service_is_let_go(self):
        c=self.lib;self.linked();c.link_event(1,1);c.att_in(bytes([0x01,0x06,1,0,0x0A]),5)
        self.assertEqual(self.g(ATT),6);c.link_event(1,1)
        self.assertEqual((self.g(ENDED),self.g(REASON)),(1,0x22))

    def test_silent_discovery_times_out(self):
        c=self.lib;self.linked()
        for _ in range(401):c.link_event(1,1)
        self.assertEqual((self.g(ENDED),self.g(REASON)),(1,0x22))

    def test_connection_that_never_answers_ends_and_a_second_one_forgets_the_map(self):
        c=self.lib;self.linked()
        for _ in range(6):c.link_event(1,0)
        self.assertEqual((self.g(ENDED),self.g(REASON),self.g(33)),(1,0x3E,1))
        c.reset();self.discovered()

    def test_supervision_timeout_after_two_seconds_of_silence(self):
        c=self.lib;self.discovered()
        for _ in range(133):c.link_event(1,0)
        self.assertEqual(self.g(ENDED),0);c.link_event(1,0)
        self.assertEqual((self.g(ENDED),self.g(REASON)),(1,0x08))

    def window(self,answer):
        """One review window: 16 events on each channel; answer(channel) says whether the controller replied."""
        c=self.lib;hop=self.g(HOP);unmapped=(self.g(EVT)*hop)%37;m=ct.create_string_buffer(5)
        for _ in range(37*16):
            c.map_bytes(m);used=[i for i in range(37) if m.raw[i>>3]>>(i&7)&1]
            unmapped=(unmapped+hop)%37;ch=unmapped if unmapped in used else used[unmapped%len(used)]
            c.link_event(1,1 if answer(ch) else 0)

    def test_rarely_answered_channels_leave_the_map_at_the_instant(self):
        c=self.lib;self.discovered();c.clear_sent()
        bad=set(range(24,37))|{21}
        self.window(lambda ch:ch not in bad or self.g(EVT)%4==0)       # the bad ones answer a quarter of the time
        llid,pdu=self.sent()[-1]
        self.assertEqual((llid,pdu[0],len(pdu)),(0x103,0x01,8))
        new=int.from_bytes(pdu[1:6],'little');instant=pdu[6]|pdu[7]<<8
        self.assertEqual(new,sum(1<<i for i in range(37) if i not in bad))
        left=instant-self.g(EVT)                                   # sent 24 events ahead; one has passed since
        self.assertEqual((self.g(PENDING),left,self.g(CHANNELS)),(1,23,37))
        for _ in range(left-1):c.link_event(1,1)
        self.assertEqual(self.g(CHANNELS),37);c.link_event(1,1)
        self.assertEqual((self.g(CHANNELS),self.g(PENDING),self.g(MAPVALID)),(23,0,1))

    def test_good_links_and_few_channels_keep_their_map(self):
        c=self.lib;self.discovered();c.clear_sent()
        self.window(lambda ch:ch!=5 or self.g(EVT)%8==0)                # one poor channel, 97 % answered overall
        self.assertEqual((self.sent(),self.g(CHANNELS)),([],37))
        self.window(lambda ch:self.g(EVT)%4==0)                          # everything poor: never under 20 channels
        self.assertEqual(bin(int.from_bytes(self.sent()[-1][1][1:6],'little')).count('1'),20)

    def test_learned_map_starts_the_next_connection_and_known_controller_is_scanned_passively(self):
        c=self.lib;self.discovered();c.clear_sent()
        self.window(lambda ch:ch<24 or self.g(EVT)%4==0)
        for _ in range(24):c.link_event(1,1)
        learned=sum(1<<i for i in range(24))
        for _ in range(134):c.link_event(1,0)                           # the controller was switched off
        self.assertEqual(self.g(ENDED),1)
        c.start()
        self.assertEqual((self.g(STATE),c.em16(CS1),c.em16(CS1+0x16)),(3,0xF008,0))
        other=bytes([1,2,3,4,5,6,9,9])+b'FootCtrl';c.advert(other,len(other),0x00);self.assertEqual(self.g(HAVE),0)
        c.advert(ADV,len(ADV),0x00);self.assertEqual(self.g(HAVE),1);c.event_end()
        self.assertEqual(int.from_bytes(bytes(c.em8(TXBUF0+16+i) for i in range(5)),'little'),learned)

    def test_core_error_restarts_in_the_same_mode(self):
        c=self.lib;c.start();c.core_error()
        self.assertEqual((self.g(MODECALLS),self.g(LASTMODE),self.g(RECOVERIES)),(2,2,1))

    def test_status_reply_and_volatile_mode(self):
        c=self.lib;self.discovered();c.link_event(1,1);c.link_event(1,0)
        note=bytes([0x1B,0x72,0,0xAB,0xE2,0xC0,0x02]);c.att_in(note,len(note))
        b=ct.create_string_buffer(64);self.assertEqual(c.status(b),64)
        s=probe_ble.decode(b.raw)
        self.assertEqual((s['mode'],s['state'],s['central'],s['discovery'],s['controller'],s['controller_address']),
                         ('controller','connected',True,'ready','B2:E0:17:B8:23:62','public'))
        self.assertEqual((s['channels'],s['channel_map'],s['links'],s['events_answered'],s['events_missed'],s['midi_notifications']),
                         (37,'ffffffff1f',1,2,1,1))
        self.assertEqual((c.status_mode(1,b),self.g(LASTMODE),probe_ble.decode(b.raw)['mode']),(64,1,'on'))
        self.assertEqual(c.status_mode(3,b),0)

if __name__=='__main__':unittest.main()
