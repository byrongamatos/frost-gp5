"""effects/wah (WAH): a foot-controlled band-pass wah, through the real registry and the
settled block entry, and the expression pedal path (MIDI CC 11 -> light DSP command).
Host evidence only; the pedal DSP cost in engine/load_budget.h is an estimate until
measured on the pedal."""
import ctypes as ct,cmath,math,os,sys,unittest
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from host import build
WAH=67
FS=44100
def sine(f,n,a=.2):return [a*math.sin(2*math.pi*f*i/FS) for i in range(n)]
def tone(x,f):
    s=sum(v*cmath.exp(-2j*math.pi*f*i/FS) for i,v in enumerate(x));return 2*abs(s)/len(x)
class WahTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        c=cls.c=ct.CDLL(str(build(ROOT/('build/wah_tests.dll' if os.name=='nt' else 'build/wah_tests.so'),ROOT/'tests/new_effects_host.c')))
        c.ne_set.argtypes=[ct.c_uint,ct.c_float]
        for f in (c.ne_render,c.ne_render_wah_block):f.argtypes=[ct.POINTER(ct.c_float),ct.POINTER(ct.c_float),ct.c_uint]
        c.lib_name.restype=ct.c_char_p;c.lib_bound.restype=ct.c_float
    def render(self,x,params=None,expression=0,block=True):
        c=self.c;c.ne_expression(expression);c.ne_reset(WAH)
        for i,v in (params or {}).items():self.assertEqual(c.ne_set(i,v),1,(i,v))
        a=(ct.c_float*len(x))(*x);b=(ct.c_float*len(x))()
        (c.ne_render_wah_block if block else c.ne_render)(a,b,len(x))
        y=list(b);self.assertTrue(all(math.isfinite(v) and abs(v)<=8.0 for v in y));return y
    def gain(self,f,params,expression=0):
        x=sine(f,8192);y=self.render(x,params,expression);return tone(y[4096:],f)/tone(x[4096:],f)
    def test_registry(self):
        c=self.c;self.assertEqual(c.lib_name(WAH),b'WAH');self.assertEqual(c.lib_parameter_count(WAH),4)
        self.assertEqual([c.lib_bound(WAH,p,2) for p in range(4)],[50.0,50.0,50.0,1.0])   # PEDAL Q LEVEL EXP(ON)
    def test_heel_is_low_and_toe_is_high(self):
        heel={0:0.,3:0.};toe={0:100.,3:0.}
        self.assertGreater(self.gain(350,heel),4*self.gain(2200,heel))
        self.assertGreater(self.gain(2200,toe),4*self.gain(350,toe))
        # the resonance is a boost, about +6 dB at the centre (LEVEL 50 = unity)
        self.assertGreater(self.gain(350,heel),1.6);self.assertLess(self.gain(350,heel),2.6)
        self.assertGreater(self.gain(2200,toe),1.6);self.assertLess(self.gain(2200,toe),2.6)
        mid=self.gain(880,{0:50.,3:0.});self.assertGreater(mid,1.6)                       # 350 * 2^(2.65/2) ~ 880 Hz
    def test_expression_moves_the_wah_when_exp_is_on(self):
        # EXP ON (default) and no pedal yet: PEDAL decides
        self.assertAlmostEqual(self.gain(2200,{0:100.}),self.gain(2200,{0:100.,3:0.}),places=4)
        # pedal at heel (MIDI 0 -> q 1) overrides PEDAL 100; at toe (127 -> q 128) the reverse
        self.assertGreater(self.gain(350,{0:100.},expression=1),4*self.gain(2200,{0:100.},expression=1))
        self.assertGreater(self.gain(2200,{0:0.},expression=128),4*self.gain(350,{0:0.},expression=128))
        # EXP OFF ignores the pedal
        self.assertAlmostEqual(self.gain(2200,{0:100.,3:0.},expression=1),self.gain(2200,{0:100.,3:0.}),places=4)
    def test_position_glides_without_steps(self):
        """A jump of the pedal (heel to toe) glides over ~8 ms instead of switching the
        filter at once: the 2.2 kHz response grows over several blocks."""
        c=self.c;x=sine(2200,16384);c.ne_expression(1);c.ne_reset(WAH);c.ne_set(0,0.)
        a=(ct.c_float*8192)(*x[:8192]);b=(ct.c_float*8192)();c.ne_render_wah_block(a,b,8192)
        c.ne_expression(128)
        a2=(ct.c_float*8192)(*x[8192:]);b2=(ct.c_float*8192)();c.ne_render_wah_block(a2,b2,8192)
        y=list(b2);win=lambda i:math.sqrt(sum(v*v for v in y[64*i:64*i+64])/64)
        first,later,final=win(0),win(4),win(100)
        self.assertLess(first,0.5*final);self.assertGreater(later,first);self.assertGreater(win(40),0.95*final)
    def test_extremes_stay_finite_and_bounded(self):
        x=[.9 if (i//40)%2 else -.9 for i in range(20000)]
        for q in (0.,100.):
            for pos in (0.,100.):self.render(x,{0:pos,1:q,2:100.,3:0.})
        self.render(x,{1:100.,2:100.},expression=64);self.render(x,{1:100.},block=False)
class WahExpressionControllerTests(unittest.TestCase):
    """The controller: CC 11 goes to a WAH with EXP ON on the light expression command
    (no parameter write); with EXP OFF it drives the CC 80/81 target as before."""
    @classmethod
    def setUpClass(cls):
        cls.c=ct.CDLL(str(build(ROOT/('build/wah_editor.dll' if os.name=='nt' else 'build/wah_editor.so'),
            ROOT/'tests/slot_editor_host.c',includes=[ROOT/'tests/stubs'])))
    def setUp(self):self.c.ge_init();self.settle()
    def settle(self,n=300):   # as test_live_host.LiveHostTests: the screen draws, so the boot load completes
        for _ in range(n):self.c.ge_paint();self.c.ge_pump(1)
    def test_cc11_follows_the_wah(self):
        c=self.c
        self.assertEqual(c.ge_type_change(0,WAH),1);self.settle()
        self.assertEqual(c.ge_value(0,3),1);self.assertEqual(c.ge_value(0,0),50)
        c.ge_midi(11,0xb0,11,100);self.settle()
        self.assertEqual(c.ge_expression(),101)                      # on the DSP: 1 + MIDI value
        self.assertEqual(c.ge_value(0,0),50)                         # PEDAL itself unchanged
        c.ge_midi(11,0xb0,11,3);c.ge_midi(11,0xb0,11,7);self.settle()
        self.assertEqual(c.ge_expression(),8)                        # the newest value wins
        self.assertEqual(c.ge_queue(0,3,0),1);self.settle()          # EXP OFF
        c.ge_midi(11,0xb0,11,127);self.settle()
        self.assertEqual(c.ge_expression(),8);self.assertEqual(c.ge_value(0,0),100)   # CC 11 -> block 1, parameter 1
if __name__=='__main__':unittest.main()
