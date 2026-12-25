package im.baizhi;

public final class EditorPauseTest {
    private static void check(boolean ok) {if(!ok) throw new AssertionError("editor identity");}
    public static void main(String[] args) {
        check(EditorPause.selection(5,5,5,5,-1,-1,5,false)==EditorPause.Selection.ACKNOWLEDGED);
        check(EditorPause.selection(3,3,5,5,3,5,-1,true)==EditorPause.Selection.ACKNOWLEDGED);
        check(EditorPause.selection(5,5,4,4,-1,-1,4,false)==EditorPause.Selection.ACKNOWLEDGED);
        check(EditorPause.selection(5,5,3,3,-1,-1,4,false)==EditorPause.Selection.MOVED);
        check(EditorPause.selection(3,3,3,3,-1,-1,-1,false)==EditorPause.Selection.UNCHANGED);
        check(EditorPause.selection(5,5,-1,-1,-1,-1,-1,false)==EditorPause.Selection.MOVED);
        check(EditorPause.selection(5,5,3,3,-1,-1,5,false)==EditorPause.Selection.MOVED);
        check(EditorPause.selection(3,3,5,5,-1,-1,-1,false)==EditorPause.Selection.MOVED);
        check(EditorPause.selection(5,5,4,5,-1,-1,5,false)==EditorPause.Selection.MOVED);
        check(EditorPause.selection(3,3,5,5,-1,5,-1,true)==EditorPause.Selection.MOVED);
        EditorPause hold=new EditorPause();
        Object conn=new Object();
        check(!hold.save(conn,"demo",0,30,true));
        check(!hold.save(conn,"demo",1,0,true));
        check(!hold.save(conn,"demo",1,30,false));
        for(int i=0;i<=6;++i) {
            check(hold.save(conn,"demo",1,30,true));
            check(hold.pending());
            if(i==6) check(hold.moved(30,31));
            boolean ok=hold.resume(i==1?new Object():conn,i==2?"other":"demo",i==3?2:1,i==4?31:30,i!=5);
            check(ok==(i==0));
            check(!hold.pending() && !hold.resume(conn,"demo",1,30,true));
        }
        check(hold.save(conn,"demo",1,30,true));
        check(!hold.moved(30,30));
        hold.clear();
        check(!hold.resume(conn,"demo",1,30,true));
        System.out.println("PASS editor identity, inline acknowledgements, caret moves, privacy and one-shot resume");
    }
}
