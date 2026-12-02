package ru.volna.player;

import android.content.Context;
import android.graphics.*;
import android.graphics.drawable.GradientDrawable;
import android.view.View;

final class Design {
    static final String[] THEMES={"Волна Тёмная","Волна Светлая","Gruvbox Dark","Gruvbox Hard","Gruvbox Soft","Gruvbox Light","Своя палитра"};
    static final String[] ROLES={"Фон","Панели","Карточки","Текст","Подписи","Акцент","Пластинка"};
    static final int[][] COLORS={
        {0x101217,0x171a22,0x1c202c,0xebeffa,0xa4adbf,0x747dff,0x0d1016},
        {0xf2f4fa,0xe8ecf6,0xffffff,0x20263b,0x505d79,0x515fcf,0x222638},
        {0x282828,0x32302f,0x3c3836,0xebdbb2,0xbdae93,0xfabd2f,0x1d2021},
        {0x1d2021,0x282828,0x3c3836,0xfbf1c7,0xbdae93,0xfabd2f,0x181a1b},
        {0x32302f,0x3c3836,0x504945,0xebdbb2,0xd5c4a1,0xfabd2f,0x282828},
        {0xfbf1c7,0xf2e5bc,0xebdbb2,0x3c3836,0x665c54,0xb57614,0x32302f}
    };
    static final int[] SWATCH={0x747dff,0x29cc9a,0xffb548,0xff6383,0x68bfff,0xb194fa,0xff9668};
    static final int[] LIGHT={0x515fcf,0x137854,0xab5800,0xbb3052,0x0b699a,0x7646ba,0xb7471b};
    final int bg,panel,card,ink,sub,accent,vinyl,edge,vivid;
    final boolean light,fromCover;
    Design(Volna app,Bitmap photo,boolean now){
        int p=AudioInspect.clamp(app.option("theme",0),0,6);
        int[] c=COLORS[p<6?p:AudioInspect.clamp(app.option("theme_base",0),0,5)].clone();
        if(p==6)for(int i=0;i<c.length;i++)c[i]=app.option("custom_"+i,c[i])&0xffffff;
        else {int s=app.option("accent_"+p,-1);if(s>=0&&s<SWATCH.length)c[5]=(p==1||p==5?LIGHT:SWATCH)[s];}
        bg=rgb(c[0]);panel=rgb(c[1]);card=rgb(c[2]);ink=rgb(c[3]);sub=rgb(c[4]);vinyl=rgb(c[6]);light=luma(bg)>.35;
        fromCover=now&&photo!=null&&app.on("track_accent",false);
        int a=rgb(c[5]);if(fromCover)a=dominant(photo,a,light);
        accent=a;vivid=light?mix(a,0xff15192b,.30f):mix(a,0xfff2f1ff,.17f);edge=mix(panel,ink,.12f);
    }
    static int rgb(int c){return c|0xff000000;}
    static int alpha(int c,int a){return (c&0xffffff)|(a<<24);}
    static int mix(int a,int b,float p){return Color.rgb(Math.round(Color.red(a)+(Color.red(b)-Color.red(a))*p),Math.round(Color.green(a)+(Color.green(b)-Color.green(a))*p),Math.round(Color.blue(a)+(Color.blue(b)-Color.blue(a))*p));}
    static double luma(int c){return .2126*lin(Color.red(c))+.7152*lin(Color.green(c))+.0722*lin(Color.blue(c));}
    private static double lin(int c){double a=c/255.;return a<=.04045?a/12.92:Math.pow((a+.055)/1.055,2.4);}
    int onAccent(){return luma(accent)>.185?0xff111323:0xfff8f7ff;}
    int controlFill(){return fromCover?mix(card,accent,.23f):card;}
    int controlInk(){return fromCover?mix(ink,vivid,.61f):ink;}
    int controlEdge(){return fromCover?mix(edge,accent,.46f):edge;}
    int softControl(){return fromCover?mix(sub,vivid,.64f):sub;}
    GradientDrawable ambient(){
        return new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,fromCover
            ?new int[]{mix(bg,accent,.25f),mix(bg,accent,.10f),bg,bg}
            :new int[]{mix(bg,accent,.07f),bg,bg});
    }
    static GradientDrawable box(int fill,float radius,int stroke){GradientDrawable d=new GradientDrawable();d.setColor(fill);d.setCornerRadius(radius);if(stroke!=0)d.setStroke(1,stroke);return d;}
    private static int dominant(Bitmap b,int other,boolean light){
        float[] hsv=new float[3],values=new float[30],hues=new float[30];
        for(int y=1;y<=15;y++)for(int x=1;x<=15;x++){
            Color.colorToHSV(b.getPixel(x*(b.getWidth()-1)/16,y*(b.getHeight()-1)/16),hsv);
            if(hsv[1]<.24||hsv[2]<.18)continue;
            int j=(int)(hsv[0]/12)%30;float p=hsv[1]*(.36f+hsv[2]);values[j]+=p;hues[j]+=hsv[0]*p;
        }
        int best=0;for(int i=1;i<30;i++)if(values[i]>values[best])best=i;
        return values[best]<1.25f?other:Color.HSVToColor(new float[]{hues[best]/values[best],light?.78f:.48f,light?.64f:.98f});
    }
    static void square(Canvas c,Bitmap bitmap,RectF dst,float radius,Paint p){
        if(bitmap==null){p.setColor(0xff282c45);c.drawRoundRect(dst,radius,radius,p);return;}
        float z=Math.max(dst.width()/bitmap.getWidth(),dst.height()/bitmap.getHeight());
        BitmapShader s=new BitmapShader(bitmap,Shader.TileMode.CLAMP,Shader.TileMode.CLAMP);Matrix m=new Matrix();m.setScale(z,z);m.postTranslate(dst.centerX()-bitmap.getWidth()*z/2,dst.centerY()-bitmap.getHeight()*z/2);s.setLocalMatrix(m);
        p.setShader(s);p.setColor(Color.WHITE);c.drawRoundRect(dst,radius,radius,p);p.setShader(null);
    }
    static final class Record extends View {
        final Paint p=new Paint(Paint.ANTI_ALIAS_FLAG|Paint.FILTER_BITMAP_FLAG);
        final RectF rect=new RectF();
        final float density;
        Design colors;
        Bitmap art,empty;
        long ms;
        float pulse;
        boolean sleeve=true;
        Record(Context context){super(context);density=getResources().getDisplayMetrics().density;setContentDescription("Обложка и виниловая пластинка");}
        @Override protected void onDraw(Canvas c){
            if(colors==null)return;
            final float w=getWidth(),h=getHeight();if(w<1||h<1)return;
            final float cy=h*.5f;
            float diameter=Math.min(w*.84f,h*.86f),cx=w*.5f, jacket=0,left=0;
            if(sleeve){jacket=Math.min(w*.655f,h*.80f);diameter=jacket*.96f;left=(w-jacket*1.49f)*.5f;cx=left+jacket*1.01f;}
            float r=diameter/2,zoom=1f+.052f*pulse;
            p.setColor(Color.WHITE);p.setShader(new RadialGradient(cx,cy,r*1.38f,new int[]{alpha(colors.accent,colors.fromCover?106:58),alpha(colors.accent,colors.fromCover?44:21),alpha(colors.accent,0)},new float[]{0,.70f,1},Shader.TileMode.CLAMP));
            c.drawCircle(cx,cy,r*1.38f,p);p.setShader(null);
            c.save();c.scale(zoom,zoom,cx,cy);
            p.setColor(0x4b000000);c.drawCircle(cx,cy+3*density,r+4*density,p);
            p.setColor(Color.WHITE);p.setShader(new RadialGradient(cx,cy,r,new int[]{mix(colors.vinyl,0xff3e435d,.26f),colors.vinyl,0xff090a10},new float[]{0,.70f,1},Shader.TileMode.CLAMP));
            c.drawCircle(cx,cy,r,p);p.setShader(null);
            p.setStyle(Paint.Style.STROKE);p.setStrokeWidth(Math.max(.7f,.5f*density));
            for(int i=0;i<43;i++){
                float ring=r*(.335f+i*.0153f);p.setColor(i%5==0?0x28b5b9d4:0x15b5b9d4);c.drawCircle(cx,cy,ring,p);
            }
            p.setStrokeWidth(1.2f*density);p.setColor(alpha(colors.accent,74));c.drawCircle(cx,cy,r-.4f*density,p);p.setStyle(Paint.Style.FILL);
            rect.set(cx-r*.986f,cy-r*.986f,cx+r*.986f,cy+r*.986f);
            c.save();c.rotate((ms%3600)/3600f*360,cx,cy);
            p.setColor(0x177f87b3);c.drawArc(rect,244,18,true,p);c.drawArc(rect,62,13,true,p);
            p.setColor(0x0cffffff);c.drawArc(rect,254,3,true,p);c.drawArc(rect,70,2,true,p);
            float hub=r*.335f;rect.set(cx-hub,cy-hub,cx+hub,cy+hub);
            square(c,art==null?empty:art,rect,hub,p);
            p.setColor(colors.vinyl);c.drawCircle(cx,cy,Math.max(3*density,r*.038f),p);
            c.restore();c.restore();
            if(sleeve){
                float mid=left+jacket/2;
                c.save();c.scale(zoom,zoom,mid,cy);
                rect.set(left-5*density,cy-jacket/2+2*density,left+jacket+5*density,cy+jacket/2+10*density);
                p.setColor(0x3f000000);c.drawRoundRect(rect,15*density,15*density,p);
                rect.set(left,cy-jacket/2,left+jacket,cy+jacket/2);
                square(c,art==null?empty:art,rect,11*density,p);
                p.setStyle(Paint.Style.STROKE);p.setColor(colors.fromCover?alpha(colors.vivid,140):0x52eeebff);p.setStrokeWidth(.8f*density);c.drawRoundRect(rect,11*density,11*density,p);p.setStyle(Paint.Style.FILL);
                c.restore();
            }
        }
    }
    static final class Spectrum extends View {
        final Paint p=new Paint(Paint.ANTI_ALIAS_FLAG);
        Design colors;
        AudioInspect.Frames main,tail;
        long timeUs=-1,tailUs=-1;
        float mixIn=1f;
        Spectrum(Context c){super(c);setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);}
        void setFrame(AudioInspect.Frames next,long nextUs,AudioInspect.Frames previous,long previousUs,float incoming){
            if(main==next&&tail==previous&&timeUs==nextUs&&tailUs==previousUs&&mixIn==incoming)return;
            main=next;tail=previous;timeUs=nextUs;tailUs=previousUs;mixIn=incoming;invalidate();
        }
        @Override protected void onDraw(Canvas c){
            if(colors==null)return;
            float w=getWidth(),h=getHeight(),cell=w/AudioInspect.BARS;
            float m=getResources().getDisplayMetrics().density;
            int rail=mix(colors.card,colors.sub,.08f);
            for(int i=0;i<AudioInspect.BARS;i++){
                // Interpolation is between adjacent samples at their actual playback times.
                // No history-based attack/release: an old beat must not trail into this frame.
                float sample=main==null?0:main.bandAt(timeUs,i)*mixIn;
                if(tail!=null)sample+=tail.bandAt(tailUs,i)*(1-mixIn);
                float back=h*(.36f+.47f*(1-Math.abs(i-13.5f)/14f));float v=Math.min(h,3*m+back*sample);
                float x=i*cell+cell*.23f,b=x+cell*.55f;
                p.setColor(rail);c.drawRoundRect(x,h-back,b,h,2.4f*m,2.4f*m,p);
                p.setColor(mix(colors.card,colors.accent,.48f+.45f*sample));c.drawRoundRect(x,h-v,b,h,2.4f*m,2.4f*m,p);
            }
        }
    }
}
