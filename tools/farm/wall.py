"""wall.py MODE - Change Wallpaper with small pictures: b mouse, keys and folders; m 146 files, broken ones, opened and closed while it reads;
n what a moved window uncovers; u MuForce (WMMU=1); r an A1200 (FARM_68020=1). PICS: a folder of ~/wall with pictures (u, r: small ones),
and a drawer Older, AmigaBlue.png, Wallpaper01.png for b. Pictures of the screen go to ~/wall/shots"""
import os,sys,shutil,time
sys.stdout.reconfigure(line_buffering=True)
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); os.environ.setdefault('ZORRO_BIN',os.path.dirname(os.path.dirname(sys.path[0])))
from farm import *
import farm
O=os.path.expanduser('~/wall/shots'); os.makedirs(O,exist_ok=True)
MODES={
'b': r'''def W(): return [w for w in a.wins() if 'Change' in w['t']]
w=openit()[0]; time.sleep(4); X,Y=w['x'],w['y']
a.click(X+80,Y+190); time.sleep(.5); a.shot(O+'/b-click.png')                 # Wallpaper01
a.click(X+80,Y+190); a.click(X+80,Y+190); time.sleep(4); print('double click:',wp()[-30:],len(W())); a.shot(O+'/b-set.png')
openit(); time.sleep(3); a.key('LEFT','LEFT','LEFT','LEFT'); a.shot(O+'/b-keys.png'); a.key('UP','LEFT','LEFT','LEFT','LEFT','LEFT','LEFT'); a.key('RET'); time.sleep(1); a.shot(O+'/b-older.png')
a.key('BS'); time.sleep(3); a.shot(O+'/b-back.png'); a.key('BS'); time.sleep(2); a.shot(O+'/b-root.png'); a.key('BS'); time.sleep(1); a.shot(O+'/b-vols.png'); a.key('RIGHT','RET'); time.sleep(2); a.shot(O+'/b-vol.png')
a.key('ESC'); time.sleep(1); print('esc:',len(W()),wp()[-30:])
w=openit()[0]; a.click(w['x']+540,w['y']+w['h']-18); time.sleep(2); print([v['t'] for v in a.wins()]); a.shot(O+'/b-asl.png'); z=[v for v in a.wins() if 'Drawer' in v['t']][0]; a.click(z['x']+z['w']-50,z['y']+z['h']-18); time.sleep(1); a.shot(O+'/b-asl2.png'); print([v['t'] for v in a.wins()]); a.key('ESC'); time.sleep(1); print(len(W()))
''',
'm': r'''def W(): return [w for w in a.wins() if 'Change' in w['t']]
import random
src=[p+'/'+f for f in sorted(os.listdir(p)) if f.endswith('.png')]; d=a.work+'/Many'; os.makedirs(d)
for i in range(140): os.link(src[i%4],d+'/pic%03d%s'%(i,'' if i%3 else '.png'))
open(d+'/broken.png','wb').write(open(src[0],'rb').read()[:5000]); open(d+'/fake.jpg','w').write('no picture at all'); open(d+'/empty.png','w'); open(d+'/text','w').write('hello there, a text'); open(d+'/junk','wb').write(os.urandom(3000))
open(d+'/aaa bad','wb').write(b'\x89PNG'+os.urandom(3000)); shutil.copy(src[1],d+'/0'+'Μπάλα'.encode().decode('latin-1')+'.png'); os.makedirs(d+'/Sub')
a.rx('WALLPAPER "Work:Many/pic120.png"'); time.sleep(3); m1=mem()
w=openit()[0]; time.sleep(1); a.shot(O+'/m-1.png'); 
a.do('@move %d %d'%(w['x']+300,w['y']+200))
for _ in range(6): a.do('@key 7a')
time.sleep(.6); a.shot(O+'/m-wheel.png'); X,Y=w['x'],w['y']
a.drag(X+w['w']-15,Y+350,X+w['w']-15,Y+60); time.sleep(3); a.shot(O+'/m-top.png'); a.do('@move %d %d'%(X+300,Y+200)); [a.do('@key 7a') for _ in range(30)]; time.sleep(4); a.shot(O+'/m-first.png'); a.key('LEFT')
a.drag(X+w['w']-6,Y+w['h']-6,X+w['w']+180,Y+w['h']+110); time.sleep(2); a.shot(O+'/m-size.png'); a.drag(X+w['w']+180,Y+w['h']+110,X+430,Y+330); time.sleep(3); a.shot(O+'/m-size2.png'); a.key('ESC'); time.sleep(3)
print('window',W(),'mem',m1,mem())
for r in range(5):          # open, look about, away again while it reads
    openit(); [a.key(random.choice(['UP','DOWN','LEFT','RIGHT'])) for _ in range(6)]; a.key('BS'); time.sleep(.3); a.key('ESC'); time.sleep(2.5); print('round',r,mem())
openit(); time.sleep(.5); a.shot(O+'/m-q.png'); a.key('ESC'); print('quit:',a.rx('QUIT')); time.sleep(5); print([v['t'] for v in a.wins()],mem())
''',
'n': r'''from PIL import ImageChops
a.key('ESC'); time.sleep(1); ref=a.shot()
w=openit()[0]; time.sleep(5); a.drag(w['x']+300,w['y']+5,w['x']+520,w['y']+230); time.sleep(2); a.shot(O+'/n-1.png'); z=[v for v in a.wins() if 'Change' in v['t']][0]
im=a.shot(); d=ImageChops.difference(ref.crop((275,143,480,580)),im.crop((275,143,480,580))); print('grey left behind:',d.getbbox(),z['x'],z['y'])
a.key('ESC'); time.sleep(1); a.click(600,600,'RIGHT'); time.sleep(.8); a.key(*['DOWN']*12); a.key('RET'); time.sleep(1); v=[q for q in a.wins() if q['t']][0]; print(v); a.drag(v['x']+80,v['y']+5,v['x']+330,v['y']+150); time.sleep(1.5); im=a.shot(O+'/n-2.png'); print('about:',ImageChops.difference(ref.crop((v['x'],v['y'],v['x']+140,v['y']+60)),im.crop((v['x'],v['y'],v['x']+140,v['y']+60))).getbbox()); z=[q for q in a.wins() if q['t']=='About Zorro'][0]; a.click(z['x']+z['w']//2,z['y']+z['h']-15); time.sleep(1)
print([q['t'] for q in a.wins()],a.rx('QUIT'))
''',
'u': r'''def W(): return [w for w in a.wins() if 'Change' in w['t']]
w=openit()[0]; time.sleep(12); X,Y=w['x'],w['y']; a.click(X+220,Y+80); a.key('RIGHT','DOWN','BS'); time.sleep(3); a.key('RET'); time.sleep(6); a.shot(O+'/u-1.png'); a.key('ESC'); time.sleep(1); print(len(W())); openit(); time.sleep(2); a.key('ESC'); print(a.rx('QUIT')); time.sleep(4)
''',
'r': r'''t=time.time(); w=openit(); print('open %.1f s'%(time.time()-t),w[0])
t=time.time(); a.key('RIGHT'); a.do('Echo x'); print('key while reading %.1f'%(time.time()-t)); time.sleep(5); a.shot(O+'/r-1.png'); time.sleep(18); a.shot(O+'/r-2.png')
t=time.time(); a.key('ESC'); time.sleep(.5); print('esc',len([1 for v in a.wins() if 'Change' in v['t']]),'%.1f'%(time.time()-t))
''',
}
mode=sys.argv[1]; a=Amiga('wall'+mode,960+sum(map(ord,mode)),**({} if farm.REAL else dict(network_card='0')))
def wp(): 
    b=open(a.sys+'/Prefs/Env-Archive/Sys/WBPattern.prefs','rb').read(); i=b.find(b'Pics'); return b[max(0,i-20):i+50]
def openit():
    a.click(600,600 if not farm.REAL else 200,'RIGHT'); time.sleep(.8); a.shot(O+'/%s-menu.png'%mode)
    a.key(*['DOWN']*int(os.environ.get('DOWNS','10'))); a.key('RET'); time.sleep(.7); a.shot(O+'/%s-0.png'%mode); return a.wins()
try:
    a.reset()
    if os.environ.get('WMMU'): a.mmu()
    p=a.work+'/Pics'; shutil.copytree(os.path.expanduser('~/wall/'+os.environ.get('PICS','pics')),p)
    F=os.path.expanduser('~/z176/fonts')
    if mode=='m': shutil.rmtree(a.sys+'/Fonts/Unicode',ignore_errors=True); shutil.copytree(F,a.sys+'/Fonts/Unicode')
    a.start(200)
    if os.environ.get('WMMU'): a.watch()
    a.do('Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP'); time.sleep(6 if not farm.REAL else 25)
    mem=lambda: int(a.do('@mem').split()[1]); m0=mem(); a.rx('WALLPAPER "Work:Pics/%s"'%sorted(f for f in os.listdir(p) if f.endswith('.png'))[0]); time.sleep(4); print(wp())
    exec(MODES[mode])
    if os.environ.get('WMMU'): h=a.hits(); print('MuForce:',len(h)); a.seg(); print(brief(a,h)[:1500])
except Exception as x:
    print('FAIL %r'%x)
    try: a.shot(O+'/%s-fail.png'%mode)
    except Exception: pass
finally: a.stop()
