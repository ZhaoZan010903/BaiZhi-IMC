package im.baizhi;

import android.content.Context;
import java.io.File;
import java.nio.file.Files;
import java.nio.file.StandardOpenOption;
import java.util.Arrays;
import static im.baizhi.Bridge.*;

/** Runs the shared device cases and extra JNI scenarios against a fresh profile. */
public final class HostTest {
    private static final int NO_CONTEXT=1<<10;
    private static final String FILL=String.join("",java.util.Collections.nCopies(60,"龘"));
    private final Context context;
    private final Bridge ime;
    private int checks;

    private HostTest(Context context,Bridge ime) {this.context=context;this.ime=ime;}
    private void check(boolean ok,String detail) {
        checks++;
        if(!ok) throw new AssertionError(detail+" "+Arrays.toString(ime.state.data));
    }
    private Frame type(String keys) {
        for(char c:keys.toCharArray())
            check(ime.send(KEY,Character.toUpperCase(c)).commit().isEmpty(),"unexpected commit for "+keys);
        check(keys.equals(ime.state.raw()),"lost spelling "+keys);
        return ime.state;
    }
    private int slot(String text) {
        Frame frame=ime.state;
        for(int i=0;i<frame.candidates();i++) if(text.equals(frame.word(i))) return i;
        return -1;
    }
    private int required(String text) {
        int i=slot(text);
        check(i>=0,"missing "+text);
        return i;
    }
    private void first(String keys,String text) {
        Frame frame=type(keys);
        check(frame.candidates()>0 && text.equals(frame.word(0)),keys+" expected "+text);
    }
    private void expect(String keys,String text) {
        first(keys,text);
        check(ime.send(KEY,13).commit().equals(keys),"Enter should commit the original spelling");
    }
    private void cue(String keys,String text) {
        type(keys);
        check(ime.send(CLICK,required(text)).commit().equals(text),"cue "+text);
        check(ime.send(NEW_PARAGRAPH,0).commit().isEmpty(),"paragraph should not commit");
    }
    private void context() {
        ime.send(CONFIG,NO_LEARN);
        expect("woxianzbuyong","我现在不用");
        expect("jtwswmyqqcfb","今天晚上我们一起去吃饭吧");
        String longCode=String.join("",java.util.Collections.nCopies(21,"nihao"));
        type(longCode);
        check(longCode.equals(ime.send(KEY,13).commit()),"long raw input");
        expect("chufa","出发");
        cue("huoguo","火锅");expect("chufa","出发");
        cue("daima","代码");expect("chufa","触发");
        cue("chengxu","程序");expect("chufa","触发");
        cue("weigui","违规");expect("chufa","处罚");
        cue("chengfa","乘法");expect("chufa","除法");
        cue("huoguo","火锅");cue("huidiao","回调");expect("chufa","触发");
        cue("huidiao","回调");cue("huoguo","火锅");expect("chufa","出发");
        // No learning still permits the public model in the current editor.
        // The app additionally sets NO_CONTEXT for sensitive editors.
        for(int off:new int[]{NO_CONTEXT,1<<21,1<<19,1<<18,1<<30}) {
            ime.send(CONFIG,NO_LEARN|off);
            cue("chengfa","乘法");expect("chufa","出发");
        }
        System.out.println("PASS JNI mixed spelling, initials, 105 keys, chufa meanings and switches");
    }
    private void window() {
        // Same edge as tests/forecast.cpp, now through real JNI commits.
        // Look for the term anywhere on the visible page, independent of rank.
        ime.send(CONFIG,NO_LEARN);
        type("hg");
        check(slot("火锅")<0,"cold page already contains the window probe");
        for(int flags:new int[]{NO_LEARN,NO_LEARN|NO_CONTEXT}) {
            for(int fill:new int[]{18,19}) {
                ime.send(CONFIG,flags);
                cue("huoguo","火锅");
                for(int i=0;i<8;i++) cue("zzfill",FILL);
                cue(fill==18?"zzeighteen":"zznineteen",FILL.substring(0,fill));
                type("hg");
                boolean inWindow=flags==NO_LEARN && fill==18;
                check((slot("火锅")>=0)==inWindow,"500/501 window flags="+flags+" fill="+fill);

                // The target itself was never typed. A math cue must change
                // the *meaning* of the next spelling, then lose its effect.
                ime.send(CONFIG,flags);
                cue("chengfa","乘法");
                for(int i=0;i<8;i++) cue("zzfill",FILL);
                cue(fill==18?"zzeighteen":"zznineteen",FILL.substring(0,fill));
                expect("chufa",inWindow?"除法":"出发");
            }
        }
        System.out.println("PASS JNI 500/501 recall and unseen homophone with and without context");
    }
    private void editors() {
        for(int event:new int[]{RESUME_EDITOR,RESET,CONFIG,ERASED}) {
            ime.send(CONFIG,0);
            cue("chengxu","程序");
            if(event!=ERASED) {
                Frame paused=ime.send(PAUSE_EDITOR,0);
                check(paused.raw().isEmpty() && paused.candidates()==0,"editor pause");
            }
            if(event!=RESUME_EDITOR) ime.send(event,0);
            if(event!=ERASED) ime.send(RESUME_EDITOR,0);
            expect("chufa",event==RESUME_EDITOR?"触发":"出发");
        }
        for(int flags:new int[]{NO_LEARN,NO_LEARN|NO_CONTEXT}) {
            ime.send(CONFIG,flags);
            cue("chengxu","程序");
            ime.send(PAUSE_EDITOR,0);
            ime.send(RESUME_EDITOR,0);
            expect("chufa","出发");
        }
        ime.send(CONFIG,0);
        cue("chengxu","程序");
        ime.send(PAUSE_EDITOR,0);
        check(Bridge.preferences(context,2,null).length==0,"clear while hidden");
        ime.send(RESUME_EDITOR,0);
        expect("chufa","出发");
        for(char c:"64426".toCharArray()) ime.send(DIGIT,c-'0');
        check("nihao".equals(ime.state.raw()),"nine-key control");
        ime.send(PAUSE_EDITOR,0);
        Frame resumed=ime.send(RESUME_EDITOR,0);
        check(resumed.raw().isEmpty() && resumed.digits().isEmpty() && resumed.spellings().length==0 &&
              resumed.candidates()==0,"unfinished input must not resume");
        System.out.println("PASS JNI pause, resume, editor change, erase, hidden reset and unfinished T9");
    }
    private void pin() {
        ime.send(CONFIG,0);
        first("chufa","出发");
        ime.send(CLICK,-40-required("处罚"));
        check("处罚".equals(ime.state.word(0)),"pin");
    }
    private void staleClick() {
        check(ime.send(CLICK,0).commit().isEmpty(),"stale slot should not commit");
        check("chufa".equals(ime.state.raw()) && "出发".equals(ime.state.word(0)),"refresh old result");
        check("出发".equals(ime.send(CLICK,0).commit()),"confirm new slot");
    }
    private void privacy() {
        pin();
        ime.send(CONFIG,NO_LEARN|NO_CONTEXT);
        expect("chufa","出发");
        ime.send(CONFIG,0);
        first("chufa","处罚");
        String[] rules=Bridge.preferences(context,1,null);
        check(rules.length==1 && rules[0].endsWith("处罚"),"keep pin after clearing learned data");
        check(Bridge.preferences(context,3,rules[0]).length==0,"delete manual rule");
        staleClick();
        pin();
        check(Bridge.preferences(context,2,null).length==0,"clear all");
        staleClick();
        System.out.println("PASS JNI personal rules, stale confirmation, clear learned only and clear all");
    }

    private static void separateEditors(Context fixture) throws Exception {
        // Shared dictionaries and learned rules, independent editor privacy.
        try(Bridge privateIme=new Bridge(fixture,NO_LEARN|NO_CONTEXT);
            Bridge normalIme=new Bridge(fixture,0)) {
            HostTest hidden=new HostTest(fixture,privateIme);
            HostTest normal=new HostTest(fixture,normalIme);
            normal.pin();
            normalIme.send(CONFIG,0);
            hidden.expect("chufa","出发");
            privateIme.send(CONFIG,NO_LEARN|NO_CONTEXT);
            normal.expect("chufa","处罚");
            hidden.cue("chengxu","程序");
            normalIme.send(CONFIG,0);
            hidden.expect("chufa","出发");
            hidden.check(Bridge.preferences(fixture,2,null).length==0,"reset paired test profile");
        }
        System.out.println("PASS JNI concurrent sessions keep independent editor privacy");
    }

    private static void damagedModes(String[] args) throws Exception {
        // A fresh private fixture only. Never truncate a mapped file or reuse
        // the profile from the ordinary JNI cases. Both mapping adapters reject
        // a non-empty file with a size different from Modes::Storage.
        File work=Files.createTempDirectory(new File(args[0]).toPath(),"bad-modes-").toFile();
        Context local=new Context(work,new File(args[1]),new File(args[2]));
        File modes=new File(local.getNoBackupFilesDir(),"user.modes");
        Files.write(modes.toPath(),new byte[]{1},StandardOpenOption.CREATE_NEW);
        try(Bridge bridge=new Bridge(local,0)) {
            new HostTest(local,bridge).pin();
        }
        for(int initial:new int[]{NO_LEARN,NO_LEARN|NO_CONTEXT}) {
            try(Bridge bridge=new Bridge(local,initial)) {
                HostTest test=new HostTest(local,bridge);
                // First input goes directly through create(), before any CONFIG.
                test.first("chufa","出发");
                bridge.send(CLICK,-40-test.required("触发"));
                test.check("出发".equals(bridge.state.word(0)),"private editor must not replace a pin");
                bridge.send(RESET,0);
                test.cue("chengxu","程序");
                test.expect("chufa",initial==NO_LEARN?"触发":"出发");

                // CONFIG must reach the same active session in both directions.
                bridge.send(CONFIG,initial^NO_CONTEXT);
                test.cue("chengxu","程序");
                test.expect("chufa",initial==NO_LEARN?"出发":"触发");
                bridge.send(CONFIG,0);
                test.expect("chufa","处罚");
                bridge.send(CONFIG,NO_LEARN|NO_CONTEXT);
                test.expect("chufa","出发");
                String[] rules=Bridge.preferences(local,0,null);
                test.check(rules.length==1 && rules[0].endsWith("处罚"),"private editor changed saved rules");
                test.check(modes.length()==1,"invalid modes file was replaced");
            }
        }
        System.out.println("PASS JNI damaged modes: initial and live privacy, context and retained pin");
    }

    public static void main(String[] args) throws Exception {
        Context fixture=new Context(new File(args[0]),new File(args[1]),new File(args[2]));
        EditorPauseTest.main(new String[0]);
        AssertionError failure=null;
        try {
            int shared=new BridgeTest().run(fixture);
            System.out.println("PASS host JNI shared checks="+shared);
        } catch(AssertionError e) {
            failure=e;
        }
        String words="zzfill\t"+FILL+"\nzzeighteen\t"+FILL.substring(0,18)+"\nzznineteen\t"+FILL.substring(0,19)+"\n";
        String error=Bridge.saveWords(fixture,words);
        if(!error.isEmpty()) throw new AssertionError(error);
        try(Bridge bridge=new Bridge(fixture,NO_LEARN)) {
            HostTest test=new HostTest(fixture,bridge);
            test.check(Bridge.preferences(fixture,2,null).length==0,"reset test profile");
            test.context();
            test.window();
            test.editors();
            test.privacy();
            System.out.println("PASS host JNI additional checks="+test.checks);
        } catch(AssertionError e) {
            if(failure==null) throw e;
            failure.addSuppressed(e);
        }
        if(failure!=null) throw failure;
        separateEditors(fixture);
        damagedModes(args);
    }
}
