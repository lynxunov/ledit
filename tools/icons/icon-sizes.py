#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Regenerates every installed size of both logos (16-512 px, the sizes of
# the hicolor theme) from the 1254 px raster in data/icons/src/*.svg
# (1.3.1/1.3.2, D-ICON-4, D-ICON-5): 16-48 px cut close to the drawing with
# a small margin, 64 px and up with the designed padding; reduced in two
# Lanczos steps with premultiplied alpha, the small ones lightly sharpened.
# No scalable icon is installed: the SVG only wraps that raster, and an icon
# theme picks it for every size without a PNG of its own (18, 28, 40 px …),
# where librsvg's reduction of the 1254 px raster aliases badly.
# 1.3.3 (D-ICON-6): 16-48 px with more colour and contrast; the 22 px icon is
# also made to look like a native 18 px icon when a panel shows it at 18 px
# (GNOME Shell asks for 18 px, gets the 22 px PNG and lets the GPU sample it
# down bilinearly): least squares over the bilinear sampling, kept close to
# the plain 22 px icon.
# Needs Pillow and NumPy. usage: tools/icons/icon-sizes.py
import base64, re, io, sys
import numpy as np
from PIL import Image, ImageFilter, ImageEnhance
def svg_raster(p):
    s=open(p).read(); m=re.search(r'base64,([A-Za-z0-9+/=\s]+)"',s)
    return Image.open(io.BytesIO(base64.b64decode(re.sub(r'\s','',m.group(1))))).convert('RGBA')
def padded(src, size):
    mid=src.resize((size*2,size*2),Image.LANCZOS) if src.width>size*2 else src
    return mid.resize((size,size),Image.LANCZOS)
SAT, CON = 1.25, 1.15   # small sizes: colour and contrast (1.3.3)
def small(src, size, margin, sat=SAT, con=CON):
    a=src.getchannel('A').point(lambda v:255 if v>8 else 0); x0,y0,x1,y1=a.getbbox()
    side=max(x1-x0,y1-y0); side=int(side/(1-2*margin)); cx=(x0+x1)/2; cy=(y0+y1)/2
    box=(int(cx-side/2),int(cy-side/2),int(cx-side/2)+side,int(cy-side/2)+side)
    c=Image.new('RGBA',(side,side),(0,0,0,0)); c.alpha_composite(src.crop((max(0,box[0]),max(0,box[1]),min(src.width,box[2]),min(src.height,box[3]))),(max(0,-box[0]),max(0,-box[1])))
    # two-step: box-ish reduce to 4x then lanczos (premultiplied in Pillow)
    mid=c.resize((size*4,size*4),Image.LANCZOS); out=mid.resize((size,size),Image.LANCZOS)
    rgb=ImageEnhance.Contrast(ImageEnhance.Color(out.convert('RGB')).enhance(sat)).enhance(con)
    rgb=rgb.filter(ImageFilter.UnsharpMask(radius=0.6 if size<=24 else 0.8, percent=90 if size<=24 else 60, threshold=0))
    r,g,b=rgb.split(); return Image.merge('RGBA',(r,g,b,out.getchannel('A')))

def bilinear_matrix(n_out, n_in):
    # GPU bilinear sampling at pixel centres (texture edge clamped)
    a=np.zeros((n_out,n_in))
    for j in range(n_out):
        x=(j+0.5)*n_in/n_out-0.5; x0=int(np.floor(x)); f=x-x0
        for k,w in ((x0,1-f),(x0+1,f)):
            a[j,min(max(k,0),n_in-1)]+=w
    return a
def premul(im):
    a=np.asarray(im.convert('RGBA')).astype(np.float64)/255; a[...,:3]*=a[...,3:]; return a
def unpremul(a):
    a=a.copy(); al=np.clip(a[...,3:],1e-6,1); a[...,:3]=np.clip(a[...,:3]/al,0,1); a[...,3:]=np.clip(a[...,3:],0,1)
    return Image.fromarray(np.round(a*255).astype(np.uint8),'RGBA')
def for_display(big, target, lam=0.25, steps=3000, rate=0.5):
    # the icon of size big.size that, sampled down bilinearly to target.size,
    # comes closest to target, and stays close to big (premultiplied alpha)
    x0=premul(big); t=premul(target); A=bilinear_matrix(t.shape[0],x0.shape[0]); x=x0.copy()
    for _ in range(steps):
        r=np.einsum('ij,jkc,lk->ilc',A,x,A)-t
        x-=rate*(np.einsum('ji,jkc,kl->ilc',A,r,A)+lam*(x-x0))
        x[...,3]=np.clip(x[...,3],0,1); x[...,:3]=np.clip(x[...,:3],0,x[...,3:4])
    return unpremul(x)
if __name__=='__main__':
    import os
    root=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','..','data','icons')
    for name,svg in [('light','org.example.GeditObsidianite-light.svg'),('dark','org.example.GeditObsidianite.svg')]:
        src=svg_raster(os.path.join(root,'src',svg)); print(name,src.size)
        out=lambda s: os.path.join(root,'org.example.GeditObsidianite%s-%dx%d.png'%('-light' if name=='light' else '',s,s))
        for s,m in [(16,0.015),(24,0.015),(32,0.03),(36,0.035),(48,0.04)]:
            small(src,s,m).save(out(s))
        # 22 px: also the 18 px of GNOME Shell's panels (D-ICON-6)
        for_display(small(src,22,0.015), small(src,18,0.015)).save(out(22))
        for s in [64,72,96,128,192,256,512]:
            padded(src,s).save(out(s))
