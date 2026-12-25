package im.baizhi;

import java.lang.ref.WeakReference;

/** A view may temporarily hide while the same editor stays bound. Never use
 * a package name, a reused field id or an IME action as proof of identity. */
final class EditorPause {
    enum Selection { ACKNOWLEDGED, UNCHANGED, MOVED }

    static Selection selection(int oldStart,int oldEnd,int start,int end,
                               int spanStart,int spanEnd,int expected,boolean inline) {
        // Unknown positions and nonempty selections cannot confirm a commit.
        if(start<0 || start!=end) return Selection.MOVED;
        // Replacing one inline letter with one Han character can leave the
        // caret at exactly the same offset. Accept its acknowledgement first.
        if(end==expected || (inline && spanStart>=0 && end==spanEnd))
            return Selection.ACKNOWLEDGED;
        return oldStart==start && oldEnd==end ? Selection.UNCHANGED : Selection.MOVED;
    }

    private WeakReference<Object> connection;
    private String owner;
    private int id, caret;
    void clear() {
        connection=null; owner=null; id=0; caret=-1;
    }
    boolean save(Object input,String app,int field,int offset,boolean allowed) {
        clear();
        if(!allowed || input==null || app==null || app.isEmpty() || field<=0 || offset<=0) return false;
        connection=new WeakReference<>(input);
        owner=app; id=field; caret=offset;
        return true;
    }
    boolean moved(int start,int end) {
        if(connection==null || (start==caret && end==caret)) return false;
        clear();
        return true;
    }
    boolean pending() {return connection!=null;}
    boolean resume(Object input,String app,int field,int offset,boolean allowed) {
        boolean ok=allowed && input!=null && connection!=null && connection.get()==input &&
            id==field && owner.equals(app) && caret==offset;
        clear();
        return ok;
    }
}
