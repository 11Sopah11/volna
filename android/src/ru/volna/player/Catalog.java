package ru.volna.player;

import android.content.*;
import android.graphics.Bitmap;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.os.SystemClock;
import android.provider.MediaStore;
import android.security.keystore.*;
import android.util.Base64;
import android.util.LruCache;
import org.json.*;
import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.security.*;
import java.util.*;
import java.util.concurrent.*;
import java.util.function.Consumer;
import java.util.regex.*;
import javax.crypto.*;
import javax.crypto.spec.GCMParameterSpec;

/** Authorised by-ID download, with the same family and quality rules as desktop 2.2. */
final class Catalog {
    static final String API="https://api.music.yandex.net", KEY="volna_yandex_v1";
    static final int MIB=1024*1024;
    static final int IDLE=0, WAIT=1, ACTIVE=2, DONE=3, ERROR=4;
    static final Pattern ID=Pattern.compile("[0-9]{1,23}");
    static final Pattern SPACE=Pattern.compile("[\\s\\u00a0\\u2000-\\u200a\\u202f]+");
    static final Pattern KNOWN=Pattern.compile("(?:super |ultra |extra |mega |extreme )?slowed(?: down| ?[+&] ?reverb| (?:and )?reverb)?|(?:super )?sped[ -]up|speed[ -]up(?: version)?|slow version|nightcore|hard ?style|(?:супер)?замедленная(?: версия)?|ускоренная(?: версия)?|хардстайл");
    static final Pattern BRACKETS=Pattern.compile("(.+?)\\s*[\\(\\[]([^()\\[\\]]+)[\\)\\]]$");
    static final Pattern SEPARATED=Pattern.compile("(.+?) (?:-|–|—|·) (.+)$");
    static final Set<String> ORIGINAL=new HashSet<>(Arrays.asList("original","original mix","original version","оригинал","оригинальная версия"));
    final Volna app;
    final ExecutorService queryWorker=Executors.newSingleThreadExecutor(), downloadWorker=Executors.newSingleThreadExecutor(),thumbWorker=Executors.newFixedThreadPool(2);
    final LruCache<String,Bitmap> thumbs=new LruCache<>(64);
    final HashSet<String> thumbBusy=new HashSet<>();
    final Map<String,Status> statuses=new HashMap<>();
    final ArrayList<Family> groups=new ArrayList<>();
    String query="", issue="", expanded="";
    boolean searching, performed;
    int pending;
    long serial;

    Catalog(Volna a){app=a;}
    static final class Title {
        final String full,base,label,key;
        final boolean original;
        Title(String full,String base,String label){this.full=full;this.base=base;this.label=label;key=lower(base);original=label.isEmpty()||ORIGINAL.contains(lower(label));}
    }
    static final class Song {
        String id,albumId,artist,album,picture,roster,ids;
        Title name;
        long duration;
        String label(){return name.original?"Оригинал":name.label;}
    }
    static final class Family {
        final ArrayList<Song> songs=new ArrayList<>();
        Song main(){return songs.get(0);}
        boolean variants(){return songs.size()>1;}
        String id(){return main().id;}
    }
    static final class Status {
        final int state,rate;final String text,uri;
        Status(int state,int rate,String text,String uri){this.state=state;this.rate=rate;this.text=text;this.uri=uri;}
    }
    static final class Plan {
        final int rate;final String url;final boolean direct;
        Plan(int rate,String url,boolean direct){this.rate=rate;this.url=url;this.direct=direct;}
    }
    static final class HttpIssue extends IOException {
        final int code;
        HttpIssue(int code){super("HTTP "+code);this.code=code;}
    }
    static String lower(String s){return s.toLowerCase(Locale.ROOT);}
    static String compact(String s){return SPACE.matcher(s).replaceAll(" ").trim();}
    static boolean known(String label,boolean marked){
        String v=lower(label);
        if(KNOWN.matcher(v).matches())return true;
        if(!marked)return false;
        return ORIGINAL.contains(v)||v.matches("remix|edit|radio edit|extended(?: mix| version)?|instrumental|acapella|a cappella|acoustic(?: version)?|live(?: version)?|clean|explicit|demo|remaster(?:ed)?|ремикс|инструментал|акустика|лайв|ремастер|радиоверсия")
            ||(v.length()<55&&(v.endsWith(" remix")||v.endsWith(" edit")||v.endsWith(" mix")||v.endsWith(" remaster")||v.startsWith("remastered ")||v.startsWith("live at ")));
    }
    static Title title(String name,String version){
        String full=compact(name),base=full, explicit=compact(version);
        ArrayList<String> tags=new ArrayList<>();
        for(int i=0;i<4&&!base.isEmpty();i++){
            String stem="",v="";
            for(Pattern p:new Pattern[]{BRACKETS,SEPARATED}){
                Matcher m=p.matcher(base);if(m.matches()){
                    String s=compact(m.group(2));if(s.equalsIgnoreCase(explicit)||known(s,true)){stem=compact(m.group(1));v=s;break;}
                }
            }
            if(stem.isEmpty())for(int at=base.indexOf(' ');at>=0;at=base.indexOf(' ',at+1)){
                String s=base.substring(at+1);if(s.length()>72)continue;
                if(s.equalsIgnoreCase(explicit)||known(s,false)){stem=base.substring(0,at);v=s;break;}
            }
            if(stem.isEmpty()||v.isEmpty())break;
            tags.add(0,v);base=stem;
        }
        boolean has=false;for(String v:tags)if(v.equalsIgnoreCase(explicit))has=true;
        if(!explicit.isEmpty()&&!has){full+=" ("+explicit+")";tags.add(explicit);}
        return new Title(full,base,String.join(" · ",tags));
    }
    static List<Family> group(List<Song> results){
        ArrayList<Family> out=new ArrayList<>();HashSet<String> used=new HashSet<>();
        for(Song a:results){
            if(used.contains(a.id))continue;
            Family f=new Family();f.songs.add(a);boolean marked=!a.name.label.isEmpty();String ids=a.ids;
            if(!a.roster.isEmpty())for(Song b:results){
                if(b==a||used.contains(b.id)||!a.name.key.equals(b.name.key)||!a.roster.equals(b.roster))continue;
                if(!ids.isEmpty()&&!b.ids.isEmpty()&&!ids.equals(b.ids))continue;
                if(ids.isEmpty())ids=b.ids;
                f.songs.add(b);marked|=!b.name.label.isEmpty();
            }
            if(!marked)f.songs.subList(1,f.songs.size()).clear();
            for(Song b:f.songs)used.add(b.id);
            for(int i=0;i<f.songs.size();i++)if(f.songs.get(i).name.original){f.songs.add(0,f.songs.remove(i));break;}
            out.add(f);
        }return out;
    }
    synchronized String token(){
        try{
            String saved=app.prefs.getString("oauth_vault","");if(saved.isEmpty())return "";
            byte[] raw=Base64.decode(saved,Base64.NO_WRAP);if(raw.length<29)return "";
            Cipher c=Cipher.getInstance("AES/GCM/NoPadding");c.init(Cipher.DECRYPT_MODE,secret(false),new GCMParameterSpec(128,raw,0,12));
            return new String(c.doFinal(raw,12,raw.length-12),StandardCharsets.UTF_8);
        }catch(Exception e){return "";}
    }
    synchronized boolean token(String value){
        if(value.isEmpty()){app.prefs.edit().remove("oauth_vault").apply();return true;}
        if(!valid(value))return false;
        try{
            Cipher c=Cipher.getInstance("AES/GCM/NoPadding");c.init(Cipher.ENCRYPT_MODE,secret(true));
            byte[] h=c.getIV(), enc=c.doFinal(value.getBytes(StandardCharsets.UTF_8));
            if(h.length!=12)return false;
            byte[] packed=Arrays.copyOf(h,h.length+enc.length);System.arraycopy(enc,0,packed,h.length,enc.length);
            app.prefs.edit().putString("oauth_vault",Base64.encodeToString(packed,Base64.NO_WRAP)).apply();return true;
        }catch(Exception e){return false;}
    }
    private Key secret(boolean create) throws Exception {
        KeyStore k=KeyStore.getInstance("AndroidKeyStore");k.load(null);
        Key key=k.getKey(KEY,null);if(key!=null||!create)return key;
        KeyGenerator generator=KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES,"AndroidKeyStore");
        generator.init(new KeyGenParameterSpec.Builder(KEY,KeyProperties.PURPOSE_ENCRYPT|KeyProperties.PURPOSE_DECRYPT)
            .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).setKeySize(256).build());
        return generator.generateKey();
    }
    static boolean valid(String s){if(s.isEmpty()||s.length()>1024)return false;for(int i=0;i<s.length();i++)if(s.charAt(i)<33||s.charAt(i)>126)return false;return true;}
    void search(String term){
        query=compact(term);String tok=token();
        if(query.isEmpty()||tok.isEmpty()){issue=query.isEmpty()?"Введи исполнителя или название.":"Добавь свой OAuth-токен Яндекс Музыки.";app.change(Volna.CATALOG);return;}
        final long seq=++serial;final String q=query;
        searching=true;performed=true;issue="";groups.clear();expanded="";app.change(Volna.CATALOG);
        queryWorker.execute(()->{
            List<Family> ready=Collections.emptyList();String err="";
            try{
                JSONObject doc=json(API+"/search?text="+escape(q)+"&type=track&page=0",tok);
                JSONObject r=doc.optJSONObject("result"),t=r==null?null:r.optJSONObject("tracks");
                JSONArray a=t==null?null:t.optJSONArray("results");ArrayList<Song> songs=new ArrayList<>();HashSet<String> found=new HashSet<>();
                if(a!=null)for(int i=0;i<a.length()&&songs.size()<50;i++){
                    JSONObject j=a.optJSONObject(i);if(j==null)continue;Song s=parse(j);
                    if(s!=null&&found.add(s.id))songs.add(s);
                }
                ready=group(songs);
            }catch(Exception e){err=message(e,"Не удалось выполнить поиск.");}
            final List<Family> list=ready;final String error=err;
            app.main.post(()->{if(seq!=serial)return;searching=false;groups.clear();groups.addAll(list);issue=error;app.change(Volna.CATALOG);});
        });
    }
    static Song parse(JSONObject j){
        Song r=new Song();r.id=str(j,"id");r.name=title(str(j,"title"),str(j,"version"));
        if(!ID.matcher(r.id).matches()||r.name.base.isEmpty())return null;
        ArrayList<String> desc=new ArrayList<>();TreeSet<String> names=new TreeSet<>(),ids=new TreeSet<>();boolean all=true;
        JSONArray artists=j.optJSONArray("artists");if(artists!=null)for(int i=0;i<artists.length()&&i<25;i++){
            JSONObject a=artists.optJSONObject(i);String name=str(a,"name"),id=str(a,"id");
            if(!name.isEmpty()){desc.add(name);names.add(lower(compact(name)));}else all=false;
            if(ID.matcher(id).matches())ids.add(id);else all=false;
        }
        r.artist=desc.isEmpty()?"Неизвестный исполнитель":String.join(", ",desc);r.roster=String.join("\u001f",names);r.ids=all?String.join("\u001f",ids):"";
        JSONArray albums=j.optJSONArray("albums");JSONObject album=albums==null?null:albums.optJSONObject(0);
        r.album=str(album,"title");r.albumId=str(album,"id");r.duration=Math.min(86400000,Math.max(0,j.optLong("durationMs")));
        r.picture=str(j,"coverUri");if(r.picture.isEmpty())r.picture=str(album,"coverUri");return r;
    }
    static String str(JSONObject o,String k){return o==null?"":Volna.text(o.optString(k,""));}
    Status state(Song s){
        Status st=statuses.get(s.id);
        if(st!=null){if(st.state!=DONE||app.find(st.uri)!=null)return st;statuses.remove(s.id);}
        String p=app.prefs.getString("dl_"+s.id,"");int at=p.indexOf('|');
        if(at>0){String uri=p.substring(at+1);if(app.find(uri)!=null){int rate=(int)Volna.number(p.substring(0,at));st=new Status(DONE,rate,quality(rate),uri);statuses.put(s.id,st);return st;}}
        return new Status(IDLE,0,"","");
    }
    boolean available(Song s){int st=state(s).state;return st==IDLE||st==ERROR;}
    void batch(){for(Family f:groups)if(!f.variants()&&available(f.main()))download(f.main());}
    void download(Song s){
        if(!available(s)||pending>=80)return;
        String tok=token();if(tok.isEmpty()){status(s,ERROR,0,"Добавь OAuth-токен.","");return;}
        pending++;status(s,WAIT,0,"В очереди","");
        downloadWorker.execute(()->{
            File tmp=null;
            try{
                app.main.post(()->status(s,ACTIVE,0,"Проверяю форматы…",""));
                List<Plan> offered=plans(s,tok);
                if(offered.isEmpty())throw new IOException("Нет доступного полного MP3 для этой версии.");
                byte[] picture=null;
                try{String src=cover(s.picture,1000);if(!src.isEmpty()){
                    Bitmap b=Volna.decode(fetch(src,"",12*MIB),1000);
                    if(b!=null){ByteArrayOutputStream o=new ByteArrayOutputStream();b.compress(Bitmap.CompressFormat.JPEG,93,o);picture=o.toByteArray();}
                }}catch(Exception ignored){}
                byte[] id3=tags(s,picture);File folder=new File(app.getCacheDir(),"mp3");if(!folder.isDirectory()&&!folder.mkdirs())throw new IOException("Нет доступа к хранилищу.");
                tmp=File.createTempFile("audio-",".part",folder);
                int rate=0;
                for(Plan p:offered){
                    try{
                        app.main.post(()->status(s,ACTIVE,p.rate,quality(p.rate)+" · загружаю…",""));
                        String url=p.direct?p.url:materialize(p.url);writeMp3(s,tmp,url,id3,p.rate);rate=p.rate;break;
                    }catch(HttpIssue e){if(e.code!=404&&e.code!=410&&e.code!=403&&e.code!=401)throw e;}
                    catch(BadMedia e){/* Try the next full MP3 offered for this exact ID. */}
                }
                if(rate==0)throw new IOException("Нет рабочей ссылки на полный MP3.");
                Uri uri=save(tmp,s);Volna.Track t=app.metadata(uri,safe(s.artist+" - "+s.name.full)+".mp3","");
                if(t==null)t=new Volna.Track(uri.toString(),s.name.full,s.artist,s.album,s.duration,"MP3","","",0);
                final Volna.Track added=t;final int bitrate=rate;
                app.main.post(()->{pending--;app.add(Collections.singletonList(added));app.prefs.edit().putString("dl_"+s.id,bitrate+"|"+added.id).apply();status(s,DONE,bitrate,quality(bitrate),added.id);});
            }catch(Exception e){final String err=message(e,"Не удалось скачать аудиофайл.");app.main.post(()->{pending--;status(s,ERROR,0,err,"");});}
            finally{if(tmp!=null)tmp.delete();}
        });
    }
    private void status(Song s,int stage,int rate,String text,String uri){statuses.put(s.id,new Status(stage,rate,text,uri));app.change(Volna.CATALOG);}
    static String quality(int rate){return rate>0?"MP3 · "+rate+" кбит/с":"MP3";}
    void artwork(Song s,Consumer<Bitmap> ready){
        Bitmap b=thumbs.get(s.id);if(b!=null){ready.accept(b);return;}
        if(s.picture.isEmpty()||!thumbBusy.add(s.id))return;
        thumbWorker.execute(()->{
            Bitmap bmp=null;try{String address=cover(s.picture,160);if(!address.isEmpty())bmp=Volna.decode(fetch(address,"",MIB),160);}catch(Exception ignored){}
            Bitmap out=bmp;app.main.post(()->{if(out!=null){thumbs.put(s.id,out);ready.accept(out);}else thumbBusy.remove(s.id);});
        });
    }
    private static List<Plan> plans(Song s,String token) throws Exception {
        String root=API+"/tracks/"+s.id;ArrayList<Plan> p=new ArrayList<>();
        boolean qualified=ID.matcher(s.albumId).matches();
        for(int i=0;i<(qualified?2:1);i++){
            JSONArray f;
            try{f=json(root+(qualified&&i==0?":"+s.albumId:"")+"/download-info",token).optJSONArray("result");}
            catch(HttpIssue e){if(i>0&&!p.isEmpty())break;if(i==0&&qualified&&(e.code==400||e.code==404))continue;throw e;}
            if(f!=null)for(int j=0;j<f.length();j++){
                JSONObject o=f.optJSONObject(j);if(o==null||!str(o,"codec").equalsIgnoreCase("mp3")||preview(o.opt("preview")))continue;
                int rate=bitrate(str(o,"bitrateInKbps"));String url=str(o,"downloadInfoUrl");
                if(rate==0||!allowed(url,false))continue;p.add(new Plan(rate,url,o.optBoolean("direct",false)&&url.contains("/get-mp3/")));
            }
            if(p.stream().anyMatch(x->x.rate==320))break;
        }
        p.sort((a,b)->compareRate(a.rate,b.rate));HashSet<String> used=new HashSet<>();p.removeIf(x->!used.add(x.url));return p.subList(0,Math.min(8,p.size()));
    }
    static int compareRate(int a,int b){int d=Integer.compare(Math.abs(320-a),Math.abs(320-b));return d==0?Integer.compare(b,a):d;}
    static int bitrate(String s){if(!s.matches("[0-9]{1,4}"))return 0;int r=Integer.parseInt(s);return r>=8&&r<=640?r:0;}
    static boolean preview(Object v){return !(v==null||v==JSONObject.NULL||Boolean.FALSE.equals(v)||(v instanceof Number&&((Number)v).doubleValue()==0)||"0".equals(v)||"false".equals(v));}
    private static String cover(String u,int n){
        if(u.isEmpty())return "";u=u.replace("%%",n+"x"+n);
        if(u.startsWith("//"))u="https:"+u;else if(!u.startsWith("https://")&&!u.startsWith("http://"))u="https://"+u;
        return allowed(u,false)?u:"";
    }
    static boolean allowed(String s,boolean api){
        if(s.isEmpty()||s.length()>12000||s.matches("(?s).*[\\x00-\\x20\\\\].*"))return false;
        try{
            URI u=new URI(s);if(!"https".equalsIgnoreCase(u.getScheme())||u.getRawUserInfo()!=null||u.getHost()==null||(u.getPort()!=-1&&u.getPort()!=443)||u.getRawFragment()!=null)return false;
            String h=lower(u.getHost());if(api)return h.equals("api.music.yandex.net");
            for(String d:new String[]{".yandex.net",".yandex.ru",".yandex.com",".yandexcloud.net",".yandex-music.net"})if(h.endsWith(d)&&h.length()>d.length())return true;
        }catch(Exception ignored){}return false;
    }
    private static String escape(String s) throws Exception{return URLEncoder.encode(s,"UTF-8");}
    private static HttpURLConnection open(String address,String token) throws Exception {
        boolean api=!token.isEmpty();String a=address;
        for(int i=0;i<7;i++){
            if(!allowed(a,api))throw new IOException("Сервис вернул неподдерживаемый адрес.");
            HttpURLConnection c=(HttpURLConnection)new URL(a).openConnection();c.setInstanceFollowRedirects(false);c.setConnectTimeout(8500);c.setReadTimeout(16000);
            c.setRequestProperty("User-Agent","Volna/2.2 Android");c.setRequestProperty("Accept-Encoding","identity");
            if(api){c.setRequestProperty("Authorization","OAuth "+token);c.setRequestProperty("X-Yandex-Music-Client","YandexMusicAndroid/24023621");c.setRequestProperty("Accept-Language","ru");}
            int code;
            try{code=c.getResponseCode();}catch(Exception e){c.disconnect();throw e;}
            if(code==200)return c;
            try{if(code==301||code==302||code==303||code==307||code==308){String loc=c.getHeaderField("Location");if(loc==null)throw new BadMedia();a=new URL(new URL(a),loc).toString();continue;}throw new HttpIssue(code);}
            finally{c.disconnect();}
        }throw new IOException("Слишком много перенаправлений.");
    }
    static byte[] read(InputStream in,int limit) throws IOException{
        byte[] tmp=new byte[32768];ByteArrayOutputStream out=new ByteArrayOutputStream();int n;
        while((n=in.read(tmp))>=0){if(n==0)continue;if(out.size()+n>limit)throw new IOException("Файл больше допустимого размера.");out.write(tmp,0,n);}return out.toByteArray();
    }
    private static byte[] fetch(String url,String token,int max) throws Exception {
        HttpURLConnection c=open(url,token);try(InputStream in=c.getInputStream()){return read(in,max);}finally{c.disconnect();}
    }
    private static JSONObject json(String url,String token) throws Exception{return new JSONObject(new String(fetch(url,token,5*MIB),StandardCharsets.UTF_8));}
    private static String materialize(String url) throws Exception {
        String xml=new String(fetch(url,"",262144),StandardCharsets.UTF_8);
        if(xml.contains("<!DOCTYPE")||xml.contains("<!ENTITY"))throw new BadMedia();
        String host=element(xml,"host"),path=element(xml,"path"),ts=element(xml,"ts"),sign=element(xml,"s");
        if(!host.matches("[A-Za-z0-9.-]{1,253}")||!path.startsWith("/")||path.matches("(?s).*[\\x00-\\x20\\\\#].*")||
           !ts.matches("[A-Za-z0-9_.~-]{1,128}")||ts.equals(".")||ts.equals("..")||sign.isEmpty())throw new BadMedia();
        byte[] h=MessageDigest.getInstance("MD5").digest(("XGRlBW9FXlekgbPrRHuSiA"+path.substring(1)+sign).getBytes(StandardCharsets.UTF_8));
        StringBuilder hex=new StringBuilder();for(byte b:h){hex.append(Character.forDigit((b>>4)&15,16));hex.append(Character.forDigit(b&15,16));}
        String result="https://"+host+"/get-mp3/"+hex+"/"+ts+path;
        if(!allowed(result,false))throw new BadMedia();return result;
    }
    private static String element(String xml,String tag){Matcher m=Pattern.compile("<"+tag+">([^<]*)</"+tag+">").matcher(xml);return m.find()?m.group(1).trim().replace("&amp;","&").replace("&lt;","<").replace("&gt;",">"):"";}
    static final class BadMedia extends IOException {BadMedia(){super("Не получен полный MP3.");}}
    private void writeMp3(Song s,File file,String url,byte[] tag,int rate) throws Exception {
        HttpURLConnection c=open(url,"");
        try(InputStream raw=c.getInputStream();BufferedInputStream in=new BufferedInputStream(raw);OutputStream out=new BufferedOutputStream(new FileOutputStream(file))){
            final long expected=c.getContentLengthLong();if(expected>180L*MIB)throw new BadMedia();
            in.mark(12);byte[] id=new byte[10];if(!exact(in,id))throw new BadMedia();long count=0;
            if(id[0]=='I'&&id[1]=='D'&&id[2]=='3'){
                int skip=0;for(int i=6;i<10;i++){if((id[i]&128)!=0)throw new BadMedia();skip=(skip<<7)+(id[i]&127);}if(id[3]==4&&(id[5]&16)!=0)skip+=10;
                if(skip>18*MIB)throw new BadMedia();int left=skip;while(left>0){long n=in.skip(left);if(n<=0)throw new BadMedia();left-=n;}count=10+skip;
            }else in.reset();
            byte[] hdr=new byte[4];if(!exact(in,hdr)||!mpeg(hdr))throw new BadMedia();
            out.write(tag);out.write(hdr);count+=4;long payload=4;
            byte[] b=new byte[32768];int n;long updated=0;
            while((n=in.read(b))>=0){if(n==0)continue;count+=n;payload+=n;if(count>180L*MIB)throw new BadMedia();out.write(b,0,n);
                long now=SystemClock.elapsedRealtime();if(expected>0&&now-updated>=350){updated=now;int percent=(int)Math.min(99,100*count/expected);
                    app.main.post(()->status(s,ACTIVE,rate,quality(rate)+" · "+percent+"%",""));}
            }
            if(payload<512||(expected>0&&count!=expected))throw new BadMedia();
        }finally{c.disconnect();}
    }
    private static boolean exact(InputStream i,byte[] b) throws IOException {int k=0,n;while(k<b.length&&(n=i.read(b,k,b.length-k))>0)k+=n;return k==b.length;}
    private static boolean mpeg(byte[] b){return (b[0]&255)==255&&(b[1]&224)==224&&(b[1]&24)!=8&&(b[1]&6)==2&&(b[2]&240)>0&&(b[2]&240)!=240&&(b[2]&12)!=12;}
    private static byte[] tags(Song s,byte[] picture) throws IOException{
        ByteArrayOutputStream frames=new ByteArrayOutputStream();tagText(frames,"TIT2",s.name.full);tagText(frames,"TPE1",s.artist);tagText(frames,"TALB",s.album);
        if(picture!=null&&picture.length>0){ByteArrayOutputStream p=new ByteArrayOutputStream();p.write(new byte[]{0,'i','m','a','g','e','/','j','p','e','g',0,3,0});p.write(picture);frame(frames,"APIC",p.toByteArray());}
        ByteArrayOutputStream out=new ByteArrayOutputStream();out.write(new byte[]{'I','D','3',3,0,0});int n=frames.size();for(int shift:new int[]{21,14,7,0})out.write((n>>shift)&127);frames.writeTo(out);return out.toByteArray();
    }
    private static void tagText(ByteArrayOutputStream f,String key,String val) throws IOException{
        if(val.isEmpty())return;ByteArrayOutputStream d=new ByteArrayOutputStream();d.write(new byte[]{1,(byte)255,(byte)254});d.write(val.getBytes(StandardCharsets.UTF_16LE));d.write(new byte[]{0,0});frame(f,key,d.toByteArray());
    }
    private static void frame(ByteArrayOutputStream f,String key,byte[] bytes) throws IOException{
        f.write(key.getBytes(StandardCharsets.US_ASCII));for(int i:new int[]{24,16,8,0})f.write((bytes.length>>i)&255);f.write(0);f.write(0);f.write(bytes);
    }
    private Uri save(File temp,Song s) throws Exception {
        String name=safe(s.artist+" - "+s.name.full)+".mp3";
        if(Build.VERSION.SDK_INT>=29){
            ContentResolver cr=app.getContentResolver();ContentValues v=new ContentValues();
            v.put(MediaStore.Audio.Media.DISPLAY_NAME,name);v.put(MediaStore.Audio.Media.MIME_TYPE,"audio/mpeg");v.put(MediaStore.Audio.Media.RELATIVE_PATH,Environment.DIRECTORY_MUSIC+"/Волна");v.put(MediaStore.Audio.Media.IS_PENDING,1);
            Uri u=cr.insert(MediaStore.Audio.Media.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY),v);if(u==null)throw new IOException("Не удалось создать файл в «Музыке».");
            try{try(OutputStream dest=cr.openOutputStream(u,"w")){if(dest==null)throw new IOException("Нет доступа к папке «Музыка».");copy(temp,dest);}
                ContentValues ready=new ContentValues();ready.put(MediaStore.Audio.Media.IS_PENDING,0);if(cr.update(u,ready,null,null)==0)throw new IOException("Не удалось завершить сохранение.");return u;
            }catch(Exception e){cr.delete(u,null,null);throw e;}
        }
        File d=new File(app.getFilesDir(),"Music");if(!d.isDirectory()&&!d.mkdirs())throw new IOException("Нет доступа к медиатеке.");
        File out=new File(d,name);if(out.exists())out=new File(d,System.currentTimeMillis()+" - "+name);
        if(!temp.renameTo(out)){try(OutputStream os=new FileOutputStream(out)){copy(temp,os);}catch(Exception e){out.delete();throw e;}}
        return Uri.fromFile(out);
    }
    private static void copy(File src,OutputStream dst) throws IOException{try(InputStream in=new FileInputStream(src)){byte[] b=new byte[65536];int n;while((n=in.read(b))>0)dst.write(b,0,n);}}
    static String safe(String s){s=s.replaceAll("[\\p{Cntrl}\\\\/:*?\"<>|]","").trim();s=s.length()>110?s.substring(0,110):s;if(!s.isEmpty()&&Character.isHighSurrogate(s.charAt(s.length()-1)))s=s.substring(0,s.length()-1);while(s.endsWith("."))s=s.substring(0,s.length()-1);return s.isEmpty()?"Трек":s;}
    private static String message(Exception e,String fallback){
        if(e instanceof HttpIssue){int code=((HttpIssue)e).code;
            if(code==401||code==403)return "Яндекс Музыка не дала доступ. Проверь OAuth-токен и доступность трека.";
            if(code==429)return "Слишком много запросов. Попробуй позже.";
            return fallback+" Код "+code+".";
        }
        if(e instanceof SocketTimeoutException)return "Сервис не ответил вовремя.";
        if(e instanceof IOException&&e.getMessage()!=null&&e.getMessage().matches("(?s)^[А-ЯЁ].{4,180}"))return e.getMessage();
        return fallback;
    }
}
