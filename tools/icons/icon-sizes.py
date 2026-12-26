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
# Needs Pillow. usage: tools/icons/icon-sizes.py
import base64, re, io, sys
from PIL import Image, ImageFilter
def svg_raster(p):
    s=open(p).read(); m=re.search(r'base64,([A-Za-z0-9+/=\s]+)"',s)
    return Image.open(io.BytesIO(base64.b64decode(re.sub(r'\s','',m.group(1))))).convert('RGBA')
def padded(src, size):
    mid=src.resize((size*2,size*2),Image.LANCZOS) if src.width>size*2 else src
    return mid.resize((size,size),Image.LANCZOS)
def small(src, size, margin):
    a=src.getchannel('A').point(lambda v:255 if v>8 else 0); x0,y0,x1,y1=a.getbbox()
    side=max(x1-x0,y1-y0); side=int(side/(1-2*margin)); cx=(x0+x1)/2; cy=(y0+y1)/2
    box=(int(cx-side/2),int(cy-side/2),int(cx-side/2)+side,int(cy-side/2)+side)
    c=Image.new('RGBA',(side,side),(0,0,0,0)); c.alpha_composite(src.crop((max(0,box[0]),max(0,box[1]),min(src.width,box[2]),min(src.height,box[3]))),(max(0,-box[0]),max(0,-box[1])))
    # two-step: box-ish reduce to 4x then lanczos (premultiplied in Pillow)
    mid=c.resize((size*4,size*4),Image.LANCZOS); out=mid.resize((size,size),Image.LANCZOS)
    rgb=out.convert('RGB').filter(ImageFilter.UnsharpMask(radius=0.6 if size<=24 else 0.8, percent=90 if size<=24 else 60, threshold=0))
    r,g,b=rgb.split(); return Image.merge('RGBA',(r,g,b,out.getchannel('A')))
if __name__=='__main__':
    import os
    root=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','..','data','icons')
    for name,svg in [('light','org.example.GeditObsidianite-light.svg'),('dark','org.example.GeditObsidianite.svg')]:
        src=svg_raster(os.path.join(root,'src',svg)); print(name,src.size)
        out=lambda s: os.path.join(root,'org.example.GeditObsidianite%s-%dx%d.png'%('-light' if name=='light' else '',s,s))
        for s,m in [(16,0.02),(22,0.03),(24,0.03),(32,0.04),(36,0.045),(48,0.05)]:
            small(src,s,m).save(out(s))
        for s in [64,72,96,128,192,256,512]:
            padded(src,s).save(out(s))
