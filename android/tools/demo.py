from pathlib import Path
import math, subprocess
from PIL import Image, ImageDraw, ImageFont
import numpy as np
root=Path(__file__).resolve().parents[1]/'assets'
root.mkdir(exist_ok=True)
fonts=Path('/usr/share/fonts/truetype/dejavu')
def font(s,kind='Bold'):return ImageFont.truetype(str(fonts/('DejaVuSans'+('-'+kind if kind else '')+'.ttf')),s)
def cover(name, title, ix):
    N=700;y,x=np.mgrid[0:N,0:N];xn=x/N;yn=y/N
    rng=np.random.default_rng(219+ix)
    rich=np.array([[80.,71,176],[161.,74,115],[58.,97,160]][ix]); dark=np.array([[14,14,35],[25,17,41],[12,25,52]][ix]);
    bloom=np.exp(-(((xn-.65)**2/0.23+(yn-.4)**2/0.38)*2.1)); glow=np.exp(-((xn-.62)**2+(yn-.45)**2)*28)
    z=np.sqrt((xn-.66)**2+(yn-.46)**2)
    base=dark+(rich-dark)*bloom[...,None]+13*glow[...,None]
    ring=np.maximum(0,np.sin(z*430+np.sin(xn*6+yn*9)*.52))**11
    base+=ring[...,None]*(14*glow[...,None]+2)+rng.normal(0,1.9,(N,N,1));
    im=Image.fromarray(np.uint8(np.clip(base,0,255)),'RGB');d=ImageDraw.Draw(im,'RGBA')
    center=(437,343);colors=[(153,143,253),(250,160,142),(113,213,235)];c=colors[ix];
    for i in range(20):
      r=46+i*5.2
      d.ellipse((center[0]-r,center[1]-r,center[0]+r,center[1]+r),outline=(*c,55+4*i),width=2 if i%5==0 else 1)
    pts=[]
    for j in range(651):
      xx=24+j
      yy=373+(36+29*math.exp(-((xx-410)/157)**2))*math.sin(xx/93+ix*.68)+24*math.cos(xx/48)*math.sin(xx/338)
      pts.append((xx,yy))
    for i in range(9):d.line([(xx,yy+i*7) for xx,yy in pts],fill=(*c,170-i*15),width=2)
    d.line((44,99,656,99),fill=(232,225,255,76),width=1);d.line((44,614,656,614),fill=(232,225,255,76),width=1)
    d.text((44,41),'ВОЛНА   /   ЗАПИСИ',font=font(20),fill=(239,237,255,220))
    d.text((657,43),f'0{ix}   •',font=font(18),anchor='ra',fill=(*c,235))
    lines=title.split('\n');u=565-(len(lines)-1)*55
    for line in lines:d.text((39,u),line,font=font(67),anchor='lb',fill=(250,245,255,248),stroke_width=0);u+=69
    d.text((45,650),('СВОЯ МУЗЫКА НА СВОЕЙ ЧАСТОТЕ' if not ix else 'ЭФИР 01   /   ВОЛНА ORIGINAL'),font=font(15),fill=(235,230,255,183))
    d.text((656,650),'33⅓ RPM',font=font(14),anchor='ra',fill=(*c,235))
    im.save(root/name,quality=89,optimize=True)
cover('sleeve.jpg','СВОЯ\nЧАСТОТА',0)
cover('demo1.jpg','ЛИНИЯ\nПРИБОЯ',1)
cover('demo2.jpg','ПОСЛЕ\nПОЛУНОЧИ',2)
rate=44100
for num in (1,2):
    dur=38+num*4; n=rate*dur; t=np.arange(n)/rate
    beat=.55 if num==1 else .64; k=np.floor(t/beat).astype(np.int32); q=t-k*beat; chord=(k//8)%4
    notes=np.array([48,55,53,46] if num==1 else [45,48,43,50]); rootf=440*2.**((notes[chord]-69)/12.)
    rphase=2*np.pi*np.cumsum(rootf)/rate
    tone=np.sin(rphase*.5)*np.exp(-3.1*q)*.095
    kick=np.sin(2*np.pi*(52*q+14*.038*(1-np.exp(-q/.038))))*np.exp(-q*18)*.46
    hats=np.random.default_rng(100+num).normal(0,1,n)*np.exp(-q*55)*np.where(k%2==1,.054,.021)
    prompt=np.sin(2*np.pi*(t*.19+num*.07))
    pad=[]
    for i,offset in enumerate((0,7,12,15)):
        ph=2*np.pi*np.cumsum(rootf*2.**(offset/12))/rate
        wave=np.sin(ph+np.sin(2*np.pi*t*(.19+i*.043))*.11)+.16*np.sin(ph*2)
        pad.append(wave*(.43+.4*np.maximum(0,prompt))* (.031-i*.0035))
    m=(k//2)%8; arpnotes=np.array([12,19,15,24,22,15,19,27]); arp_f=rootf*2.**(arpnotes[m]/12.); arpph=np.cumsum(arp_f)*2*np.pi/rate
    arpenv=(1-np.exp(-q*100))*np.exp(-q*7)*(np.where(k%2==0,1,.38)); arp=(np.sin(arpph)+.24*np.sin(arpph*3))*arpenv*.083
    tail=np.roll(arp,int(rate*beat*.72))*.35; tail[:int(rate*beat)]=0
    env=np.minimum(1,t/.29)*np.minimum(1,(dur-t)/1.7)
    left=(tone+kick+hats+pad[0]+pad[1]*.8+pad[2]*.62+pad[3]+arp+tail*.4)*env
    right=(tone+kick+hats+pad[0]*.91+pad[1]+pad[2]+pad[3]*.64+arp*.78+tail)*env
    buf=(np.stack((left,right),axis=1)*32767).clip(-32768,32767).astype('<i2').tobytes()
    subprocess.run(['ffmpeg','-v','error','-y','-f','s16le','-ar',str(rate),'-ac','2','-i','pipe:0','-b:a','128k','-movflags','+faststart',str(root/f'demo{num}.m4a')],input=buf,check=True)
print('DEMO_ASSETS_READY')
