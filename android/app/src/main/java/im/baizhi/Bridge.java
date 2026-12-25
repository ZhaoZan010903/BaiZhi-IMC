package im.baizhi;

import android.content.Context;
import android.content.res.AssetManager;
import android.util.AtomicFile;
import java.io.*;
import java.util.Arrays;

/** Each engine belongs to the IME's main thread. No UI object is retained by JNI. */
final class Bridge implements AutoCloseable {
    static { System.loadLibrary("baizhi"); }
    static final int KEY=0, CLICK=1, RESET=2, DIGIT=3, SELECT=4, CONFIG=5, READ=6, ERASED=7;
    static final int PAUSE_EDITOR=8, RESUME_EDITOR=9, NEW_PARAGRAPH=10;
    static final int CHINESE=1, PUNCT=2, WIDE=4, EMOJI=8, INLINE=16, PREV=32, NEXT=64;
    static final int NAMES=128, CONTINUATION=256, TOOLS=1<<12, MATH=1<<13;
    static final int OPEN_MATH=-31;
    static final int SCHEME=3<<5, NO_LEARN=1<<9, START_EN=1<<13, TRADITIONAL=1<<14;
    static final class Frame {
        final int[] info=new int[6];
        String[] data;
        boolean has(int mask) {return data!=null && (info[0]&mask)!=0;}
        String commit(){return data[0];}
        String raw(){return data==null?"":data[1];}
        String reading(){return data[2];}
        String inlineText(){return data[3];}
        String digits(){return data[4];}
        int candidates(){return data==null?0:info[5];}
        int suggestion(){return ((info[0]>>9)&7)-1;}
        // Only the five normal candidates carry symbol flags. Shifts beyond
        // bit 31 would wrap into the language flags on the larger Emoji page.
        boolean temporary(int slot){return slot>=0 && slot<5 && has(1<<(14+slot));}
        String word(int i){return data[5+i];}
        String[] spellings(){return Arrays.copyOfRange(data,5+info[5],data.length);}
    }

    private long pointer;
    final Frame state=new Frame();
    private static String dir(Context context){return context.getNoBackupFilesDir().getAbsolutePath();}
    static void prepare(Context context) throws IOException {prepare(context,false);}
    private static synchronized void prepare(Context context,boolean repair) throws IOException {
        // Write only on first launch or package replacement. Existing memory maps stay valid
        // when the assets are replaced. The personal dictionaries are never copied over.
        final File folder=context.getNoBackupFilesDir();
        final AssetManager assets=context.getAssets();
        final String key="installedAssets";
        long update;
        try { update=context.getPackageManager().getPackageInfo(context.getPackageName(),0).lastUpdateTime; }
        catch (android.content.pm.PackageManager.NameNotFoundException e){throw new IOException(e);}
        android.content.SharedPreferences prefs=context.getSharedPreferences("assets",0);
        boolean fresh=!repair && prefs.getLong(key,-1)==update;
        byte[] buf=null;
        for(String name:new String[]{"baizhi.lex","wubi.lex","t9.lex"}){
            File dest=new File(folder,name);
            if(fresh && dest.length()>0 && dest.length()==prefs.getLong(name,-1)) continue;
            if(buf==null) buf=new byte[65536];
            AtomicFile file=new AtomicFile(dest);
            try(InputStream in=assets.open(name,AssetManager.ACCESS_STREAMING)){
                FileOutputStream out=file.startWrite();
                long written=0;
                try {
                    int n;
                    while ((n=in.read(buf))!=-1) {out.write(buf,0,n);written+=n;}
                    file.finishWrite(out);
                } catch(IOException e){file.failWrite(out);throw e;}
                if(written==0 || dest.length()!=written) throw new IOException("离线词库未完整写入");
            }
            prefs.edit().putLong(name,dest.length()).apply();
        }
        if(!fresh) {
            // Retire only the old bundled dictionary from the same package.
            // All user.* mappings and the independent preview package stay put.
            File previous=new File(folder,"qing.lex");
            if(previous.isFile() && previous.length()==30352680L &&
                    previous.length()==prefs.getLong(previous.getName(),-1) && previous.delete())
                prefs.edit().remove(previous.getName()).apply();
            prefs.edit().putLong(key,update).commit();
        }
    }

    Bridge(Context context,int flags) throws IOException {
        prepare(context);
        pointer=create(dir(context),flags);
        if(pointer==0) {
            // A damaged header may have the original file length. Retry once
            // from packaged assets without deleting learning or custom words.
            prepare(context,true);
            pointer=create(dir(context),flags);
            if(pointer==0) throw new IOException("无法加载离线词库");
        }
    }
    Frame send(int action,int value){return send(action,value,false);}
    Frame send(int action,int value,boolean shift){
        if(pointer==0) throw new IllegalStateException("已关闭输入引擎");
        state.data=tick(pointer,action,value,shift,state.info);
        return state;
    }
    static String words(Context c){return dictionary(dir(c),null);}
    static String[] preferences(Context c,int action,String row){return learning(dir(c),action,row);}
    private static native String[] learning(String dir,int action,String row);
    static String saveWords(Context c,String text){return dictionary(dir(c),text);}
    public void close(){if(pointer!=0){destroy(pointer);pointer=0;}}
    private static native long create(String path,int flags);
    private static native void destroy(long ptr);
    private static native String[] tick(long ptr,int action,int value,boolean shift,int[] meta);
    private static native String dictionary(String path,String contents);
    static native String traditional(String text);
    static native String emojiName(String glyph);
    static native String[] symbols(int group);
}
