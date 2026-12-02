package ru.volna.player;

import android.net.Uri;
import android.util.AtomicFile;
import org.json.*;
import java.io.*;
import java.net.*;
import java.nio.*;
import java.nio.charset.*;
import java.security.MessageDigest;
import java.util.*;
import java.util.function.Consumer;
import java.util.regex.*;

final class Lyrics {
    static final int LIMIT=512*1024;
    static final Pattern TIME=Pattern.compile("\\[(\\d{1,4}):(\\d{2})(?:[.:](\\d{1,3}))?\\]");
    static final Pattern OFFSET=Pattern.compile("(?im)^\\s*\\[offset\\s*:\\s*([+-]?\\d{1,8})\\]\\s*$");
    static final Pattern META=Pattern.compile("(?i)^\\[[a-z]+:.*]$");
    final Volna app;
    Lyrics(Volna a){app=a;}
    static final class Line {
        final long at; final String text;
        Line(long at,String text){this.at=at;this.text=text;}
    }
    static final class Text {
        final String raw,source; final ArrayList<Line> rows;
        Text(String raw,String source){this.raw=raw;this.source=source;rows=parse(raw);}
        boolean timed(){return !rows.isEmpty()&&rows.get(0).at>=0;}
        int index(long ms){int lo=0,hi=rows.size();while(lo<hi){int mid=(lo+hi)>>>1;long t=rows.get(mid).at;if(t<0||t>ms)hi=mid;else lo=mid+1;}return lo-1;}
    }
    static ArrayList<Line> parse(String raw){
        long offset=0;Matcher off=OFFSET.matcher(raw);if(off.find())offset=Math.max(-3600000,Math.min(3600000,Volna.number(off.group(1))));
        ArrayList<Line> synced=new ArrayList<>(),plain=new ArrayList<>();
        for(String line:raw.split("\\r?\\n")){
            if(synced.size()+plain.size()>=3200)break;
            String row=line.trim();if(row.isEmpty()||META.matcher(row).matches())continue;
            Matcher m=TIME.matcher(row);ArrayList<Long> pts=new ArrayList<>();int start=0;
            while(m.find()&&m.start()==start&&pts.size()<40){
                long sec=Volna.number(m.group(2));String f=m.group(3);long frac=Volna.number(f)*(f==null?0:f.length()==1?100:f.length()==2?10:1);
                if(sec<60)pts.add(Math.max(0,60000*Volna.number(m.group(1))+1000*sec+frac+offset));start=m.end();
            }
            if(pts.isEmpty())plain.add(new Line(-1,row));else {String text=row.substring(start).trim();if(text.isEmpty())text="♪";for(long t:pts)synced.add(new Line(t,text));}
        }
        synced.sort(Comparator.comparingLong(x->x.at));synced.addAll(plain);return synced;
    }
    void load(Volna.Track t,Consumer<Text> ready){app.lyricsWorker.execute(()->{
        Text v=new Text("","");
        try{
            AtomicFile f=file(t);if(f.getBaseFile().exists())v=new Text(decode(f.readFully()),"Текст в «Волне»");
            else if(!t.sidecar.isEmpty())try(InputStream in=app.getContentResolver().openInputStream(Uri.parse(t.sidecar))){if(in!=null)v=new Text(decode(Catalog.read(in,LIMIT)),"Файл рядом с треком");}
            else if(!t.asset()&&t.format.equals("MP3")){
                String embedded=embedded(t);if(!embedded.isEmpty())v=new Text(embedded,"Встроен в MP3");
            }
        }catch(Exception ignored){}
        Text out=v;app.main.post(()->ready.accept(out));
    });}
    void save(Volna.Track t,String raw,Consumer<Boolean> ready){app.lyricsWorker.execute(()->{
        boolean ok=write(t,raw);app.main.post(()->ready.accept(ok));
    });}
    private AtomicFile file(Volna.Track t) throws Exception{
        byte[] h=MessageDigest.getInstance("SHA-256").digest(t.id.getBytes(StandardCharsets.UTF_8));StringBuilder s=new StringBuilder();
        for(byte b:h)s.append(Character.forDigit((b>>4)&15,16)).append(Character.forDigit(b&15,16));
        File d=new File(app.getFilesDir(),"lyrics");if(!d.isDirectory()&&!d.mkdirs())throw new IOException();return new AtomicFile(new File(d,s+".lrc"));
    }
    private boolean write(Volna.Track t,String raw){
        if(raw.getBytes(StandardCharsets.UTF_8).length>LIMIT)return false;
        try{AtomicFile f=file(t);FileOutputStream out=f.startWrite();try{out.write(raw.getBytes(StandardCharsets.UTF_8));f.finishWrite(out);return true;}
            catch(Exception e){f.failWrite(out);return false;}}
        catch(Exception e){return false;}
    }
    void importFile(Volna.Track t,Uri u,Consumer<String> out){app.lyricsWorker.execute(()->{
        String raw=null;try(InputStream in=app.getContentResolver().openInputStream(u)){
            if(in!=null){String s=decode(Catalog.read(in,LIMIT));if(!s.trim().isEmpty()&&write(t,s))raw=s;}
        }catch(Exception ignored){}String str=raw;app.main.post(()->out.accept(str));
    });}
    void export(Uri u,String raw,Consumer<Boolean> out){app.lyricsWorker.execute(()->{
        boolean ok=false;try(OutputStream o=app.getContentResolver().openOutputStream(u,"wt")){
            if(o!=null){o.write(raw.getBytes(StandardCharsets.UTF_8));ok=true;}
        }catch(Exception ignored){}boolean value=ok;app.main.post(()->out.accept(value));
    });}
    void online(Volna.Track t,Consumer<Text> out){app.lyricsWorker.execute(()->{
        Text result=null;
        try{
            if(!t.asset()){
                String q="track_name="+URLEncoder.encode(t.title,"UTF-8")+"&artist_name="+URLEncoder.encode(t.artist,"UTF-8");
                String args=q+(t.album.isEmpty()?"":"&album_name="+URLEncoder.encode(t.album,"UTF-8"))+"&duration="+Math.round(t.duration/1000.0);
                String raw=get("/api/get?"+args);
                if(raw!=null)result=text(new JSONObject(raw));
                if(result==null){
                    raw=get("/api/search?"+q);if(raw!=null){JSONArray a=new JSONArray(raw);double gap=8;
                        for(int i=0;i<a.length()&&i<40;i++){
                            JSONObject j=a.getJSONObject(i);double diff=Math.abs(j.optDouble("duration",1e8)-t.duration/1000.0);
                            if(!Catalog.compact(j.optString("trackName")).equalsIgnoreCase(Catalog.compact(t.title)))continue;
                            if(!t.artist.isEmpty()&&!Catalog.compact(j.optString("artistName")).equalsIgnoreCase(Catalog.compact(t.artist)))continue;
                            Text test=text(j);if(test!=null&&diff<=gap){gap=diff;result=test;}
                        }
                    }
                }
                if(result!=null)write(t,result.raw);
            }
        }catch(Exception ignored){}Text r=result;app.main.post(()->out.accept(r));
    });}
    private static Text text(JSONObject o){
        if(o.optBoolean("instrumental"))return new Text("Инструментальный трек","LRCLIB");
        String s=o.isNull("syncedLyrics")?"":o.optString("syncedLyrics");if(s.isEmpty()&&!o.isNull("plainLyrics"))s=o.optString("plainLyrics");
        return s.isEmpty()||s.length()>LIMIT?null:new Text(s,"LRCLIB");
    }
    private static String get(String path) throws Exception {
        HttpURLConnection c=(HttpURLConnection)new URL("https://lrclib.net"+path).openConnection();c.setInstanceFollowRedirects(false);c.setConnectTimeout(6500);c.setReadTimeout(9000);
        c.setRequestProperty("User-Agent","Volna/2.2 Android (lyrics)");
        try{if(c.getResponseCode()!=200)return null;try(InputStream in=c.getInputStream()){return new String(Catalog.read(in,LIMIT),StandardCharsets.UTF_8);}}
        finally{c.disconnect();}
    }
    static String decode(byte[] b){
        if(b.length>=2){if((b[0]&255)==255&&(b[1]&255)==254)return new String(b,2,b.length-2,StandardCharsets.UTF_16LE);if((b[0]&255)==254&&(b[1]&255)==255)return new String(b,2,b.length-2,StandardCharsets.UTF_16BE);}
        try{int first=b.length>=3&&(b[0]&255)==239&&(b[1]&255)==187&&(b[2]&255)==191?3:0;
            return StandardCharsets.UTF_8.newDecoder().onMalformedInput(CodingErrorAction.REPORT).decode(ByteBuffer.wrap(b,first,b.length-first)).toString();}
        catch(CharacterCodingException e){return new String(b,Charset.forName("windows-1251"));}
    }
    private String embedded(Volna.Track t) throws Exception {
        Uri u=Uri.parse(t.id);
        try(InputStream input="file".equals(u.getScheme())?new FileInputStream(u.getPath()):app.getContentResolver().openInputStream(u)){
            if(input==null)return "";
            DataInputStream in=new DataInputStream(input);byte[] h=new byte[10];in.readFully(h);
            if(h[0]!='I'||h[1]!='D'||h[2]!='3'||h[3]<2||h[3]>4||(h[5]&0xc0)!=0)return "";
            int version=h[3],n=0;for(int i=6;i<10;i++)n=(n<<7)|(h[i]&127);
            if(n>6*1024*1024)return "";byte[] bytes=new byte[n];in.readFully(bytes);
            int head=version==2?6:10,k=0;
            while(k+head<=n){
                String code=new String(bytes,k,version==2?3:4,StandardCharsets.US_ASCII);if(!code.matches("[A-Z0-9]+"))break;
                int ns=0;for(int j=(version==2?3:4);j<(version==2?6:8);j++)ns=(ns<<(version==4?7:8))|(bytes[k+j]&(version==4?127:255));
                if(ns<1||ns>n-k-head)break;
                if(code.equals("USLT")||code.equals("ULT")){
                    int start=k+head;if(ns<6||ns>LIMIT)return "";int encoding=bytes[start]&255;
                    int off=start+4,len=encoding==1||encoding==2?2:1;
                    while(off+len<=start+ns){if(bytes[off]==0&&(len==1||bytes[off+1]==0)){off+=len;break;}off+=len;}
                    Charset ch=encoding==0?StandardCharsets.ISO_8859_1:encoding==1?StandardCharsets.UTF_16:encoding==2?StandardCharsets.UTF_16BE:StandardCharsets.UTF_8;
                    return off<start+ns?new String(bytes,off,start+ns-off,ch).replace("\u0000","").trim():"";
                }
                k+=head+ns;
            }
        }return "";
    }
    static String stamp(long ms){long q=Math.max(0,ms);return String.format(Locale.ROOT,"[%02d:%02d.%02d]",q/60000,(q/1000)%60,(q/10)%100);}
}
