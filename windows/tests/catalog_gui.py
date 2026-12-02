"""Local fixture, real WinHTTP + Windows GUI exercised under Wine; no real account or music."""
from pathlib import Path
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlsplit, parse_qs
from ctypes import CDLL, c_void_p, c_int, c_ulong, c_char_p
from ctypes.util import find_library
from subprocess import run, Popen, PIPE, STDOUT
from threading import Thread, Lock
from io import BytesIO
import getpass, json, re, time, os, sys
from PIL import Image, ImageDraw, ImageFont

T = Path(os.environ['VOLNA_STAGE']).resolve()
DISPLAY = os.environ.get('VOLNA_QA_DISPLAY', ':99')
PROFILE = os.environ.get('VOLNA_WINE_USER', getpass.getuser())
Q = T/'qa'
Q.mkdir(parents=True,exist_ok=True)
PREFIX = Q/'prefix'
ART = 'http://127.0.0.1:8913'
EXE = T/'fixture/VolnaPlayer.exe'
WINE = os.environ.get('VOLNA_WINE', '/usr/lib/wine/wine64')
env = {**os.environ,'DISPLAY':DISPLAY,'LIBGL_ALWAYS_SOFTWARE':'1','WINEDEBUG':'-all','WINEPREFIX':str(PREFIX),'PULSE_SERVER':'unix:'+str(Q/'pulse.sock'),'WINEDLLOVERRIDES':'mscoree,mshtml='}
LIB = PREFIX/'drive_c/VolnaQA'
TRACES=[]
LOCK=Lock()

cover_assets={}
for size in (100,1000):
    b=BytesIO(); im=Image.new('RGB',(size,size)); px=im.load()
    for y in range(size):
        for x in range(size):
            g=(x+y)/(2*size);px[x,y]=(int(19+40*g),int(34+25*g),int(60+74*g))
    d=ImageDraw.Draw(im); u=size/100
    for n in range(14,46,4):
        c=(129+n//2,157+n//2,216+n//3);d.ellipse(((50-n)*u,(47-n)*u,(50+n)*u,(47+n)*u),outline=c,width=max(1,int(u*.52)))
    d.ellipse((46*u,43*u,54*u,51*u),fill=(209,214,249))
    font=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf',int(9*u))
    d.text((size/2,size*.94),'POLYCHROME',anchor='ms',font=font,fill=(225,230,247))
    im.save(b,'JPEG',quality=90);cover_assets[size]=b.getvalue()

art0=[{'id':15,'name':'NTLXSQ?'},{'id':21,'name':'?VLNS?'},{'id':31,'name':'RONVXER'},{'id':42,'name':'TRXSHBXY'}]
def item(id,title,version=None,artist=art0,album='POLYCHROME · EP'):
    t=dict(id=id,title=title,artists=artist,durationMs=2750+(id%10)*30,albums=[dict(id=301,title=album)],coverUri=ART+'/cover/%%')
    if version:t['version']=version
    return t
tracks=[
    item(1001,'MONTAGEM POLYCHROME'),
    item(1002,'MONTAGEM POLYCHROME HARDSTYLE'),
    item(2001,'MONTAGEM POLYCHROME',artist=[{'id':32,'name':'Другой исполнитель'}],album='Отдельный релиз'),
    item(1003,'MONTAGEM POLYCHROME (Slowed)',artist=list(reversed(art0))),
    item(1004,'MONTAGEM POLYCHROME',version='Super Slowed'),
    item(3001,'Preview Only'),item(3002,'Expired 320'),
    item(1001,'Server duplicate should be ignored'),
]

ext_artists=[{'id':81,'name':'Zurvyy'},{'id':82,'name':'pomoc'}]
ext_namesake=[{'id':91,'name':'Zurvyy'},{'id':92,'name':'pomoc'}]
def ext(id,version='',album=411,duration=93000,artists=ext_artists):
    t=item(id,'EXTINC7',version,artists,'EXTINC7 · EP')
    t['albums'][0]['id']=album;t['durationMs']=duration
    return t
ext_original=ext(4101)
ext_slowed=ext(4102,album=411,duration=104000,artists=list(reversed(ext_artists)))
ext_slowed['title']='EXTINC7 (Slowed)'
ext_super=ext(4103,'Super Slowed',album=412,duration=117000)
ext_ultra=ext(4104,'Ultra Slowed',album=411,duration=132000)
ext_sped=ext(4105,'Sped Up',album=413,duration=83000)
ext_unrelated=ext(4191,'Super Slowed',album=411,artists=ext_namesake)
ext_blank=ext(4192,album=411)
ext_poison=ext(4193,'Hardstyle',album=999)
limited=dict(item(4201,'Single Note'),albums=[dict(id=421,title='Single Note')])


def format(id, rate, preview=False, direct=True, codec='mp3', url=None):
    return {'codec':codec,'bitrateInKbps':rate,'preview':preview,'direct':direct,
            'downloadInfoUrl':url or (ART+(f'/get-mp3/direct/{id}/{rate}.mp3' if direct else f'/descriptor/{id}/{rate}'))}

def formats(id, qualified):
    if id==1001:return [format(id,256),format(id,320)]
    if id==1002:return [format(id,192),format(id,320,True),format(id,320,codec='aac'),format(id,'320kbps'),format(id,320,url='http://127.0.0.1:8914/get-mp3/not-allowed'),format(id,'256',False,False)]
    if id==1003:return [format(id,320,'true'),format(id,128),format(id,192)]
    if id==1004:return [format(id,128)] if qualified else [format(id,192),format(id,128)]
    if id==2001:return [format(id,128)]
    if id==3001:return [format(id,320,True),format(id,256,True),format(id,320,codec='aac')]
    if id==3002:return [format(id,192),format(id,256),format(id,320)]
    if id in (4102,4103):return [format(id,192),format(id,320,True)]
    return []

PAYLOAD={}
for id,rate in [(1001,320),(1002,256),(1003,192),(1004,192),(2001,128),(3002,256),(3004,192),(4102,192),(4103,192)]:
    fn=Q/f'fixture-{id}-{rate}.mp3'
    if not fn.exists():
        run(['ffmpeg','-y','-hide_banner','-loglevel','error','-threads','1','-f','lavfi','-i',f'sine=frequency={420+id*.137}:sample_rate=44100',
             '-t','2.75','-ar','44100','-ac','2','-c:a','libmp3lame','-b:a',f'{rate}k','-write_xing','0','-id3v2_version','0',str(fn)],check=True)
    PAYLOAD[id,rate]=fn.read_bytes()
    assert PAYLOAD[id,rate][:1]==b'\xff'

class Server(BaseHTTPRequestHandler):
    protocol_version='HTTP/1.0'
    def log_message(self,*args):pass
    def send(self,code,data,typ):
        self.send_response(code);self.send_header('Content-Type',typ);self.send_header('Content-Length',str(len(data)));self.end_headers()
        if data:
            try:self.wfile.write(data)
            except (BrokenPipeError,ConnectionResetError):pass
    def json(self,obj,status=200):self.send(status,json.dumps(obj,ensure_ascii=False).encode(),'application/json; charset=utf-8')
    def do_GET(self):
        u=urlsplit(self.path);path=u.path
        auth=self.headers.get('Authorization','')
        isapi=path=='/search' or path.startswith(('/tracks/','/albums/'))
        with LOCK:TRACES.append((path,auth,parse_qs(u.query)))
        if isapi and auth!='OAuth volna-fixture-key':return self.json({},401)
        if not isapi and auth:return self.json({},403)
        if path=='/search':
            query=parse_qs(u.query).get('text',[''])[0]
            if query=='group test':result=tracks
            elif query=='second test':result=[item(3004,'Independent single')]
            elif query=='resolver test':result=[item(3004,'Optional resolver')]
            elif query.lower()=='extinc7':result=[ext_original] # exactly the first screenshot
            elif query.lower()=='extinc7 zurvyy pomoc':result=[ext_original,ext_blank,ext_unrelated]
            elif query.lower()=='extinc7 slowed':result=[ext_slowed]
            elif query=='extinc7 super slowed':result=[ext_super] # a user-initiated narrow-only search
            elif query.lower()=='extinc7 super slowed':result=[ext_super,ext_unrelated,ext_super]
            elif query.lower()=='extinc7 ultra slowed':result=[ext_ultra]
            elif query.lower()=='extinc7 sped up':result=[ext_sped]
            elif query.lower()=='single note':result=[limited]
            else:result=[]
            return self.json({'result':{'tracks':{'total':len(result),'results':result}}})
        if path=='/albums/411/with-tracks':
            slow={k:v for k,v in ext_slowed.items() if k not in ('albums','coverUri')}
            a={'id':411,'title':'EXTINC7 · EP','coverUri':ART+'/cover/%%','volumes':[[ext_original,ext_unrelated,slow],[ext_ultra]]}
            return self.json({'result':a})
        if path=='/albums/412/with-tracks':return self.json({'result':{'id':999,'volumes':[[ext_poison]]}})
        if path=='/albums/421/with-tracks':return self.json({'error':{'name':'rate limited'}},429)
        ep=re.fullmatch(r'/tracks/(\d+)(?::(\d+))?/download-info',path)
        if ep:return self.json({'result':formats(int(ep[1]),bool(ep[2]))})
        match=re.fullmatch(r'/cover/(100|1000)x\1',path)
        if match:return self.send(200,cover_assets[int(match[1])],'image/jpeg')
        descriptor=re.fullmatch(r'/descriptor/(\d+)/(\d+)',path)
        if descriptor:
            id,rate=descriptor.groups(); body=f'<download-info><host>127.0.0.1:8913</host><path>/{id}/{rate}.mp3</path><ts>a22bF8</ts><s>synthetic-only</s></download-info>'.encode()
            return self.send(200,body,'application/xml')
        media=re.fullmatch(r'/get-mp3/(?:direct|[a-f0-9]+/a22bF8)/(\d+)/(\d+)\.mp3',path)
        if media:
            id,rate=map(int,media.groups())
            if (id,rate)==(3002,320):return self.send(410,b'','text/plain')
            if (id,rate) not in PAYLOAD:return self.send(404,b'','text/plain')
            return self.send(200,PAYLOAD[id,rate],'audio/mpeg')
        return self.send(404,b'','text/plain')

# Drive native mouse and keyboard through the Wine X11 window.
os.environ['DISPLAY']=DISPLAY
x=CDLL(find_library('X11'));xt=CDLL(find_library('Xtst'))
x.XOpenDisplay.argtypes=[c_char_p];x.XOpenDisplay.restype=c_void_p
x.XStringToKeysym.argtypes=[c_char_p];x.XStringToKeysym.restype=c_ulong
x.XKeysymToKeycode.argtypes=[c_void_p,c_ulong];x.XKeysymToKeycode.restype=c_int
x.XFlush.argtypes=[c_void_p];x.XSync.argtypes=[c_void_p,c_int]
x.XSetInputFocus.argtypes=[c_void_p,c_ulong,c_int,c_ulong]
xt.XTestFakeKeyEvent.argtypes=[c_void_p,c_int,c_int,c_ulong]
xt.XTestFakeButtonEvent.argtypes=[c_void_p,c_int,c_int,c_ulong]
xt.XTestFakeMotionEvent.argtypes=[c_void_p,c_int,c_int,c_int,c_ulong]
dpy=x.XOpenDisplay(None);assert dpy

def xfocus():
    tree=run(['xwininfo','-display',DISPLAY,'-root','-tree'],stdout=PIPE,check=True,timeout=4).stdout.decode('utf-8','replace')
    candidates=[line for line in tree.splitlines() if 'volnaplayer.exe' in line.lower() and (sz:=re.search(r' (\d+)x(\d+)[+-]',line)) and int(sz[1])>=300 and int(sz[2])>=150]
    if not candidates:raise AssertionError(tree)
    xid=int(candidates[0].split()[0],16)
    x.XSetInputFocus(dpy,xid,2,0);x.XSync(dpy,0);time.sleep(.15)

def keys(*k):
    seq=[x.XKeysymToKeycode(dpy,x.XStringToKeysym(name.encode())) for name in k]
    assert all(seq),k
    for key in seq:xt.XTestFakeKeyEvent(dpy,key,1,0)
    for key in reversed(seq):xt.XTestFakeKeyEvent(dpy,key,0,0)
    x.XSync(dpy,0);time.sleep(.09)

def move(lx,ly,g):
    ox,oy,w,h,dpi,_=g
    xt.XTestFakeMotionEvent(dpy,0,round(ox+lx*dpi/96),round(oy+ly*dpi/96),0)
    x.XSync(dpy,0)

def click(lx,ly,g,button=1):
    move(lx,ly,g)
    xt.XTestFakeButtonEvent(dpy,button,1,0);xt.XTestFakeButtonEvent(dpy,button,0,0)
    x.XSync(dpy,0);time.sleep(.17)

def probe(*args, check=True):
    return run([WINE,str(Q/'window.exe'),*map(str,args)],env=env,stdout=PIPE,stderr=PIPE,check=check,timeout=12)

def geom():return tuple(map(int,probe().stdout.split()))

def open_catalog():
    # FindWindow can see the Win32 window before the first mapped D2D frame.
    # Retry the UI action only while the catalog is still closed.
    def opened():
        gg=geom()
        if gg[-1]:return gg
        xfocus();click(gg[2]-173,25,gg)
        gg=geom();return gg if gg[-1] else None
    try:return wait(opened,secs=10,msg='catalog visible')
    except AssertionError:
        shot('could-not-open');raise

def layout(g):
    W,H=(g[2+i]*96/g[4] for i in range(2));pw=min(W-26,782);ph=min(810,H-68);py=max(58,(H-ph)*.5)
    left=(W-pw)*.5+18;right=(W+pw)*.5-18
    return dict(left=left,right=right,listRight=right-10,top=py+229,height=ph-298,py=py,W=W,H=H)

def shot(name):
    g=geom()
    src=Q/'.root.png'
    run(['import','-display',DISPLAY,'-window','root',str(src)],check=True,timeout=8)
    x,y,w,h,_,_=g
    im=Image.open(src).convert('RGB').crop((x,y,x+w,y+h));im.save(Q/(name+'.png'))
    return im

def wait(call,secs=10,msg='condition'):
    end=time.monotonic()+secs
    while time.monotonic()<end:
        v=call()
        if v:return v
        time.sleep(.075)
    raise AssertionError('Timeout: '+msg)

def trace_subset(prefix):
    with LOCK:return [(path,auth,q) for path,auth,q in TRACES if path.startswith(prefix)]

def goquery(text):
    gg=geom();la=layout(gg)
    click(la['left']+50,la['py']+101,gg);probe('query',text)
    n=len(trace_subset('/search'));keys('Return')
    wait(lambda:any(q.get('text')==[text] for _,_,q in trace_subset('/search')[n:]),msg='search '+text);time.sleep(.48)
    return geom()

def submissions():return [path for path,_,_ in trace_subset('/tracks/')]

def wave_tag_remove(raw):
    assert raw.startswith(b'ID3\x03\x00\x00')
    size=0
    for b in raw[6:10]:size=(size<<7)|b
    return raw[10+size:]

def check_media(id,rate,title):
    found=[p for p in LIB.glob('*.mp3') if wave_tag_remove(p.read_bytes())==PAYLOAD[id,rate]]
    assert len(found)==1,[p.name for p in LIB.glob('*.mp3')]
    p=found[0]
    metadata=json.loads(run(['ffprobe','-v','error','-show_streams','-show_format','-of','json',str(p)],stdout=PIPE,check=True).stdout)
    audio=next(s for s in metadata['streams'] if s['codec_type']=='audio')
    assert audio['codec_name']=='mp3' and int(audio['bit_rate'])==rate*1000,(id,audio['bit_rate'])
    assert float(metadata['format']['duration'])>2.5
    assert metadata['format']['tags']['title']==title,(id,metadata['format']['tags'])
    img=next(s for s in metadata['streams'] if s['codec_type']=='video')
    assert img['width']==1000 and img['height']==1000
    print(f'MP3_OK {id} · {rate} kbps · {title}',flush=True)

def discovery_probe():
    """Exercise the actual production search flow, linked against the fixture-only host."""
    n=len(trace_subset('/search'));m=len(trace_subset('/albums/'))
    pop=run([WINE,str(Q/'discovery.exe')],env=env,stdout=PIPE,stderr=PIPE,check=True,timeout=35)
    print(pop.stdout.decode('utf-8','replace').strip(),flush=True)
    searches=[q['text'][0].lower() for _,_,q in trace_subset('/search')[n:]]
    releases=[p for p,_,_ in trace_subset('/albums/')[m:]]
    assert releases==['/albums/411/with-tracks','/albums/412/with-tracks','/albums/421/with-tracks'],releases
    assert 'extinc7 super slowed' in searches and 'extinc7 sped up' in searches
    assert searches[-1]=='single note' and searches.count('single note')==1,searches
    assert all(p in ('/search','/albums/411/with-tracks','/albums/412/with-tracks','/albums/421/with-tracks')
               for p,a,_ in TRACES if a and not p.startswith('/tracks/'))



def test():
    config=PREFIX/f'drive_c/users/{PROFILE}/AppData/Roaming/VolnaPlayer';config.mkdir(parents=True,exist_ok=True)
    (config/'settings.ini').write_bytes(('[Player]\r\nFolder=C:\\VolnaQA\r\nVolume=74\r\nNormalizeLoudness=0\r\n').encode('utf-16'))
    (config/'playback.json').unlink(missing_ok=True)
    LIB.mkdir(parents=True,exist_ok=True)
    for p in LIB.iterdir():
        if p.is_file():p.unlink()
    local=PREFIX/f'drive_c/users/{PROFILE}/AppData/Local/VolnaPlayer/yandex-music-3.2.2-r1'
    if (local/'ready').exists():(local/'ready').unlink()
    log=(Q/'wine-gui.log').open('wb')
    proc=Popen([WINE,str(EXE)],env=env,stdout=log,stderr=STDOUT)
    srv=ThreadingHTTPServer(('127.0.0.1',8913),Server)
    Thread(target=srv.serve_forever,daemon=True).start()
    try:
        wait(lambda:probe(check=False).returncode==0,secs=16,msg='main window')
        gg=geom();assert gg[2:4]==(430,640),gg
        open_catalog()
        assert int(probe('token-length').stdout)>0  # known synthetic fixture
        keys('F11');time.sleep(.22)
        gg=goquery('group test');la=layout(gg)
        assert la['W']>=1200,gg
        start=la['top'];xx=(la['left']+la['listRight'])*.5
        shot('collapsed-wide')
        assert not submissions()
        click(la['left']+145,start+27,gg)
        shot('expanded-wide')
        assert not submissions(),submissions()
        ax=la['listRight']-66
        # User can choose a specific variant without downloading the group.
        click(ax,start+116+90+36,gg)
        wait(lambda:len(list(LIB.glob('*.mp3')))==1,msg='hardstyle 256 fallback');check_media(1002,256,'MONTAGEM POLYCHROME HARDSTYLE')
        assert submissions()==['/tracks/1002:301/download-info','/tracks/1002/download-info'],submissions()
        assert len(trace_subset('/descriptor/1002/256'))==1
        # Close with left arrow, reopen with Enter, select original with arrows.
        keys('Left');keys('Return');keys('Down');keys('Return')
        wait(lambda:len(list(LIB.glob('*.mp3')))==2,msg='original 320');check_media(1001,320,'MONTAGEM POLYCHROME')
        assert [p for p in submissions() if '/1001' in p]==['/tracks/1001:301/download-info']
        # Batch must skip family members even while some are still queueable.
        click(la['right']-80,la['py']+208,gg)
        wait(lambda:len(list(LIB.glob('*.mp3')))==4,msg='single-only batch and stale media fallback')
        check_media(2001,128,'MONTAGEM POLYCHROME');check_media(3002,256,'Expired 320')
        assert not any(p.startswith(('/tracks/1003','/tracks/1004')) for p in submissions()),submissions()
        click(ax,start+116+90*2+36,gg)
        wait(lambda:len(list(LIB.glob('*.mp3')))==5,msg='slowed 192');check_media(1003,192,'MONTAGEM POLYCHROME (Slowed)')
        click(ax,start+116+90*3+36,gg)
        wait(lambda:len(list(LIB.glob('*.mp3')))==6,msg='super slowed 192 on same id');check_media(1004,192,'MONTAGEM POLYCHROME (Super Slowed)')
        time.sleep(.35);shot('saved-wide')
        assert not list(LIB.glob('*.part'))
        media=[(p,a) for p,a,_ in trace_subset('/get-mp3/')]
        assert all(not a for _,a in media)
        assert all(not re.search(r'/(1002|1003|1004)/320\.mp3$',p) and '/3001/' not in p for p,_ in media),media
        assert any('/3002/320.mp3' in p for p,_ in media) and any('/3002/256.mp3' in p for p,_ in media),media
        before=len(submissions());keys('F11');time.sleep(.20);gg=geom();la=layout(gg)
        assert gg[2:4]==(430,640),gg
        # Expand in the compact layout and move through all variable-height rows.
        keys('Home');keys('Left');shot('collapsed-compact');keys('Right');shot('expanded-compact');
        keys('Down');keys('Down');keys('Down');keys('Down');shot('choices-compact');keys('End');shot('end-compact')
        scrolltrack=la['listRight']+6
        move(scrolltrack,la['top']+la['height']-23,gg)
        xt.XTestFakeButtonEvent(dpy,1,1,0);x.XSync(dpy,0);time.sleep(.13)
        move(scrolltrack,la['top']+9,gg);time.sleep(.17)
        xt.XTestFakeButtonEvent(dpy,1,0,0);x.XSync(dpy,0);time.sleep(.19);shot('scrollbar-compact')
        assert len(submissions())==before
        gg=goquery('second test');shot('new-search-compact')
        assert len(submissions())==before
        assert trace_subset('/search')[-1][2].get('text')==['second test']
        discovery_probe()
        keys('F11');time.sleep(.23)
        gg=goquery('EXTINC7');la=layout(gg);start=la['top']
        assert gg[2]>1000 and len(submissions())==before
        shot('extinc7-from-one-hit')
        click(la['right']-81,la['py']+208,gg) # family-only search must not batch
        assert len(submissions())==before
        click(la['left']+149,start+25,gg)
        shot('extinc7-group-expanded')
        ax=la['listRight']-65
        # Original, Slowed and Ultra came from the linked release; Super Slowed
        # and Sped Up required targeted follow-up. Select the two different paths.
        click(ax,start+116+90+35,gg)
        wait(lambda:'/tracks/4102:411/download-info' in submissions(),msg='album-discovered Slowed')
        wait(lambda:len(list(LIB.glob('*.mp3')))==7,msg='album-discovered Slowed media');check_media(4102,192,'EXTINC7 (Slowed)')
        click(ax,start+116+90*3+35,gg)
        wait(lambda:'/tracks/4103:412/download-info' in submissions(),msg='query-discovered Super Slowed')
        wait(lambda:len(list(LIB.glob('*.mp3')))==8,msg='query-discovered Super Slowed media');check_media(4103,192,'EXTINC7 (Super Slowed)')
        assert all(re.search(r'/tracks/41(02|03)(:|/)',path) for path in submissions()[before:]),submissions()
        shot('extinc7-exact-downloads')
        print('GUI_EXTINC7_PASS: a single EXTINC7 query finds versions; album + targeted search, manual selection by true ID',flush=True)
        # At least one selected fixture has made it into playback/session as before.
        out=run(['pactl','list','short','sinks'],env=env,stdout=PIPE,check=True).stdout.decode()
        assert 'volna' in out
        print('GUI_CATALOG_PASS: group of 4 distinct IDs, keyboard+mouse, correct tag and untouched MP3 frames; batch excludes families and previews',flush=True)
    finally:
        try:probe('close',check=False)
        except Exception:pass
        try:proc.wait(timeout=6)
        except Exception:proc.kill();proc.wait()
        srv.shutdown();srv.server_close();log.close()
        with LOCK:
            safe=[dict(path=p,authorized=bool(a),query=q) for p,a,q in TRACES]
        (Q/'catalog-traces.json').write_text(json.dumps(safe,indent=2))

def release_smoke():
    # No personal credential or live catalog traffic during this check.
    with (Q/'wine-release.log').open('wb') as log:
        proc=Popen([WINE,str(T/'release/VolnaPlayer.exe')],env=env,stdout=log,stderr=STDOUT)
        try:
            wait(lambda:probe(check=False).returncode==0,secs=16,msg='release main window')
            gg=geom();assert gg[2:4]==(430,640),gg
            open_catalog()
            assert int(probe('token-length').stdout)==0
            shot('release-compact-idle')
            keys('Escape');assert not geom()[-1]
            assert proc.poll() is None
            print('GUI_RELEASE_SMOKE_PASS: built production executable, native window and catalog in Wine; OAuth field starts empty',flush=True)
        finally:
            try:probe('close',check=False)
            except Exception:pass
            try:proc.wait(timeout=6)
            except Exception:proc.kill();proc.wait()

if __name__=='__main__':
    test()
    if '--release' in sys.argv:release_smoke()

