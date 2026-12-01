"""9-slot storage (docs/Build%20Firmware.md): the real controller and DSP code built for
six slots and for nine. Presets saved by the six-slot firmware are carried, flash image and
all, into the nine-slot build, which upgrades the storage once at boot: IR groups past 42
(ir-14..ir-20) are erased, the 60 presets move from pst-0..pst-3 (264-byte records) to
psn-0..psn-5 (364-byte records) with slots 7..9 EMPTY, and the old files are erased. Names,
chains, settings and CTL survive; new nine-slot saves persist."""
import ctypes as ct,os,sys,unittest
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools'),str(ROOT/'tests')]
from host import build
SCREAM,UK800,IR,DIGI,SPACE,GATE,BOOST=9,49,3,17,19,1,57
EMPTY=255
def load(name,flags=()):
    c=ct.CDLL(str(build(ROOT/('build/%s%s'%(name,'.dll' if os.name=='nt' else '.so')),ROOT/'tests/slot_editor_host.c',includes=[ROOT/'tests/stubs'],flags=flags)))
    c.ge_host.argtypes=[ct.POINTER(ct.c_uint8),ct.c_uint,ct.POINTER(ct.c_uint8)];c.ge_store_name.restype=ct.c_char_p
    c.ge_files_get.argtypes=[ct.POINTER(ct.c_uint8)];c.ge_files_set.argtypes=[ct.POINTER(ct.c_uint8)]
    c.ge_preset_record.argtypes=[ct.c_uint,ct.POINTER(ct.c_uint8)];c.ge_actual_value.restype=ct.c_float
    return c
class NineSlotStorageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.six=load('storage6');cls.nine=load('storage9',flags=['-DFROST_SLOT_COUNT=9u'])
    def settle(self,c,n=400):
        for _ in range(n):
            c.ge_pump(1);c.ge_tick_draw()
            if c.ge_ready():return
        self.fail('controller did not settle')
    def pump(self,c,n=400):
        for _ in range(n):c.ge_pump(1);c.ge_tick_draw()   # the main loop (fw_draw) runs the storage upgrade
    def host(self,c,q):
        a=(ct.c_uint8*len(q))(*q);o=(ct.c_uint8*100)();n=c.ge_host(a,len(q),o);return bytes(o[:n]) if n else None
    def chain(self,c,slots):
        return [c.ge_actual_type(i) for i in range(slots)],[c.ge_order(i) for i in range(slots)]
    def six_slot_flash(self):
        """Six-slot firmware: three named presets, one with CTL, and IR groups 0, 13, 14 and 20."""
        c=self.six;c.ge_init();self.settle(c);self.assertEqual(c.ge_slot_count(),6)
        for s,t in enumerate((GATE,SCREAM,UK800,IR,DIGI,SPACE)):self.assertEqual(c.ge_type_change(s,t),1);self.settle(c)
        c.ge_set_ctl_mask(0b100010)
        for i,name in ((0,b'FIRST'),(14,b'LAST OF FILE 0'),(59,b'NUMBER 60')):
            self.assertEqual(self.host(c,[0x7e,0x20,i,*name])[2],1);self.settle(c);self.pump(c,50)
            self.assertEqual(c.ge_store_name(i),name)
        for g in (0,13,14,20):self.assertEqual(c.ge_make_ir_group(g),1)
        for g in range(4):self.assertEqual(c.ge_file_exists(0,g),g==0 or g==3,g)   # pst-0 (0, 14) and pst-3 (59)
        size=c.ge_files_size();image=(ct.c_uint8*size)();c.ge_files_get(image);return image,self.chain(c,6)
    def test_six_slot_presets_and_ir_groups_upgrade_once(self):
        image,(types6,order6)=self.six_slot_flash()
        c=self.nine;c.ge_init();c.ge_files_set(image);c.ge_reboot();self.pump(c,2000);self.settle(c)
        self.assertEqual((c.ge_slot_count(),c.ge_ir_slots()),(9,42))
        self.assertEqual([c.ge_file_exists(0,g) for g in range(4)],[0,0,0,0])            # old preset files gone
        self.assertTrue(all(c.ge_file_exists(0,100+g) for g in range(6)))                 # psn-0..psn-5
        self.assertEqual([c.ge_file_exists(1,g) for g in (0,13,14,20)],[1,1,0,0])         # IRs 1..42 kept, 43..63 erased
        for i,name in ((0,b'FIRST'),(14,b'LAST OF FILE 0'),(59,b'NUMBER 60')):
            self.assertEqual(c.ge_store_name(i),name)
            rec=(ct.c_uint8*400)();self.assertEqual(c.ge_preset_record(i,rec),364)
            self.assertEqual((rec[0],rec[1],rec[2],rec[3]),(0x46,0x50,2,9))
            self.assertEqual(rec[30]|rec[31]<<8,0b100010)                                 # CTL carried
        for i in (1,13,15,58):self.assertEqual(c.ge_store_preset(i),0)                   # empty stays empty
        self.assertEqual(c.ge_flash_load(14),1);self.pump(c,600);self.settle(c)
        types,order=self.chain(c,9)
        self.assertEqual(types,types6+[EMPTY]*3);self.assertEqual(order,order6+[6,7,8])
        # a nine-slot save in a new slot survives a restart; nothing migrates twice
        self.assertEqual(c.ge_type_change(8,BOOST),1);self.settle(c)   # one delay workspace: a second DIGI is refused
        self.assertEqual(self.host(c,[0x7e,0x20,30,*b'NINE'])[2],1);self.settle(c);self.pump(c,50)
        ops=c.ge_flash_ops();c.ge_reboot();self.pump(c,600);self.settle(c)
        self.assertEqual(c.ge_store_name(30),b'NINE');self.assertEqual(c.ge_store_name(0),b'FIRST')
        self.assertEqual(c.ge_flash_load(30),1);self.pump(c,600);self.settle(c)
        self.assertEqual(c.ge_actual_type(8),BOOST)
        self.assertLessEqual(c.ge_flash_ops()-ops,2)                                       # no second migration
    def test_fresh_nine_slot_pedal_has_no_legacy_files(self):
        c=self.nine;c.ge_init();self.pump(c,600);self.settle(c)
        self.assertEqual([c.ge_file_exists(0,g) for g in range(4)],[0,0,0,0])
        self.assertEqual(self.host(c,[0x7e,0x20,5,*b'FIVE'])[2],1);self.settle(c);self.pump(c,50)
        self.assertEqual(c.ge_store_name(5),b'FIVE');self.assertTrue(c.ge_file_exists(0,100))
if __name__=='__main__':unittest.main()
