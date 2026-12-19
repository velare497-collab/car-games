#!/usr/bin/env python3
"""Builds every runtime asset of the game from the original uploaded material.
   python3 tools/make_assets.py <uploads_dir> <model.blend> <out_assets_dir>"""
import sys, os, math, wave, struct, random, shutil, subprocess
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageChops
from scipy import ndimage as ndi

UP, BLEND, OUT = sys.argv[1].rstrip('/')+'/', sys.argv[2], sys.argv[3].rstrip('/')+'/'
os.makedirs(OUT+'fonts', exist_ok=True); os.makedirs(OUT+'sounds', exist_ok=True)
HERE = os.path.dirname(os.path.abspath(__file__))

# ---------------------------------------------------------------- 1. van sprites (from the .blend)
if '--skip-van' not in sys.argv:
    subprocess.check_call([sys.executable, '-I', HERE+'/render_van.py', BLEND, OUT])

# ---------------------------------------------------------------- 2. shadow  (internal_ground_ao_texture.jpeg)
ao = Image.open(UP+'785a12ce-image.jpg').convert('L')
a = 255 - np.array(ao)
ys, xs = np.nonzero(a > 8); ao_c = a[ys.min():ys.max()+1, xs.min():xs.max()+1]
sh = Image.fromarray(ao_c.astype(np.uint8)).rotate(90, expand=True).resize((420, 120), Image.LANCZOS).filter(ImageFilter.GaussianBlur(5))
sh_rgba = Image.new('RGBA', sh.size, (0, 0, 0, 0)); sh_rgba.putalpha(sh.point(lambda v: int(v*0.85)))
sh_rgba.save(OUT+'shadow.png')

# ---------------------------------------------------------------- 3. stickers from the decal sheet -> oil drums
dec = Image.open(UP+'dfc0cb01-image.jpg').convert('RGB')
arr = np.array(dec).astype(int); lum = arr.sum(2)/3
mask = ndi.binary_dilation(lum > 70, iterations=7)
lab, n = ndi.label(mask); boxes = ndi.find_objects(lab)
stk = []
for i, sl in enumerate(boxes):
    h = sl[0].stop-sl[0].start; w = sl[1].stop-sl[1].start
    if w*h < 2500 or w < 40 or h < 30: continue
    m = ndi.binary_fill_holes(lab[sl] == i+1)
    c = dec.crop((sl[1].start, sl[0].start, sl[1].stop, sl[0].stop)).convert('RGBA')
    c.putalpha(Image.fromarray((m*255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.2)))
    stk.append(c)
stk.sort(key=lambda im: -im.size[0]*im.size[1])
print('stickers found:', len(stk), [s.size for s in stk])
def drum(sticker, base, seed):
    rnd = random.Random(seed); W, H = 160, 200
    im = Image.new('RGBA', (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    body = Image.new('RGBA', (W, H), (0, 0, 0, 0)); bd = ImageDraw.Draw(body)
    for x in range(18, W-18):                                     # cylindrical shading
        t = (x-18)/(W-36); k = 0.55 + 0.75*math.sin(math.pi*min(max(t*0.9+0.08, 0), 1))**1.5
        col = tuple(min(255, int(c*k)) for c in base) + (255,)
        bd.line([(x, 34), (x, H-30)], fill=col)
    mk = Image.new('L', (W, H), 0); md = ImageDraw.Draw(mk)
    md.rectangle([18, 34, W-19, H-30], fill=255); md.ellipse([18, 20, W-19, 48], fill=255); md.ellipse([18, H-44, W-19, H-16], fill=255)
    bd.ellipse([18, H-44, W-19, H-16], fill=tuple(int(c*0.55) for c in base)+(255,))
    body.putalpha(mk); im.alpha_composite(body)
    d = ImageDraw.Draw(im)
    d.ellipse([18, 20, W-19, 48], fill=tuple(min(255, int(c*1.25)) for c in base)+(255,), outline=(30, 30, 30, 255), width=2)
    d.ellipse([40, 27, W-41, 41], outline=(30, 30, 30, 180), width=2)
    for y in (78, 150):                                           # ribs
        d.line([(18, y), (W-19, y)], fill=(0, 0, 0, 90), width=3); d.line([(18, y+3), (W-19, y+3)], fill=(255, 255, 255, 60), width=1)
    s = sticker.copy(); sc = 96/s.size[0]; s = s.resize((96, max(1, int(s.size[1]*sc))), Image.LANCZOS)
    if s.size[1] > 62: s = s.resize((int(s.size[0]*62/s.size[1]), 62), Image.LANCZOS)
    im.alpha_composite(s, ((W-s.size[0])//2, 88+(62-s.size[1])//2))
    rust = Image.new('RGBA', (W, H), (0, 0, 0, 0)); rd = ImageDraw.Draw(rust)
    for _ in range(40):
        x, y = rnd.randint(22, W-24), rnd.randint(40, H-34); r = rnd.randint(2, 7); rd.ellipse([x-r, y-r, x+r, y+r], fill=(90, 45, 15, rnd.randint(30, 80)))
    rust.putalpha(ImageChops.multiply(rust.getchannel('A'), mk)); im.alpha_composite(rust)
    return im
bases = [(200, 40, 40), (40, 90, 190), (230, 140, 30), (60, 140, 70)]
for i in range(4):
    drum(stk[i % max(1, len(stk))], bases[i], i).save(OUT+f'obstacle{i}.png')

# ---------------------------------------------------------------- 4. coin sheet (8 spin frames)
def coin_frame(k):
    S = 128; im = Image.new('RGBA', (S, S), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    w = max(6, int(abs(math.cos(math.pi*k/8))*54)); cx = S//2
    d.ellipse([cx-w, 10, cx+w, S-10], fill=(120, 80, 0, 255))
    d.ellipse([cx-w+3, 13, cx+w-3, S-13], fill=(255, 205, 40, 255))
    if w > 14:
        d.ellipse([cx-w+12, 24, cx+w-12, S-24], outline=(200, 140, 10, 255), width=4)
        d.polygon([(cx, 40), (cx+8, 60), (cx+max(2, w-30), 60), (cx+6, 72), (cx+10, 92), (cx, 80), (cx-10, 92), (cx-6, 72), (cx-max(2, w-30), 60), (cx-8, 60)], fill=(255, 240, 150, 255)) if w > 34 else None
    d.arc([cx-w+6, 16, cx+w-6, S-16], 200, 290, fill=(255, 255, 255, 220), width=4)
    return im
sheet = Image.new('RGBA', (128*8, 128))
for k in range(8): sheet.alpha_composite(coin_frame(k), (k*128, 0))
sheet.save(OUT+'coin.png')

# ---------------------------------------------------------------- 5. scenery: sky + mountains (tileable), pine tree
def make_sky(W=1800, H=330, seed=7):
    rnd = random.Random(seed); im = Image.new('RGB', (W, H))
    px = np.zeros((H, W, 3), np.float32)
    top = np.array([40, 110, 215]); hor = np.array([190, 225, 250])
    for y in range(H): px[y, :] = top + (hor-top)*(y/H)**1.3
    im = Image.fromarray(px.astype(np.uint8)); d = ImageDraw.Draw(im, 'RGBA')
    for _ in range(14):                                           # clouds (wrapped for tiling)
        cx, cy = rnd.randint(0, W), rnd.randint(20, 150)
        for _ in range(9):
            r = rnd.randint(18, 40); ox, oy = rnd.randint(-70, 70), rnd.randint(-12, 12)
            for wx in (-W, 0, W): d.ellipse([cx+ox-r*1.6+wx, cy+oy-r*0.7, cx+ox+r*1.6+wx, cy+oy+r*0.7], fill=(255, 255, 255, 38))
    def ridge(amp, base, col, snow, seed2, step):
        r2 = random.Random(seed2); n = W//step; ph = [r2.random()*6.28 for _ in range(4)]
        pts = []
        for i in range(n+1):
            x = i*step; t = x/W*2*math.pi
            h = amp*(0.55*math.sin(t*3+ph[0])+0.3*math.sin(t*7+ph[1])+0.2*math.sin(t*13+ph[2])+0.12*abs(math.sin(t*21+ph[3])))
            pts.append((x, base-h))
        pts += [(W, base-(pts[0][1]-base)*-1), (W, H), (0, H)]; pts[-3] = (W, pts[0][1])
        d.polygon(pts, fill=col)
        if snow:
            for i in range(len(pts)-3):
                x, y = pts[i]
                if y < base-amp*0.62: d.polygon([(x-step*0.9, y+step*0.55), (x, y), (x+step*0.9, y+step*0.55), (x+step*0.3, y+step*0.35), (x-step*0.2, y+step*0.5)], fill=(245, 248, 255, 255))
    ridge(150, 300, (110, 130, 165, 255), True, 3, 20)
    ridge(95, 318, (70, 105, 100, 255), False, 5, 14)
    ridge(55, 330, (45, 84, 62, 255), False, 9, 10)
    return im
make_sky().save(OUT+'sky.png')
def pine():
    W, H = 128, 256; im = Image.new('RGBA', (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    d.rectangle([56, 200, 72, 250], fill=(85, 55, 30, 255))
    for i, (y, w) in enumerate([(30, 46), (80, 58), (130, 66), (175, 72)]):
        c = (22+i*6, 85+i*10, 45+i*4, 255)
        d.polygon([(64, y-28), (64-w, y+52), (64+w, y+52)], fill=c)
        d.polygon([(64, y-28), (64+w, y+52), (64+6, y+52)], fill=(c[0]-12, c[1]-22, c[2]-8, 255))
    return im
pine().save(OUT+'tree.png')

# ---------------------------------------------------------------- 6. title art (ChatGPT image) + window icon
t = Image.open(UP+'b908a8cd-image.png').convert('RGB'); S = t.size[0]
circ = Image.new('L', (S*2, S*2), 0); ImageDraw.Draw(circ).ellipse([0, 0, S*2-1, S*2-1], fill=255)
circ = circ.resize((S, S), Image.LANCZOS)
t = t.convert('RGBA'); t.putalpha(circ)
t.resize((600, 600), Image.LANCZOS).save(OUT+'title.png')
t.resize((64, 64), Image.LANCZOS).save(OUT+'icon.png')

# ---------------------------------------------------------------- 7. fonts
for src, dst in (('DejaVuSans.ttf', 'DejaVuSans.ttf'), ('DejaVuSans-Bold.ttf', 'DejaVuSans-Bold.ttf')):
    shutil.copy('/usr/share/fonts/truetype/dejavu/'+src, OUT+'fonts/'+dst)
for lic in ('/usr/share/doc/fonts-dejavu-core/copyright', '/usr/share/doc/fonts-dejavu-core/copyright.gz'):
    if os.path.exists(lic):
        if lic.endswith('.gz'):
            import gzip; open(OUT+'fonts/DejaVu-LICENSE.txt', 'wb').write(gzip.open(lic).read())
        else: shutil.copy(lic, OUT+'fonts/DejaVu-LICENSE.txt')
        break

# ---------------------------------------------------------------- 8. sounds (16-bit mono wav, 22.05 kHz)
SR = 22050
def save_wav(name, samples):
    s = np.clip(samples, -1, 1); w = wave.open(OUT+'sounds/'+name, 'wb'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR)
    w.writeframes((s*32000).astype('<i2').tobytes()); w.close()
def tone(f0, f1, dur, vol=0.6, shape='sine'):
    n = int(SR*dur); t = np.arange(n)/SR; f = f0+(f1-f0)*t/dur; ph = 2*np.pi*np.cumsum(f)/SR
    w = np.sin(ph) if shape == 'sine' else np.sign(np.sin(ph))*0.5
    return w*vol*np.minimum(1, np.minimum(t/0.005, (dur-t)/(dur*0.6)))
coin = np.concatenate([tone(988, 988, 0.07), tone(1319, 1319, 0.22)])
save_wav('coin.wav', coin*0.8)
rng = np.random.default_rng(1); n = int(SR*0.35); t = np.arange(n)/SR
save_wav('hit.wav', (rng.uniform(-1, 1, n)*np.exp(-t*14)*0.7 + np.sin(2*np.pi*(110-60*t)*t)*np.exp(-t*8)*0.8))
save_wav('gameover.wav', np.concatenate([tone(440, 400, 0.18, shape='sq'), tone(349, 320, 0.18, shape='sq'), tone(262, 150, 0.5, shape='sq')])*0.6)
save_wav('start.wav', np.concatenate([tone(f, f, 0.09) for f in (523, 659, 784, 1047)])*0.7)
n = SR; t = np.arange(n)/SR                                        # seamless engine loop: whole cycles in 1 s
eng = sum(np.sin(2*np.pi*f*t+p)*a for f, p, a in ((44, 0, 1), (88, 1, .6), (132, 2, .4), (176, .3, .25), (45, 0.5, .5)))
eng = eng/np.max(np.abs(eng))*(0.7+0.3*np.sin(2*np.pi*11*t))
save_wav('engine.wav', eng*0.35)
print('assets written to', OUT)
