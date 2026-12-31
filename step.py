"""Drive a firmware built with `make step`: press things, pull sound, read the display."""
import ctypes as C, numpy as np, itertools, os, shutil, tempfile
B={'osc':1,'settings':2}; K={'lfo':1,'filter':2,'amp':4,'arp':8,'select':0x20}
class Synth:
    def __init__(s,app,setup=None,cut=4095,res=0):
        src=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','sdk','build','host',f'{app}.step.so')
        f=tempfile.NamedTemporaryFile(suffix='.so',delete=False); f.close(); shutil.copy(src,f.name)
        s.l=l=C.CDLL(f.name); os.unlink(f.name)
        l.jt_step_audio.restype=C.POINTER(C.c_int16); l.jt_step_display.restype=C.POINTER(C.c_uint8)
        l.jt_step_flash.restype=C.POINTER(C.c_uint8); l.jt_step_eeprom.restype=C.POINTER(C.c_uint8)
        s.b=s.k=s.kb=s.enc=0; s.cut=cut; s.res=res; s.raw=0
        if setup: setup(s)
        s.push(); l.jt_step_start()
    def push(s): s.l.jt_step_input(s.b,s.k,s.kb,s.cut,s.res,s.enc)
    def run(s,ms):
        n=int(ms*32); out=[]
        while n>0:
            m=min(n,4096); p=s.l.jt_step_audio(m,s.raw); out.append(np.ctypeslib.as_array(p,(m,)).copy()); n-=m
        return np.concatenate(out).astype(float)/32768 if out else np.zeros(0)
    def down(s,*n):
        for x in n:
            if x in B: s.b|=B[x]
            else: s.k|=K[x]
        s.push()
    def up(s,*n):
        for x in n:
            if x in B: s.b&=~B[x]
            else: s.k&=~K[x]
        s.push()
    def tap(s,n,ms=60): s.down(n); a=s.run(ms); s.up(n); return np.concatenate([a,s.run(80)])
    def turn(s,c):
        out=[]
        for _ in range(abs(c)): s.enc+=8*(1 if c>0 else -1); s.push(); out.append(s.run(20))
        return np.concatenate(out)
    def keys(s,*k): s.kb=sum(0x8000>>i for i in k); s.push()
    def midi(s,*m): s.l.jt_step_midi(*m)
    def px(s): return np.ctypeslib.as_array(s.l.jt_step_display(),(4096,)).reshape(32,128).copy()
    def show(s,title=''):
        p=s.px(); print('+'+title.center(128,'-')+'+')
        for y in range(0,32,2): print('|'+''.join(' ▀▄█'[p[y,x]|p[y+1,x]<<1] for x in range(128))+'|')
        print('+'+'-'*128+'+')
def wav(name,a,sr=32000):
    import scipy.io.wavfile as w; w.write(name,sr,(np.clip(a,-1,1)*32767).astype(np.int16))
