package ru.volna.player;

import android.app.Application;
import android.content.*;
import android.content.res.AssetFileDescriptor;
import android.database.Cursor;
import android.graphics.*;
import android.media.MediaMetadataRetriever;
import android.net.Uri;
import android.os.*;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.util.AtomicFile;
import android.util.LruCache;
import org.json.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.concurrent.*;
import java.util.function.Consumer;

public final class Volna extends Application {
    static final int LIBRARY=1, QUEUE=2, SETTINGS=4, CATALOG=8;
    static final Track DEMO1=new Track("asset:demo1.m4a","Линия прибоя","Волна Original","Эфир 01",42000,"M4A","demo1.jpg","",1);
    static final Track DEMO2=new Track("asset:demo2.m4a","После полуночи","Волна Original","Эфир 01",46000,"M4A","demo2.jpg","",2);
    static final class Track {
        final String id,title,artist,album,format,art,sidecar;
        final long duration;
        final int order;
        Track(String id,String title,String artist,String album,long duration,String format,String art,String sidecar,int order){
            this.id=id;this.title=title;this.artist=artist;this.album=album;this.duration=duration;
            this.format=format;this.art=art;this.sidecar=sidecar;this.order=order;
        }
        String meta(){return artist.isEmpty()?(album.isEmpty()?format:album):artist+(album.isEmpty()?"":" · "+album);}
        boolean asset(){return id.startsWith("asset:");}
        String assetName(){return id.substring(6);}
        static Track parse(JSONObject j){
            return new Track(j.optString("id"),j.optString("title"),j.optString("artist"),j.optString("album"),j.optLong("duration"),j.optString("format"),j.optString("art"),j.optString("sidecar"),j.optInt("order"));
        }
        JSONObject json() throws JSONException {
            return new JSONObject().put("id",id).put("title",title).put("artist",artist).put("album",album).put("duration",duration)
                .put("format",format).put("art",art).put("sidecar",sidecar).put("order",order);
        }
    }
    interface Listener {void changed(int what);}
    final Handler main=new Handler(Looper.getMainLooper());
    final ExecutorService io=Executors.newSingleThreadExecutor();
    final ExecutorService artWorker=Executors.newSingleThreadExecutor();
    final ExecutorService lyricsWorker=Executors.newSingleThreadExecutor();
    final ArrayList<Listener> listeners=new ArrayList<>();
    final ArrayList<Track> tracks=new ArrayList<>();
    final ArrayList<String> queue=new ArrayList<>(),history=new ArrayList<>();
    final LinkedHashSet<String> favorites=new LinkedHashSet<>();
    final LruCache<String,Bitmap> covers=new LruCache<String,Bitmap>(12*1024*1024){
        @Override protected int sizeOf(String k,Bitmap b){return b.getByteCount();}
    };
    final HashMap<String,ArrayList<Consumer<Bitmap>>> artRequests=new HashMap<>();
    final HashSet<String> artAbsent=new HashSet<>();
    SharedPreferences prefs;
    AtomicFile library;
    Catalog catalog;
    AudioInspect analysis;
    Bitmap sleeve;
    boolean importing=false;

    @Override public void onCreate(){
        super.onCreate();
        prefs=getSharedPreferences("volna",MODE_PRIVATE);
        library=new AtomicFile(new File(getFilesDir(),"library.json"));
        try{
            byte[] bytes=library.readFully();
            JSONArray a=new JSONArray(new String(bytes,StandardCharsets.UTF_8));
            for(int i=0;i<a.length()&&i<6000;i++){
                Track t=Track.parse(a.getJSONObject(i));
                if(!t.id.isEmpty()&&!t.title.isEmpty())tracks.add(t);
            }
        }catch(Exception ignored){}
        favorites.addAll(readKeys("favorites",3000));
        queue.addAll(readKeys("queue",300));
        history.addAll(readKeys("history",150));
        catalog=new Catalog(this);
        analysis=new AudioInspect(this);
        try(InputStream in=getAssets().open("sleeve.jpg")){sleeve=BitmapFactory.decodeStream(in);}catch(IOException ignored){}
    }
    void listen(Listener l){if(!listeners.contains(l))listeners.add(l);}
    void unlisten(Listener l){listeners.remove(l);}
    void change(int what){for(Listener l:new ArrayList<>(listeners))l.changed(what);}
    Track find(String id){if(id==null)return null;for(Track t:tracks)if(id.equals(t.id))return t;return null;}
    private List<String> readKeys(String pref,int max){
        ArrayList<String> out=new ArrayList<>();
        try{
            JSONArray a=new JSONArray(prefs.getString(pref,"[]"));
            for(int i=0;i<a.length()&&i<max;i++){String id=a.optString(i);if(find(id)!=null&&!out.contains(id))out.add(id);}
        }catch(JSONException ignored){}return out;
    }
    void writeKeys(){prefs.edit().putString("queue",new JSONArray(queue).toString()).putString("history",new JSONArray(history).toString()).putString("favorites",new JSONArray(favorites).toString()).apply();}
    void now(Track t,long ms){prefs.edit().putString("selected",t==null?"":t.id).putLong("position",Math.max(0,ms)).apply();}
    void heard(Track t){if(t==null||(!history.isEmpty()&&history.get(0).equals(t.id)))return;history.remove(t.id);history.add(0,t.id);if(history.size()>150)history.remove(150);writeKeys();change(QUEUE);}
    void star(Track t){if(t==null)return;if(!favorites.remove(t.id))favorites.add(t.id);writeKeys();change(QUEUE);}
    void enqueue(Track t){if(t==null)return;queue.remove(t.id);if(queue.size()>=300)queue.remove(0);queue.add(t.id);writeKeys();change(QUEUE);}
    void dequeue(String id){if(queue.remove(id)){writeKeys();change(QUEUE);}}
    void moveQueue(Track t,int motion){int i=queue.indexOf(t.id),j=i+motion;if(i>=0&&j>=0&&j<queue.size()){Collections.swap(queue,i,j);writeKeys();change(QUEUE);}}
    void clearQueue(){if(!queue.isEmpty()){queue.clear();writeKeys();change(QUEUE);}}
    void remove(Track t){
        tracks.remove(t);queue.remove(t.id);history.remove(t.id);favorites.remove(t.id);
        writeKeys();writeLibrary();change(LIBRARY|QUEUE);
    }
    void setting(String key,boolean v){prefs.edit().putBoolean(key,v).apply();change(SETTINGS);}
    void setting(String key,int v){prefs.edit().putInt(key,v).apply();change(SETTINGS);}
    boolean on(String key,boolean def){return prefs.getBoolean(key,def);}
    int option(String key,int def){return prefs.getInt(key,def);}

    Track demos(){add(Arrays.asList(DEMO1,DEMO2));return find(DEMO1.id);}
    void add(List<Track> ready){
        boolean updated=false;
        HashSet<String> ids=new HashSet<>();for(Track t:tracks)ids.add(t.id);
        for(Track t:ready)if(t!=null&&tracks.size()<6000&&ids.add(t.id)){tracks.add(t);updated=true;}
        if(updated){writeLibrary();change(LIBRARY);}
    }
    private void writeLibrary(){
        ArrayList<Track> snap=new ArrayList<>(tracks);
        io.execute(()->{
            FileOutputStream out=null;
            try{JSONArray a=new JSONArray();for(Track t:snap)a.put(t.json());out=library.startWrite();out.write(a.toString().getBytes(StandardCharsets.UTF_8));library.finishWrite(out);}
            catch(Exception e){if(out!=null)library.failWrite(out);}
        });
    }
    void importMedia(List<Uri> given,Uri tree,Consumer<String> result){
        if(importing)return;
        importing=true;
        Set<String> already=new HashSet<>();for(Track t:tracks)already.add(t.id);
        change(LIBRARY);
        io.execute(()->{
            ArrayList<Track> added=new ArrayList<>();
            int skipped=0;
            try {
                if(tree!=null)scanTree(tree,DocumentsContract.getTreeDocumentId(tree),0,already,added);
                else for(Uri u:given){
                    if(added.size()>=4500)break;
                    if(!already.add(u.toString()))continue;
                    try{Track t=metadata(u,"","");if(t!=null)added.add(t);else skipped++;}catch(Exception e){skipped++;}
                }
            }catch(Exception e){skipped++;}
            final int failures=skipped;
            main.post(()->{
                importing=false;int before=tracks.size();add(added);int n=tracks.size()-before;
                change(LIBRARY);
                result.accept(n>0?"Добавлено треков: "+n:failures>0?"Нет доступа к аудио или формат не поддерживается.":"Новых треков не найдено.");
            });
        });
    }
    private static boolean audio(String n,String mime){
        if(mime!=null&&mime.startsWith("audio/"))return true;
        return n.toLowerCase(Locale.ROOT).matches(".*\\.(mp3|flac|wav|m4a|aac|ogg|oga|opus|amr|mka|mp4|weba|aif|aiff)$");
    }
    private static String basename(String s){int p=s.lastIndexOf('.');return p>0?s.substring(0,p):s;}
    private void scanTree(Uri tree,String doc,int depth,Set<String> already,List<Track> out){
        if(depth>=10||out.size()>=4500)return;
        Uri kids=DocumentsContract.buildChildDocumentsUriUsingTree(tree,doc);
        String[] cols={DocumentsContract.Document.COLUMN_DOCUMENT_ID,DocumentsContract.Document.COLUMN_DISPLAY_NAME,DocumentsContract.Document.COLUMN_MIME_TYPE};
        ArrayList<String[]> files=new ArrayList<>();Map<String,String> texts=new HashMap<>();
        try(Cursor c=getContentResolver().query(kids,cols,null,null,null)){
            if(c!=null)while(c.moveToNext()&&files.size()<7000){
                String id=c.getString(0),name=c.getString(1),mime=c.getString(2);
                if(id==null||name==null)continue;
                files.add(new String[]{id,name,mime});String low=name.toLowerCase(Locale.ROOT);
                if(low.endsWith(".lrc"))texts.put(basename(low),id);
                else if(low.endsWith(".txt"))texts.putIfAbsent(basename(low),id);
            }
        }catch(Exception ignored){return;}
        files.sort(Comparator.comparing(a->a[1].toLowerCase(Locale.ROOT)));
        for(String[] f:files){
            if(out.size()>=4500)return;
            if(DocumentsContract.Document.MIME_TYPE_DIR.equals(f[2])){scanTree(tree,f[0],depth+1,already,out);continue;}
            if(!audio(f[1],f[2]))continue;
            Uri path=DocumentsContract.buildDocumentUriUsingTree(tree,f[0]);
            if(!already.add(path.toString()))continue;
            String lyric=texts.get(basename(f[1]).toLowerCase(Locale.ROOT));
            try{Track a=metadata(path,f[1],lyric==null?"":DocumentsContract.buildDocumentUriUsingTree(tree,lyric).toString());if(a!=null)out.add(a);}catch(Exception ignored){}
        }
    }
    String name(Uri u){
        try(Cursor r=getContentResolver().query(u,new String[]{OpenableColumns.DISPLAY_NAME},null,null,null)){
            if(r!=null&&r.moveToFirst()){String n=r.getString(0);if(n!=null&&!n.isEmpty())return n;}
        }catch(Exception ignored){}return "Аудиофайл";
    }
    static String text(String s){return s==null?"":s.replaceAll("[\\p{Cntrl}&&[^\\n]]","").replace('\n',' ').trim();}
    static long number(String s){try{return Long.parseLong(s);}catch(Exception e){return 0;}}
    Track metadata(Uri u,String supplied,String sidecar){
        String name=supplied.isEmpty()?name(u):supplied;
        String format=name.equals(basename(name))?"АУДИО":name.substring(name.lastIndexOf('.')+1).toUpperCase(Locale.ROOT);
        if(format.length()>8)format="АУДИО";
        MediaMetadataRetriever r=new MediaMetadataRetriever();
        try{
            if("file".equals(u.getScheme()))r.setDataSource(u.getPath());else r.setDataSource(this,u);
            String title=text(r.extractMetadata(MediaMetadataRetriever.METADATA_KEY_TITLE));
            String artist=text(r.extractMetadata(MediaMetadataRetriever.METADATA_KEY_ARTIST));
            String album=text(r.extractMetadata(MediaMetadataRetriever.METADATA_KEY_ALBUM));
            long ms=number(r.extractMetadata(MediaMetadataRetriever.METADATA_KEY_DURATION));
            String ix=text(r.extractMetadata(MediaMetadataRetriever.METADATA_KEY_CD_TRACK_NUMBER));
            String disc=text(r.extractMetadata(MediaMetadataRetriever.METADATA_KEY_DISC_NUMBER));
            int order=(int)Math.min(999,number(ix.split("/",2)[0]))+(int)Math.min(99,number(disc.split("/",2)[0]))*1000;
            if(ms<=0||!"yes".equals(r.extractMetadata(MediaMetadataRetriever.METADATA_KEY_HAS_AUDIO)))return null;
            return new Track(u.toString(),title.isEmpty()?basename(name):title,artist,album,ms,format,"",sidecar,order);
        }catch(Exception e){return null;}finally{try{r.release();}catch(Exception ignored){}}
    }
    static Bitmap decode(byte[] bytes,int size){
        if(bytes==null||bytes.length==0||bytes.length>18*1024*1024)return null;
        BitmapFactory.Options o=new BitmapFactory.Options();o.inJustDecodeBounds=true;BitmapFactory.decodeByteArray(bytes,0,bytes.length,o);
        if(o.outWidth<1||o.outHeight<1||o.outWidth>16384||o.outHeight>16384)return null;
        o.inSampleSize=1;while(Math.max(o.outWidth,o.outHeight)/o.inSampleSize>size*1.7)o.inSampleSize*=2;
        o.inJustDecodeBounds=false;Bitmap b=BitmapFactory.decodeByteArray(bytes,0,bytes.length,o);
        if(b!=null&&Math.max(b.getWidth(),b.getHeight())>size){float f=(float)size/Math.max(b.getWidth(),b.getHeight());b=Bitmap.createScaledBitmap(b,Math.max(1,Math.round(b.getWidth()*f)),Math.max(1,Math.round(b.getHeight()*f)),true);}
        return b;
    }
    Bitmap cached(Track t){return t==null?sleeve:covers.get(t.id);}
    void artwork(Track t,Consumer<Bitmap> ready){
        if(t==null){ready.accept(sleeve);return;}
        Bitmap b=covers.get(t.id);if(b!=null||artAbsent.contains(t.id)){ready.accept(b);return;}
        if(artRequests.containsKey(t.id)){artRequests.get(t.id).add(ready);return;}
        ArrayList<Consumer<Bitmap>> calls=new ArrayList<>();calls.add(ready);artRequests.put(t.id,calls);
        artWorker.execute(()->{
            Bitmap found=null;
            try{
                if(t.asset())try(InputStream in=getAssets().open(t.art)){found=BitmapFactory.decodeStream(in);}
                else {
                    MediaMetadataRetriever r=new MediaMetadataRetriever();
                    try{Uri uri=Uri.parse(t.id);if("file".equals(uri.getScheme()))r.setDataSource(uri.getPath());else r.setDataSource(this,uri);
                        found=decode(r.getEmbeddedPicture(),720);
                    }finally{r.release();}
                }
            }catch(Exception ignored){}
            final Bitmap result=found;
            main.post(()->{
                ArrayList<Consumer<Bitmap>> callbacks=artRequests.remove(t.id);
                if(result!=null)covers.put(t.id,result);else {if(artAbsent.size()>3000)artAbsent.clear();artAbsent.add(t.id);}
                if(callbacks!=null)for(Consumer<Bitmap> cb:callbacks)cb.accept(result);
            });
        });
    }
    AssetFileDescriptor asset(Track t) throws IOException {return getAssets().openFd(t.assetName());}
    static String clock(long ms){long s=Math.max(0,ms)/1000;return s/60+":"+(s%60<10?"0":"")+s%60;}
}
