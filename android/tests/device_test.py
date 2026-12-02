"""ADB smoke test for the release APK on an isolated Android emulator.

Use a clean emulator and default local media settings. No user credentials/network.
"""
from pathlib import Path
import os, re, subprocess, time, xml.etree.ElementTree as ET

Q = Path(os.environ.get('VOLNA_ANDROID_STAGE', 'build/device-qa')).resolve()
ADB = os.environ.get('VOLNA_ADB','adb')
SERIAL = os.environ.get('ANDROID_SERIAL','')
PKG = 'ru.volna.player'


def cmd(*args,timeout=32):
    return subprocess.check_output([ADB,'-s',SERIAL,*args],stderr=subprocess.STDOUT,timeout=timeout).decode('utf-8','replace')


def shell(*args,timeout=32):
    return cmd('shell',*args,timeout=timeout)


def snap(name):
    output=subprocess.check_output([ADB,'-s',SERIAL,'exec-out','screencap','-p'],timeout=18)
    if output[:8]==b'\x89PNG\r\n\x1a\n':(Q/(name+'.png')).write_bytes(output)


def nodes():
    s=shell('uiautomator','dump','--compressed','/sdcard/volna-window.xml',timeout=28)
    if 'dumped' not in s:raise RuntimeError(s)
    return list(ET.fromstring(shell('cat','/sdcard/volna-window.xml',timeout=8)).iter('node'))


def tap(label, optional=False):
    items=nodes()
    for n in items:
        if label in (n.get('content-desc'),n.get('text')):
            a=re.findall(r'-?\d+',n.get('bounds',''))
            if len(a)!=4:continue
            x,y,X,Y=map(int,a);shell('input','tap',str((x+X)//2),str((y+Y)//2));return True
    if optional:return False
    raise AssertionError(f'{label!r} missing: '+str([(n.get('text'),n.get('content-desc')) for n in items if n.get('text') or n.get('content-desc')]))


def session():
    logs=shell('dumpsys','media_session',timeout=15)
    j=logs.find('ru.volna.player');section=logs[j:] if j>=0 else ''
    if 'PlaybackState' not in section:return None,section
    st=re.search(r'PlaybackState\s*\{state=(\d+)',section)
    return (int(st[1]) if st else None),section


def wait(fn, wanted, message, seconds=24):
    end=time.monotonic()+seconds
    v=None
    while time.monotonic()<end:
        v=fn()
        if wanted(v):return v
        time.sleep(.55)
    raise AssertionError(message+'; '+str(v)[-2200:])


def state(wanted=None, title=None, repeat=None):
    return wait(session, lambda x:(wanted is None or x[0]==wanted) and (title is None or title in x[1]) and
                (repeat is None or repeat in x[1]),f'state {wanted}, title {title}, repeat {repeat}')


def main():
    if not SERIAL.startswith('emulator-') or os.environ.get('VOLNA_ALLOW_TEST_DATA_RESET')!='1':
        raise SystemExit('Select a disposable emulator via ANDROID_SERIAL; opt in with VOLNA_ALLOW_TEST_DATA_RESET=1.')
    Q.mkdir(parents=True,exist_ok=True)
    disconnected=shell('getprop','sys.boot_completed').strip()!='1'
    if disconnected:raise RuntimeError('Boot not complete')
    for property in ['window_animation_scale','transition_animation_scale','animator_duration_scale']:
        shell('settings','put','global',property,'0')
    shell('settings','put','system','screen_off_timeout','300000')
    shell('input','keyevent','KEYCODE_WAKEUP');shell('wm','dismiss-keyguard')
    shell('am','force-stop',PKG);shell('pm','clear',PKG)
    cmd('logcat','-c')
    launch=shell('am','start','-W','-n',PKG+'/.PlayerActivity',timeout=100)
    assert 'Status: ok' in launch,launch
    snap('volna-idle');tap('Послушать демо');state(3,'Линия прибоя');snap('volna-player')
    tap('Повторить трек');state(3,'Линия прибоя','Повтор включён')
    shell('input','keyevent','KEYCODE_HOME');assert state(3,'Линия прибоя')[0]==3
    sv=shell('dumpsys','activity','services',PKG,timeout=18)
    assert 'isForeground=true' in sv and 'PlaybackService' in sv,sv
    shell('cmd','statusbar','expand-settings');time.sleep(1.3);snap('volna-media-card')
    repeat_found=False
    try:
        repeat_found=tap('Повтор включён',optional=True)
        if repeat_found:
            state(3,repeat='Повторить трек');tap('Повторить трек');state(3,repeat='Повтор включён')
    except (RuntimeError,subprocess.TimeoutExpired):pass
    shell('cmd','statusbar','collapse')
    shell('input','keyevent','KEYCODE_SLEEP');state(3)
    shell('cmd','media_session','dispatch','pause');state(2)
    shell('cmd','media_session','dispatch','play');state(3)
    shell('cmd','media_session','dispatch','next');state(3,'После полуночи')
    # First Previous restarts a track if its playhead has already advanced.
    shell('cmd','media_session','dispatch','previous');
    if 'Линия прибоя' not in session()[1]:shell('cmd','media_session','dispatch','previous')
    state(3,'Линия прибоя')
    notif=shell('dumpsys','notification','--noredact',timeout=15)
    (Q/'notification-dump.txt').write_text(notif)
    assert PKG in notif and ('Icon(typ=BITMAP' in notif or 'android.largeIcon' in notif),'notification artwork missing'
    print('DEVICE_MEDIA_PASS: Android '+shell('getprop','ro.build.version.release').strip()+', active foreground service, media metadata, Play/Pause and next/prev after Home and screen sleep; repeat is present in MediaSession; SystemUI repeat tap='+str(repeat_found),flush=True)
    shell('cmd','media_session','dispatch','pause');state(2)
    shell('input','keyevent','KEYCODE_WAKEUP');shell('wm','dismiss-keyguard');shell('am','start','-W','-n',PKG+'/.PlayerActivity',timeout=45)
    tap('Медиатека');snap('volna-library');tap('Скачать');snap('volna-catalog');tap('Настройки');snap('volna-settings');
    crashes=cmd('logcat','-b','crash','-d',timeout=18);assert 'Process: '+PKG not in crashes,crashes[-5000:]
    print('DEVICE_UI_PASS: native player, library, catalog and settings',flush=True)


if __name__=='__main__':main()
