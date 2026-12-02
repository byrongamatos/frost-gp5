import ctypes as ct
import os
from pathlib import Path
import struct
import sys
import unittest

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from host import build
sys.path.insert(0,str(Path(__file__).resolve().parent))
import frost_layout as L
from preset_wire import request,checksum,BEGIN,WRITE,COMMIT,STATUS

def bits(x):return struct.unpack('<I',struct.pack('<f',x))[0]

class PresetClientTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib=ct.CDLL(str(build(ROOT/('build/preset_client.dll' if os.name=='nt' else 'build/preset_client.so'),
            ROOT/'tests/slot_editor_host.c',includes=[ROOT/'tests/stubs'])))
        c=cls.lib;c.ge_turn.argtypes=[ct.c_int];c.ge_queue_raw.argtypes=[ct.c_uint,ct.c_uint,ct.c_int]
        c.ge_wire.argtypes=[ct.c_uint,ct.POINTER(ct.c_uint8),ct.c_uint]
        c.ge_reply.argtypes=[ct.POINTER(ct.c_uint8),ct.c_uint]
        c.ge_actual_value.restype=c.ge_ir_coefficient.restype=ct.c_float
    def setUp(self):self.lib.ge_init();self.settle()
    def settle(self,n=400):
        for _ in range(n):
            self.lib.ge_pump(1)
            if self.lib.ge_ready():return
        self.fail(f'client did not settle: state {self.lib.ge_preset_state()} error {self.lib.ge_preset_error()}')
    def until(self,state,n=400):
        for _ in range(n):
            if self.lib.ge_preset_state()==state:return
            self.lib.ge_pump(1)
        self.fail(f'expected state {state}, got {self.lib.ge_preset_state()}')
    def wire(self,p):
        a=(ct.c_uint8*len(p))(*p);self.assertEqual(self.lib.ge_wire(int.from_bytes(p[:2],'little'),a,len(p)),1)
    def words(self,profile):return [self.lib.ge_bank_word(profile,i) for i in range(L.PRESET_WORDS)]
    def prepared(self):return tuple(self.lib.ge_prepared_word(i) for i in range(12))
    def test_chain_too_big_refuses_route_and_preset(self):
        """32h: the DSP refuses a route or preset whose effects do not fit its
        effect (overlay) memory; the old chain stays and the screen says why."""
        c=self.lib;c.ge_message.restype=ct.c_char_p
        try:
            before=[c.ge_actual_type(i) for i in range(6)];rev=c.ge_actual_revision()
            c.ge_full_type(5)                                   # "does not fit"
            self.assertEqual(c.ge_type_change(4,5),1);self.settle()
            self.assertEqual([c.ge_actual_type(i) for i in range(6)],before);self.assertEqual(c.ge_actual_revision(),rev)
            self.assertEqual(c.ge_error(),4);self.assertEqual(c.ge_message(),b'CHAIN TOO BIG')
            self.assertEqual(c.ge_preset_start(1),1)            # profile 1 holds type 5
            for _ in range(400):
                c.ge_pump(1)
                if not c.ge_preset_state() and c.ge_ready():break
            self.assertEqual(c.ge_preset_error(),2);self.assertEqual(c.ge_message(),b'CHAIN TOO BIG')
            self.assertEqual([c.ge_actual_type(i) for i in range(6)],before)
            c.ge_full_type(255)                                 # fits again: the same preset loads
            self.assertEqual(c.ge_preset_start(1),1);self.settle()
            self.assertFalse(c.ge_preset_error());self.assertEqual([c.ge_actual_type(i) for i in range(6)],[0,6,5,8,3,255])
        finally:c.ge_full_type(255)
    def draw(self,ms=0):
        c=self.lib;c.ge_advance(ms)
        for _ in range(12):c.ge_tick_draw()
    def test_dsp_limit_refuses_route_and_preset_with_popup(self):
        """32i: a chain whose measured-cost estimate exceeds the DSP budget is
        refused before it plays; the screen shows a DSP LIMIT popup for about
        2.5 s and the previous chain keeps running."""
        c=self.lib;c.ge_message.restype=ct.c_char_p
        try:
            before=[c.ge_actual_type(i) for i in range(6)];rev=c.ge_actual_revision()
            c.ge_load_budget(c.ge_load_chain()+1000)          # current chain fits, POG (110k) does not
            self.assertEqual(c.ge_type_change(4,28),1);self.settle()
            self.assertEqual([c.ge_actual_type(i) for i in range(6)],before);self.assertEqual(c.ge_actual_revision(),rev)
            self.assertEqual(c.ge_error(),5);self.assertEqual(c.ge_message(),b'DSP LIMIT')
            self.draw();self.assertEqual(c.ge_popup(),2)
            border=c.ge_pixel(20*160+8);inside=c.ge_pixel(23*160+11)
            self.assertNotEqual(border,inside)                 # framed box over the screen
            self.draw(2000);self.assertEqual(c.ge_popup(),2)   # still up after 2 s
            self.draw(700);self.assertEqual(c.ge_popup(),0)    # gone after ~2.5 s
            c.ge_load_budget(50000)                             # profile 1 cannot fit
            self.assertEqual(c.ge_preset_start(1),1)
            for _ in range(400):
                c.ge_pump(1)
                if not c.ge_preset_state() and c.ge_ready():break
            self.assertEqual(c.ge_preset_error(),3);self.assertEqual(c.ge_message(),b'DSP LIMIT')
            self.draw();self.assertEqual(c.ge_popup(),2)
            self.assertEqual([c.ge_actual_type(i) for i in range(6)],before)
        finally:c.ge_load_budget(0xffffffff)
    def test_chain_too_big_popup(self):
        c=self.lib
        try:
            c.ge_full_type(5);self.assertEqual(c.ge_type_change(4,5),1);self.settle()
            self.draw();self.assertEqual(c.ge_popup(),1)
        finally:c.ge_full_type(255)
    def test_load_table_matches_pedal_and_factory_bank(self):
        """Estimates from the pedal-measured table: the regular patch and every
        factory preset fit the default budget; NAM+POG+OCD+DELUXE (120% on the
        pedal) does not."""
        import json
        c=self.lib;c.ge_load_estimate.argtypes=[ct.POINTER(ct.c_uint)]
        def est(types):
            a=(ct.c_uint*L.N)(*(list(types)+[255]*(L.N-len(types))));return c.ge_load_estimate(a)
        c.ge_load_estimate_modes.argtypes=[ct.POINTER(ct.c_uint),ct.POINTER(ct.c_uint)]
        def est_modes(chain):
            t=[b['type'] for b in chain]+[255]*(L.N-len(chain));m=[int(b['params'].get('MODE',1)) if b['type']==19 else int(b['params'].get('QUALITY',0)) if b['type']==33 else 255 for b in chain]+[255]*(L.N-len(chain))
            return c.ge_load_estimate_modes((ct.c_uint*L.N)(*t),(ct.c_uint*L.N)(*m))
        budget=c.ge_load_default()
        self.assertLessEqual(est([30,45,3,20]),budget)
        self.assertGreater(est([33,28,13,45]),budget)
        self.assertGreater(est([33,28,13,45])/278494,1.1)
        for row in json.loads((ROOT/'presets/factory.json').read_text())['presets']:
            self.assertLessEqual(est([b['type'] for b in row['chain']]),budget,row['name'])
            self.assertLessEqual(est_modes(row['chain']),budget,row['name'])          # beta.10: SPACE costed by its MODE
        # beta.10: the old Singing Lead (SCREAM, SPACE PLATE) overloaded while playing (272-278k measured).
        # 9-slot AMP kernels: UK-800 measured 81,680 -> 56,325 on the pedal, so it now fits (247,300; 234,700 after the reverb work and the measured 19k base).
        old=[dict(type=9,params={}),dict(type=49,params={}),dict(type=3,params={}),dict(type=17,params={}),dict(type=19,params={'MODE':2})]
        # Nine slots (2026-12-01): budget 220,000 (IR-link sweep); 230,000 since the 2026-12-02 variant sweep.
        # Half-rate SPACE/DIGI (B1/B2) and the TS/DIGI block entries (B4), all measured: PLATE, HALL and ROOM fit.
        self.assertEqual(est_modes(old),195000);self.assertLessEqual(est_modes(old),budget)
        old[-1]=dict(type=19,params={'MODE':1});self.assertEqual(est_modes(old),184100);self.assertLessEqual(est_modes(old),budget)  # HALL
        old[-1]=dict(type=19,params={'MODE':0});self.assertLessEqual(est_modes(old),budget)                                          # ROOM
        # 9-slot work: NAM QUALITY. 2X keeps the table's 78,000; LITE (1x saturation) measured 39,700.
        nam=[dict(type=33,params={}),dict(type=3,params={})]
        self.assertEqual(est_modes(nam),est([33,3]));nam[0]=dict(type=33,params={'QUALITY':1});self.assertEqual(est_modes(nam),est([33,3])-38300)
        # the agreed live chain: gate, boost, TS, EQ, NAM, IR, chorus, delay, SPACE HALL
        live=[dict(type=t,params={}) for t in (32,57,9,31,33,3,22,17,19)]
        two=est_modes(live);live[4]=dict(type=33,params={'QUALITY':1});self.assertEqual(est_modes(live),two-38300)
        # The measured live chain (generic GATE/EQ/CHORUS, B4 pedal 2026-12-01): NAM LITE quiet total
        # 218.8k with 0/12 IR-link breaks is admitted; NAM 2X (254.7k, 12/12 breaks) is refused.
        live=[dict(type=t,params={}) for t in (1,57,9,2,33,3,6,17,19)]
        self.assertGreater(est_modes(live),budget)
        live[4]=dict(type=33,params={'QUALITY':1});self.assertLessEqual(est_modes(live),budget)
        # 2026-12-02 variant sweep (quiet totals, all clean up to 245k): budget 230,000.
        self.assertEqual(budget,230000)
        def swap(i,t,mode=None):
            v=list(live);v[i]=dict(type=t,params={} if mode is None else {'MODE':mode});return est_modes(v)
        for t in (11,10,14,15,56,62,64):self.assertLessEqual(swap(2,t),budget,t)        # KLON BD-2 DS-1 RAT MUFF YELLOW SAW (<= 229.8k)
        for t in (13,63,65):self.assertLessEqual(swap(2,t),budget,t)                     # round 2: OBSESS MEGA BLAST block entries (215-221k measured)
        self.assertLessEqual(swap(7,42),budget);self.assertGreater(swap(7,18),budget)      # round 2: TAPE fits (207.7k); BBD estimate 230.5k (223.4k measured) still out
        self.assertEqual(swap(7,42)-swap(7,17),28200-20100)
        self.assertLessEqual(swap(3,31),budget)                                           # EQ-7 block entry (222.0k measured)
        self.assertGreater(swap(8,19,4),budget);self.assertLessEqual(swap(8,19,2),budget) # SHIMMER 251.8k refused, PLATE fits
    def test_space_mode_edit_is_refused_when_the_chain_would_not_fit(self):
        """beta.10: SPACE MODE costs 61-106k cycles (measured while playing). On a
        full chain a costlier MODE is refused with the DSP LIMIT popup and the
        old mode keeps playing; a cheaper MODE is always accepted."""
        c=self.lib;c.ge_message.restype=ct.c_char_p
        try:
            c.ge_load_budget(10**9)
            for slot,t in enumerate((57,49,3,17,19)):self.assertEqual(c.ge_type_change(slot,t),1);self.settle()
            c.ge_load_budget(c.ge_load_chain()+5000)           # MODE 1 (default) fits, SHIMMER does not
            self.assertEqual(c.ge_value(4,3),1)
            self.assertEqual(c.ge_queue(4,3,4),1);self.settle()
            self.assertEqual(c.ge_error(),5);self.assertEqual(c.ge_message(),b'DSP LIMIT');self.assertEqual(c.ge_value(4,3),1)
            self.draw();self.assertEqual(c.ge_popup(),2)
            self.assertEqual(c.ge_queue(4,3,0),1);self.settle();self.assertEqual(c.ge_value(4,3),0)   # ROOM: cheaper, accepted
        finally:c.ge_load_budget(c.ge_load_default())
    def test_nam_quality_edit_is_refused_when_the_chain_would_not_fit(self):
        """9-slot work: NAM QUALITY LITE costs about half of 2X. On a full chain
        going back to 2X is refused with DSP LIMIT and LITE keeps playing; LITE
        is always accepted."""
        c=self.lib;c.ge_message.restype=ct.c_char_p
        try:
            c.ge_load_budget(10**9)
            for slot,t in enumerate((57,33,3,17,19)):self.assertEqual(c.ge_type_change(slot,t),1);self.settle()
            self.assertEqual(c.ge_value(1,6),0)                 # new NAM block: 2X
            self.assertEqual(c.ge_queue(1,6,1),1);self.settle();self.assertEqual(c.ge_value(1,6),1)
            c.ge_load_budget(c.ge_load_chain()-38300+5000)     # LITE fits, 2X does not
            self.assertEqual(c.ge_queue(1,6,0),1);self.settle()
            self.assertEqual(c.ge_error(),5);self.assertEqual(c.ge_message(),b'DSP LIMIT');self.assertEqual(c.ge_value(1,6),1)
            c.ge_load_budget(10**9);self.assertEqual(c.ge_queue(1,6,0),1);self.settle();self.assertEqual(c.ge_value(1,6),0)
        finally:c.ge_load_budget(c.ge_load_default())
    def test_nam_added_to_a_full_chain_starts_in_lite(self):
        """9-slot work: a NAM that fits only as LITE is admitted in LITE (no 2X block
        ever runs); the pedal and the website read LITE back. When even LITE does
        not fit, DSP LIMIT as before."""
        c=self.lib;c.ge_message.restype=ct.c_char_p;c.ge_actual_value.restype=ct.c_float
        try:
            c.ge_load_budget(10**9)
            for slot,t in enumerate((57,3,17,19)):self.assertEqual(c.ge_type_change(slot,t),1);self.settle()
            chain=c.ge_load_chain()
            c.ge_load_budget(chain+42000)                       # NAM 2X (78,000) does not fit, LITE (39,700) does
            self.assertEqual(c.ge_type_change(4,33),1);self.settle()
            self.assertEqual(c.ge_error(),0);self.assertEqual(c.ge_type(4),33)
            self.assertEqual(c.ge_actual_value(4,6),1.0);self.assertEqual(c.ge_value(4,6),1)   # DSP and controller: LITE
            self.assertEqual(c.ge_queue(4,6,0),1);self.settle();self.assertEqual(c.ge_error(),5);self.assertEqual(c.ge_value(4,6),1)
            self.assertEqual(c.ge_type_change(4,255),1);self.settle()
            c.ge_load_budget(10**9);self.assertEqual(c.ge_type_change(4,33),1);self.settle()
            self.assertEqual(c.ge_actual_value(4,6),0.0)       # room for 2X: the default 2X
            self.assertEqual(c.ge_type_change(4,255),1);self.settle()
            c.ge_load_budget(chain+30000)                       # not even LITE fits
            self.assertEqual(c.ge_type_change(4,33),1);self.settle()
            self.assertEqual(c.ge_error(),5);self.assertEqual(c.ge_message(),b'DSP LIMIT');self.assertEqual(c.ge_type(4),255)
        finally:c.ge_load_budget(c.ge_load_default())
    def open_bank(self):
        c=self.lib;c.ge_press();c.ge_turn(-1);c.ge_press();self.assertEqual(c.ge_view(),3)
    def test_all_profiles_reach_real_dsp_assets_policies_parameters_and_mute(self):
        c=self.lib
        for profile,types in enumerate(([0,1,2,3,255,255],[0,6,5,8,3,255],[0,1,4,7,3,255])):
            before=c.ge_actual_revision();commands=c.ge_commands()
            self.assertEqual(c.ge_preset_start(profile),1)
            self.settle();self.assertFalse(c.ge_preset_error())
            self.assertEqual(c.ge_actual_revision(),before+1);self.assertEqual(c.ge_commands(),commands+1)
            self.assertEqual([c.ge_type(i) for i in range(6)],types)
            self.assertEqual([c.ge_actual_type(i) for i in range(6)],types)
            self.assertEqual([c.ge_order(i) for i in range(6)],list(range(6)))
            for slot,t in enumerate(types):
                self.assertEqual(c.ge_enabled(slot),t!=255)
                if t==3:
                    self.assertEqual(c.ge_ir_taps(slot),4)
                    self.assertEqual([c.ge_ir_coefficient(slot,j) for j in range(4)],[.5,.25,.125,.0625])
            self.assertAlmostEqual(c.ge_actual_value(0,0),.75)
            if profile==1:
                self.assertEqual([c.ge_policy(i) for i in range(6)],[0,1,1,1,0,0])
                self.assertEqual(c.ge_actual_value(2,0),80)
            self.assertTrue(c.ge_muted());self.assertEqual(c.ge_faults(),0)
        self.assertEqual(c.ge_preset_bytes(),{6:352,9:480}[L.N]-(8 if ct.sizeof(ct.c_void_p)==4 else 0)) # lossless quick frame + codec state
    def test_bank_words_have_explicit_canonical_unused_fields(self):
        for p in range(3):
            w=self.words(p)
            self.assertEqual(w[:2],[1,44100]);self.assertEqual(w[L.PW_ORDER:L.PW_ENABLED],list(range(L.N)))
            self.assertEqual(w[L.PW_TAPS:L.PW_IR+4],[4,0,bits(.5),bits(.25),bits(.125),bits(.0625)])
            self.assertEqual(w[L.PW_IR+4:],[0]*1020)
            self.assertEqual(w[L.PW_PARAMS],bits(.75));self.assertNotEqual(checksum(w),0)
    def test_no_live_mutation_before_commit_and_completion_waits_for_audio(self):
        c=self.lib;self.assertEqual(c.ge_preset_start(1),1);self.until(5)
        self.assertEqual(c.ge_transfer_next(),L.PRESET_WORDS);self.assertEqual(c.ge_actual_revision(),1)
        self.assertEqual(c.ge_actual_type(1),1);self.assertFalse(c.ge_ready())
        self.assertEqual(c.ge_prepare(),48);self.assertEqual(self.prepared()[3],COMMIT);c.ge_deliver()
        self.assertEqual(c.ge_actual_revision(),2);self.assertEqual(c.ge_actual_type(1),1)
        c.ge_advance(20);c.ge_tick();self.assertEqual(c.ge_preset_state(),6)
        for _ in range(8):c.ge_advance(20);c.ge_tick()
        self.assertFalse(c.ge_ready());self.assertEqual(c.ge_actual_type(1),1)
        c.ge_audio(4);self.settle();self.assertEqual(c.ge_actual_type(1),6)
    def test_exact_retry_at_each_mutating_step_for_lost_request_reply_and_token(self):
        c=self.lib
        for state in (3,4,5):
            for mode in (1,2,3):
                c.ge_init();self.settle();c.ge_preset_start(1);self.until(state)
                self.assertEqual(c.ge_prepare(),48);saved=self.prepared();c.ge_drop(1,mode);c.ge_deliver()
                self.assertEqual(c.ge_prepare(),48);self.assertEqual(self.prepared(),saved)
                c.ge_deliver();self.settle()
                self.assertFalse(c.ge_preset_error());self.assertEqual(c.ge_actual_revision(),2)
                self.assertEqual(c.ge_commands(),1);self.assertTrue(c.ge_muted())
    def test_malformed_progress_crc_session_and_phase_are_not_adopted(self):
        c=self.lib
        for offset,value in ((20,999),(24,8),(28,10),(36,3),(44,0xdeadbeef)):
            c.ge_init();self.settle();c.ge_preset_start(1);self.until(4);c.ge_prepare();saved=self.prepared()
            token=saved[2];session=saved[4]
            w=self.words(1)
            reply=bytearray(struct.pack('<HH11I',0x7f43,48,1,token,0,1,session,1,5,token,0,0,checksum(w[:5])))
            struct.pack_into('<I',reply,offset,value)
            a=(ct.c_uint8*48)(*reply);self.assertEqual(c.ge_reply(a,48),0)
            self.assertEqual(c.ge_preset_next(),0);self.assertEqual(c.ge_prepare(),48)
            self.assertEqual(self.prepared(),saved);c.ge_deliver();self.settle()
            self.assertEqual(c.ge_actual_revision(),2)
    def test_discovery_aborts_orphan_upload_above_remote_token_floor(self):
        c=self.lib
        self.wire(request(9000,BEGIN,session=40,revision=1,data=[checksum(self.words(0))]))
        self.wire(request(9001,WRITE,session=40,revision=1,data=self.words(0)[:5]))
        c.ge_preset_start(1);self.until(2)
        self.assertEqual(c.ge_prepare(),48);saved=self.prepared()
        self.assertEqual((saved[2],saved[3],saved[4]),(9002,4,40))
        c.ge_drop(1,1);c.ge_deliver();c.ge_prepare();self.assertEqual(self.prepared(),saved);c.ge_deliver()
        self.settle();self.assertFalse(c.ge_preset_error());self.assertGreater(c.ge_token(),9002)
        self.assertEqual(c.ge_actual_revision(),2);self.assertEqual(c.ge_actual_type(1),6)
    def test_discovery_accepts_empty_transfer_with_existing_global_mutation_floor(self):
        c=self.lib
        self.wire(struct.pack('<HH8I',0x7f40,36,1,9000,1,1,0,0,0,bits(1.25)))
        c.ge_pump(15);self.settle();c.ge_preset_start(0);self.settle()
        self.assertFalse(c.ge_preset_error());self.assertEqual(c.ge_actual_revision(),3)
        self.assertGreater(c.ge_token(),9000)
    def test_remote_mutation_invalidates_upload_and_never_commits_old_body(self):
        c=self.lib;c.ge_preset_start(1);self.until(4);c.ge_pump(10)
        self.wire(struct.pack('<HH8I',0x7f40,36,1,9000,1,1,0,0,0,bits(1.25)))
        self.settle();self.assertTrue(c.ge_preset_error());self.assertEqual(c.ge_actual_revision(),2)
        self.assertEqual(c.ge_actual_type(1),1);self.assertEqual(c.ge_actual_value(0,0),1.25)
        c.ge_preset_start(1);self.settle();self.assertFalse(c.ge_preset_error());self.assertEqual(c.ge_actual_revision(),3)
    def test_remote_mutation_after_acceptance_is_reported_without_retrying_recall(self):
        c=self.lib;c.ge_preset_start(1);self.until(6);c.ge_audio(4)
        self.wire(struct.pack('<HH8I',0x7f40,36,1,9000,1,2,0,0,0,bits(1.25)))
        self.settle();self.assertTrue(c.ge_preset_error());self.assertEqual(c.ge_actual_revision(),3)
        self.assertEqual(c.ge_actual_value(0,0),1.25)
    def test_reconnect_discards_transfer_client_and_next_recall_recovers_orphan(self):
        c=self.lib;c.ge_preset_start(1);self.until(4);c.ge_pump(12);c.ge_reconnect();self.settle()
        self.assertEqual(c.ge_actual_revision(),1);self.assertEqual(c.ge_preset_state(),0)
        c.ge_preset_start(2);self.settle();self.assertEqual(c.ge_actual_type(2),4)
        c.ge_preset_start(1);self.until(5);c.ge_dsp_reset();self.settle()
        self.assertEqual(c.ge_actual_revision(),1);self.assertEqual(c.ge_actual_type(1),1)
        c.ge_preset_start(1);self.settle();self.assertEqual(c.ge_actual_revision(),2)
    def test_discovery_waits_for_foreign_accepted_recall_without_aborting_it(self):
        c=self.lib;w=self.words(0);crc=checksum(w);token=9000
        self.wire(request(token,BEGIN,session=8,revision=1,data=[crc]))
        for i in range(0,L.PRESET_WORDS,5):
            token+=1;self.wire(request(token,WRITE,session=8,revision=1,index=i,data=w[i:i+5]))
        token+=1;self.wire(request(token,COMMIT,session=8,revision=1,index=L.PRESET_WORDS,data=[crc]))
        self.assertEqual(c.ge_preset_start(1),1)
        c.ge_prepare();c.ge_deliver();self.assertEqual(c.ge_preset_state(),1)
        self.assertEqual(c.ge_actual_revision(),2);self.assertEqual(c.ge_transition(),1)
        self.settle();self.assertFalse(c.ge_preset_error());self.assertEqual(c.ge_actual_revision(),3)
        self.assertEqual(c.ge_commands(),2);self.assertEqual(c.ge_actual_type(1),6)
    def test_reconnect_after_lost_commit_ack_imports_once_without_replaying_old_intent(self):
        c=self.lib;c.ge_preset_start(1);self.until(5);c.ge_prepare();c.ge_drop(1,1);c.ge_deliver()
        self.assertEqual(c.ge_actual_revision(),2);c.ge_reconnect();self.settle()
        self.assertEqual(c.ge_actual_revision(),2);self.assertEqual(c.ge_commands(),1)
        self.assertEqual(c.ge_actual_type(1),6);self.assertFalse(c.ge_preset_error())
        c.ge_preset_start(2);self.settle();self.assertEqual(c.ge_actual_revision(),3)
    def test_pending_edits_drain_before_load_and_never_rebase_over_preset(self):
        c=self.lib;self.assertEqual(c.ge_queue_raw(0,0,1500),1)
        self.assertEqual(c.ge_preset_start(1),0);c.ge_prepare()
        self.assertEqual(c.ge_preset_start(1),0);c.ge_deliver();self.settle()
        self.assertEqual(c.ge_preset_start(1),1);self.assertEqual(c.ge_queue_raw(0,0,2000),0)
        c.ge_foot();self.settle();self.assertEqual(c.ge_actual_value(0,0),.75)
        self.assertEqual([c.ge_actual_enabled(i) for i in range(6)],[1,1,1,1,1,0])
    def test_counter_exhaustion_fails_closed_without_wrap(self):
        c=self.lib;c.ge_set_token(0xfffffff0);self.assertEqual(c.ge_preset_start(0),1)
        c.ge_pump(2);self.assertTrue(c.ge_preset_error());self.assertEqual(c.ge_actual_revision(),1)
        self.assertEqual(c.ge_transfer_state(),0)
        c.ge_init();self.settle()
        self.wire(request(9000,BEGIN,session=0xffffffff,revision=1,data=[checksum(self.words(0))]))
        c.ge_preset_start(0);self.settle();self.assertTrue(c.ge_preset_error());self.assertEqual(c.ge_actual_revision(),1)

if __name__=='__main__':unittest.main()
