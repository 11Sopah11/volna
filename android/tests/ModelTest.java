package ru.volna.player;

import org.json.*;
import java.util.*;
import java.util.stream.Collectors;

public class ModelTest {
    static void ok(boolean value,String message){if(!value)throw new AssertionError(message);}
    static Catalog.Song song(int id,String title,String version,long artist) throws Exception{
        JSONObject j=new JSONObject().put("id",id).put("title",title).put("version",version).put("durationMs",44000)
            .put("artists",new JSONArray().put(new JSONObject().put("name","NTLXSQ?").put("id",artist)))
            .put("albums",new JSONArray().put(new JSONObject().put("id",313).put("title","Polychrome")));
        return Catalog.parse(j);
    }
    public static void main(String[] args) throws Exception {
        Catalog.Song a=song(101,"MONTAGEM POLYCHROME","",1);
        Catalog.Song b=song(102,"MONTAGEM POLYCHROME HARDSTYLE","",1);
        Catalog.Song c=song(103,"MONTAGEM POLYCHROME (Slowed)","Slowed",1);
        Catalog.Song d=song(104,"Montagem  Polychrome","Super Slowed",1);
        Catalog.Song other=song(201,"Montagem Polychrome","",32);
        List<Catalog.Family> families=Catalog.group(Arrays.asList(b,other,a,d,c,song(31,"A", "",7),song(32,"A","",7)));
        ok(families.size()==4,"separate artist ID, plain duplicate names stay separate");
        Catalog.Family f=families.get(0);ok(f.main()==a&&f.songs.size()==4&&f.songs.contains(other)==false,"same artist family and original first");
        ok(c.name.full.equals("MONTAGEM POLYCHROME (Slowed)")&&d.name.full.endsWith("(Super Slowed)"),"separate title metadata");
        ok(Catalog.title("Дождь — ЗАМЕДЛЕННАЯ ВЕРСИЯ","").base.equals("Дождь"),"Cyrillic suffix");
        ok(Catalog.title("Дождь (feat. Мы)","").label.isEmpty(),"title credit preserved");
        List<Integer> rates=new ArrayList<>(Arrays.asList(192,320,128,256,384,96));rates.sort(Catalog::compareRate);
        ok(rates.equals(Arrays.asList(320,384,256,192,128,96)),"320, closest available, higher on tie");
        ok(Catalog.bitrate("320.0")==0&&Catalog.bitrate("-320")==0&&Catalog.bitrate("320")==320,"rate validation");
        ok(!Catalog.preview(false)&&Catalog.preview(true)&&Catalog.preview("true")&&Catalog.preview(1)&&!Catalog.preview(null),"preview filtering");
        ok(Catalog.allowed("https://api.music.yandex.net/search",true)&&!Catalog.allowed("https://evil.example/?auth=1",true),"API host check");
        ok(Catalog.allowed("https://storage.yandex.net/get-mp3/1",false)&&!Catalog.allowed("https://storage.yandex.net@localhost/get-mp3/1",false),"media host check");
        Lyrics.Text l=new Lyrics.Text("[offset:125]\n[ar:Title]\n[00:00.70]Первая\n[00:03.10][00:05.001]Вторая\nОбычная", "fixture");
        ok(l.timed()&&l.rows.size()==4&&l.rows.get(0).at==825&&l.rows.get(2).at==5126,"LRC sync with offset");
        ok(l.index(200)==-1&&l.index(3999)==1&&Lyrics.stamp(12345).equals("[00:12.34]"),"seek and stamp");
        String russ="[00:01.00]Проверка";ok(Lyrics.decode(russ.getBytes(java.nio.charset.Charset.forName("windows-1251"))).equals(russ),"legacy local lyric encoding");
        AudioInspect.Meter low=new AudioInspect.Meter(48000),high=new AudioInspect.Meter(48000),beat=new AudioInspect.Meter(48000);
        for(int i=0;i<48000*4;i++){
            double x=2*Math.PI*i*1000/48000.0,q=(i/48000.0)%0.5;float sine=(float)Math.sin(x);
            low.sample(.03f*sine,.03f*sine);high.sample(.3f*sine,.3f*sine);
            float s=(float)(Math.sin(2*Math.PI*86*q)*.48*Math.exp(-q*30));beat.sample(s,s);
        }
        AudioInspect.Result lo=low.finish(),hi=high.finish(),br=beat.finish();
        ok(Math.abs(hi.lufs-lo.lufs-20)<.03&&lo.gain>hi.gain,"K-weighted level and bounded gain");
        ok(br.pulses.length>=7&&br.pulses.length<=8,"one pulse on each separated bass attack: "+br.pulses.length);
        ok(br.count==1+4000/AudioInspect.HOP&&br.band(40,13)>br.band(40,0),"centered spectral frames are derived from audio");
        System.out.println("MODEL_PASS: 4 versions / distinct IDs; closest full MP3; LRC timing; stereo spectral analysis and normalization");
    }
}
