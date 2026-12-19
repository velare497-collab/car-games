#!/usr/bin/env python3
"""Renders sprites of the van from the .blend model (software rasterizer, no Blender needed).
Usage: render_van.py model.blend out_dir [--preview]"""
import sys, os, math, numpy as np
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from blend import *

UP = os.environ.get('CAR_SRC', '/mnt/user-data/uploads').rstrip('/') + '/'
TEX = {  # paint name -> diffuse atlas
    'orange': UP+'3424ad7e-image.png',   # gmc_exterior_dif.png
    'blue':   UP+'ffe52540-image.jpg',   # motorhome_diffuse_mihouse.jpg
    'sand':   UP+'4988e834-image.jpg',   # gmc_exterior_spc_clr.jpg
}
EMISSIVE = UP+'7496264c-image.jpg'

def load_triangles(path):
    B = Blend(path); objs, matnames = load_scene(B)
    meshes = {b['old']: b for b in B.blocks if b['code']=='ME'}
    P=[]; UV=[]; MAT=[]
    for o in objs:
        m = load_mesh(B, meshes[o['data']])
        if m is None: continue
        v = m['vt'].astype(np.float64); w = (np.c_[v, np.ones(len(v))] @ o['obmat'].astype(np.float64))[:, :3]
        lo, po, uv = m['lo'], m['po'], m['uv']
        mats = [matnames.get(x, '?') for x in m['mats']]
        for i in range(len(po)):
            ls, nl = int(po[i]['ls']), int(po[i]['nl'])
            if nl < 3: continue
            mn = mats[po[i]['mat']] if po[i]['mat'] < len(mats) else 'interior'
            for k in range(1, nl-1):
                idx = (ls, ls+k, ls+k+1)
                P.append(w[[lo['v'][j] for j in idx]])
                UV.append(uv[list(idx)] if uv is not None else np.zeros((3,2),np.float32))
                MAT.append(mn)
    return np.array(P), np.array(UV, dtype=np.float64), np.array(MAT)

def look_at(eye, target, up=np.array([0,0,1.0])):
    f = target-eye; f /= np.linalg.norm(f); r = np.cross(f, up); r /= np.linalg.norm(r); u = np.cross(r, f)
    return f, r, u

def rasterize(P, mask, eye, target, W, H, focal, cull=True, zbuf=None):
    f, r, u = look_at(eye, target)
    rel = P - eye
    xc = rel @ r; yc = rel @ u; zc = rel @ f
    sx = W/2 + focal*xc/zc; sy = H*0.5 - focal*yc/zc
    nrm = np.cross(P[:,1]-P[:,0], P[:,2]-P[:,0]); nl = np.linalg.norm(nrm, axis=1); nl[nl==0]=1
    nrm /= nl[:,None]
    face = -(nrm @ f)           # >0 : faces camera
    tid = -np.ones((H, W), np.int32); b0 = np.zeros((H,W),np.float32); b1 = np.zeros((H,W),np.float32)
    depth = np.full((H, W), np.inf, np.float32) if zbuf is None else zbuf
    out_depth = depth if zbuf is not None else depth
    for t in np.nonzero(mask)[0]:
        if cull and face[t] <= 0: continue
        if (zc[t] <= 0.1).any(): continue
        x = sx[t]; y = sy[t]; z = zc[t]
        x0 = max(int(math.floor(x.min())), 0); x1 = min(int(math.ceil(x.max())), W-1)
        y0 = max(int(math.floor(y.min())), 0); y1 = min(int(math.ceil(y.max())), H-1)
        if x0 > x1 or y0 > y1: continue
        den = (y[1]-y[2])*(x[0]-x[2]) + (x[2]-x[1])*(y[0]-y[2])
        if abs(den) < 1e-9: continue
        gx, gy = np.meshgrid(np.arange(x0, x1+1)+0.5, np.arange(y0, y1+1)+0.5)
        l0 = ((y[1]-y[2])*(gx-x[2]) + (x[2]-x[1])*(gy-y[2]))/den
        l1 = ((y[2]-y[0])*(gx-x[2]) + (x[0]-x[2])*(gy-y[2]))/den
        l2 = 1-l0-l1
        ins = (l0 >= -1e-6) & (l1 >= -1e-6) & (l2 >= -1e-6)
        if not ins.any(): continue
        # perspective-correct
        iw0, iw1, iw2 = l0/z[0], l1/z[1], l2/z[2]
        s = iw0+iw1+iw2
        zz = 1/s
        sub = depth[y0:y1+1, x0:x1+1]
        win = ins & (zz < sub)
        if not win.any(): continue
        sub[win] = zz[win]
        tid[y0:y1+1, x0:x1+1][win] = t
        b0[y0:y1+1, x0:x1+1][win] = (iw0*zz)[win]; b1[y0:y1+1, x0:x1+1][win] = (iw1*zz)[win]
    return tid, b0, b1, depth, nrm

def sample(img, u, v):
    h, w = img.shape[:2]
    x = (u % 1.0)*w - 0.5; y = (1-(v % 1.0))*h - 0.5
    x0 = np.floor(x).astype(int); y0 = np.floor(y).astype(int); fx = (x-x0)[...,None]; fy = (y-y0)[...,None]
    x0c = x0 % w; x1c = (x0+1) % w; y0c = np.clip(y0,0,h-1); y1c = np.clip(y0+1,0,h-1)
    a = img[y0c,x0c]*(1-fx)+img[y0c,x1c]*fx; b = img[y1c,x0c]*(1-fx)+img[y1c,x1c]*fx
    return a*(1-fy)+b*fy

def hue_shift(im, shift):
    hsv = np.array(im.convert('HSV')).astype(np.int32)
    sel = (hsv[...,1] > 90) & (hsv[...,0] > 12) & (hsv[...,0] < 40)   # only the orange paint, not red lamps
    hsv[...,0][sel] = (hsv[...,0][sel] + int(shift*255)) % 256
    hsv[...,1][sel] = (hsv[...,1][sel]*0.55).astype(np.int32)
    hsv[...,2][sel] = (hsv[...,2][sel]*0.78).astype(np.int32)
    return Image.fromarray(hsv.astype(np.uint8), 'HSV').convert('RGB')

def shade(tid, b0, b1, P, UV, MAT, nrm, tex, emissive=None, light=np.array([-0.35, 0.55, 0.75])):
    H, W = tid.shape; ok = tid >= 0; t = tid[ok]
    w0 = b0[ok][:,None]; w1 = b1[ok][:,None]; w2 = 1-w0-w1
    uv = UV[t,0]*w0 + UV[t,1]*w1 + UV[t,2]*w2
    mat = MAT[t]
    col = np.zeros((len(t),3))
    isbody = (mat=='clay')|(mat=='clay.001')
    if isbody.any() and tex is not None: col[isbody] = sample(tex, uv[isbody,0], uv[isbody,1])/255.0
    col[mat=='interior'] = 0.10
    col[mat=='windows'] = [0.05,0.09,0.14]
    L = light/np.linalg.norm(light)
    ndl = np.clip(nrm[t] @ L, 0, 1)
    lit = (0.62 + 0.55*ndl)[:,None]
    col = np.clip(col*lit, 0, 1)
    if emissive is not None:
        e = np.zeros((len(t),3)); e[isbody] = sample(emissive, uv[isbody,0], uv[isbody,1])/255.0
        col = e
    img = np.zeros((H,W,4),np.float32); img[ok,:3]=col; img[ok,3]=1
    return img

def main():
    blend, outdir = sys.argv[1], sys.argv[2]; preview = '--preview' in sys.argv
    os.makedirs(outdir, exist_ok=True)
    P, UV, MAT = load_triangles(blend); print('triangles', len(P), set(MAT))
    W, H, F = 1000, 1100, 3400.0; SS = 2
    D, pitch = 20.0, math.radians(8); target = np.array([0, 0.3, 0.15])
    yaws = [-9, -4.5, 0, 4.5, 9]
    texs = {}
    for k, pth in TEX.items(): texs[k] = np.array(Image.open(pth).convert('RGB').resize((2048,2048), Image.LANCZOS)).astype(np.float32)
    g = hue_shift(Image.open(TEX['orange']).convert('RGB').resize((2048,2048), Image.LANCZOS), 0.27)
    texs['green'] = np.array(g).astype(np.float32)
    emis = np.array(Image.open(EMISSIVE).convert('RGB').resize((2048,2048), Image.LANCZOS)).astype(np.float32)
    opaque = MAT != 'windows'; glass = MAT == 'windows'
    frames = {k: [] for k in list(texs)+['glow']}
    for yaw in yaws:
        a = math.radians(yaw)
        eye = target + D*np.array([math.sin(a)*math.cos(pitch), math.cos(a)*math.cos(pitch), math.sin(pitch)])
        ro = rasterize(P, opaque, eye, target, W*SS, H*SS, F*SS)
        tid, b0, b1, depth, nrm = ro
        rg = rasterize(P, glass, eye, target, W*SS, H*SS, F*SS, cull=False, zbuf=depth.copy())
        # glass layer only where closer than opaque
        gt, g0, g1, gdepth, gn = rg
        gvis = (gt >= 0)
        for name, tex in texs.items():
            img = shade(tid, b0, b1, P, UV, MAT, nrm, tex)
            gl = shade(gt, g0, g1, P, UV, MAT, gn, tex)
            al = 0.6
            m = gvis[...,None]
            img[...,:3] = np.where(m, img[...,:3]*(1-al) + gl[...,:3]*al, img[...,:3])
            img[...,3] = np.where(gvis | (tid>=0), 1.0, 0.0)
            frames[name].append(img)
        em = shade(tid, b0, b1, P, UV, MAT, nrm, None, emissive=emis)
        frames['glow'].append(em)
        print('yaw', yaw, 'done', flush=True)
    # common crop
    alpha_u = np.max([f[...,3] for f in frames['orange']], axis=0)
    ys, xs = np.nonzero(alpha_u > 0.5)
    x0, x1, y0, y1 = xs.min(), xs.max()+1, ys.min(), ys.max()+1
    pad = 4*SS; x0 = max(0, x0-pad); y0 = max(0, y0-pad); x1 = min(W*SS, x1+pad); y1 = min(H*SS, y1+pad)
    x1 = x0 + ((x1-x0)//SS)*SS; y1 = y0 + ((y1-y0)//SS)*SS
    outw, outh = (x1-x0)//SS, (y1-y0)//SS
    print('crop', outw, outh)
    for name, lst in frames.items():
        sheet = Image.new('RGBA', (outw*len(lst), outh), (0,0,0,0))
        for i, f in enumerate(lst):
            c = f[y0:y1, x0:x1]
            # premultiplied downsample
            pm = c.copy(); pm[...,:3] *= pm[...,3:4]
            pm = pm[:outh*SS, :outw*SS].reshape(outh, SS, outw, SS, 4).mean(axis=(1,3))
            a = pm[...,3:4]; rgb = np.where(a>1e-4, pm[...,:3]/np.maximum(a,1e-4), 0)
            if name == 'glow': rgb = pm[...,:3]; a = np.ones_like(a)  # additive
            im = np.concatenate([np.clip(rgb,0,1), a], -1)
            sheet.paste(Image.fromarray((im*255+0.5).astype(np.uint8), 'RGBA'), (i*outw, 0))
        TH = 256; tw = round(outw*TH/outh)
        small = Image.new('RGBA', (tw*len(lst), TH), (0,0,0,0))
        for i in range(len(lst)):
            fr = sheet.crop((i*outw, 0, (i+1)*outw, outh))
            if name != 'glow':
                arr = np.array(fr).astype(np.float32); arr[...,:3] *= arr[...,3:]/255.0
                fr = Image.fromarray(arr.astype(np.uint8),'RGBA').resize((tw,TH), Image.LANCZOS)
                a2 = np.array(fr).astype(np.float32); al = np.maximum(a2[...,3:],1e-3)/255.0
                a2[...,:3] = np.clip(a2[...,:3]/al,0,255); fr = Image.fromarray(a2.astype(np.uint8),'RGBA')
            else:
                fr = fr.resize((tw,TH), Image.LANCZOS)
            small.paste(fr, (i*tw, 0))
        small.save(os.path.join(outdir, f'car_{name}.png'))
        FW = tw
    open(os.path.join(outdir,'car_frames.txt'),'w').write(f'{len(yaws)} {FW} 256\n')
if __name__ == '__main__':
    main()
