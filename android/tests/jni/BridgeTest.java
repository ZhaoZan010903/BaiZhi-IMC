package im.baizhi;

import android.app.Activity;
import android.app.Instrumentation;
import android.content.Context;
import android.os.Bundle;
import android.util.Log;
import java.io.IOException;
import java.util.Arrays;

import static im.baizhi.Bridge.*;

/** Exercises the unmodified app Bridge, packaged NDK library and dictionaries. */
public final class BridgeTest extends Instrumentation {
    private static final String PACKAGE = "im.baizhi.jnitest";
    private static final int BACK = 8, ENTER = 13, SPACE = 32, SPLIT = 222;
    private int checks;
    private String phase = "sandbox";
    private Bridge engine;
    private Context context;

    @Override public void onCreate(Bundle arguments) {
        super.onCreate(arguments);
        start();
    }

    @Override public void onStart() {
        Bundle report = new Bundle();
        int status = Activity.RESULT_CANCELED;
        try {
            context = getTargetContext();
            check(PACKAGE.equals(getContext().getPackageName()) && PACKAGE.equals(context.getPackageName()) &&
                context.getApplicationInfo().uid == android.os.Process.myUid(), "unexpected test target");
            try (Bridge bridge = new Bridge(context, NO_LEARN)) {
                engine = bridge;
                pinyin();
                nineKey();
                nineKeySplit();
                language();
                correction();
                schemes();
                extras();
                symbolsAndMath();
                contextual();
                sentenceBoundaries();
            }
            personalDictionary();
            learning();
            smart();
            phase = "Android code parser";
            CodeTest.main(new String[0]);
            report.putString("stream", "\nBAIZHI_JNI_PASS checks=" + checks +
                " api=" + android.os.Build.VERSION.SDK_INT +
                " abi=" + System.getProperty("os.arch") + "\n");
            status = Activity.RESULT_OK;
        } catch (Throwable error) {
            report.putString("stream", "\nBAIZHI_JNI_FAIL phase=" + phase +
                " checks=" + checks + "\n" + Log.getStackTraceString(error));
        }
        finish(status, report);
    }

    private void check(boolean ok, String detail) {
        checks++;
        if (!ok) throw new AssertionError(detail);
    }

    private void equal(String expected, String actual) {
        check(expected.equals(actual), "expected [" + expected + "], got [" + actual + "]");
    }

    // Bridge reuses its Frame on every key. Compare each result before sending
    // the next event, and retain only copies of individual immutable strings.
    private Frame type(String keys) {
        for (int i = 0; i < keys.length(); i++)
            equal("", engine.send(KEY, Character.toUpperCase(keys.charAt(i))).commit());
        return engine.state;
    }

    private Frame digits(String number) {
        for (int i = 0; i < number.length(); i++)
            equal("", engine.send(DIGIT, number.charAt(i) - '0').commit());
        equal(number, engine.state.digits());
        return engine.state;
    }

    private void first(String expected) {
        Frame f = engine.state;
        check(f.candidates() > 0, "empty candidates for " + f.raw());
        equal(expected, f.word(0));
    }

    private void picked(String expected) {
        first(expected);
        Frame f = engine.send(CLICK, 0);
        equal(expected, f.commit());
        check(f.raw().isEmpty() && f.digits().isEmpty() && f.inlineText().isEmpty() &&
            f.candidates() == 0 && f.spellings().length == 0, "stale composition after selection");
    }

    private void pinyin() {
        phase = "pinyin";
        check(engine.send(READ, 0).has(CHINESE), "default language");
        Frame f = type("nihao");
        equal("nihao", f.raw());
        equal("ni'hao", f.reading());
        equal("", f.inlineText());
        picked("你好");
        engine.send(RESET, 0);
        type("baizhishurufa");
        picked("白纸输入法");
        engine.send(RESET, 0);
        type("woxiangzhidaomingtianbeijingdetqzmy");
        picked("我想知道明天北京的天气怎么样");
    }

    private void nineKey() {
        phase = "nine-key";
        engine.send(RESET, 0);
        equal("nihao", digits("64426").raw());
        first("你好");
        Frame f = engine.send(KEY, BACK);
        equal("6442", f.digits());
        check(f.raw().length() == 4, "backspace did not update spelling");
        engine.send(DIGIT, 6);
        equal("64426", f.digits());
        equal("nihao", f.spellings()[0]);
        picked("你好");
        engine.send(RESET, 0);
        f = digits("94664");
        String[] options = f.spellings();
        int index = Arrays.asList(options).indexOf("xiong");
        check(options.length >= 2 && index >= 0, "missing xiong in " + Arrays.toString(options));
        if (index == 0) {
            engine.send(SELECT, 1);
            equal(options[1], f.raw());
        }
        engine.send(SELECT, index);
        equal("xiong", f.raw());
        equal("94664", f.digits());
        check(f.candidates() > 0, "empty alternate reading");
        picked(f.word(0));
        engine.send(RESET, 0);
        equal("zhongguo", digits("94664486").raw());
        equal("中国", engine.send(KEY, SPACE).commit());
        equal("", f.digits());
        digits("6");
        engine.send(KEY, BACK);
        check(f.raw().isEmpty() && f.digits().isEmpty() && f.spellings().length == 0, "last digit removal");
    }

    private void nineKeySplit() {
        phase = "nine-key explicit syllable boundaries";
        engine.send(RESET, 0);
        Frame f = digits("94");
        int xi = Arrays.asList(f.spellings()).indexOf("xi");
        check(xi >= 0, "missing xi");
        engine.send(SELECT, xi);
        equal("xi", f.raw());
        equal("", engine.send(KEY, SPLIT).commit());
        equal("xi'", f.raw());
        equal("94'", f.digits());
        check(f.spellings().length == 0, "stale options after separator");
        engine.send(KEY, SPLIT);
        equal("xi'", f.raw());
        engine.send(DIGIT, 2);
        engine.send(DIGIT, 6);
        equal("94'26", f.digits());
        equal("xi'an", f.raw());
        equal("xi'an", f.reading());
        first("西安");
        for (String option : f.spellings())
            check(option.startsWith("xi'"), "lost locked prefix in " + option);
        int bo = Arrays.asList(f.spellings()).indexOf("xi'bo");
        check(bo >= 0, "missing bo after xi");
        engine.send(SELECT, bo);
        equal("xi'bo", f.raw());
        equal("94'26", f.digits());
        engine.send(KEY, BACK);
        equal("94'2", f.digits());
        engine.send(KEY, BACK);
        equal("xi'", f.raw());
        engine.send(KEY, BACK);
        equal("94", f.digits());
        equal("xi", f.raw());
        check(Arrays.asList(f.spellings()).contains("yi"), "previous segment still locked");
        engine.send(KEY, SPLIT);
        engine.send(DIGIT, 2);
        engine.send(DIGIT, 6);
        picked("西安");
    }

    private void language() {
        phase = "english";
        engine.send(RESET, 0);
        type("duola");
        Frame f = engine.send(CLICK, -3);
        equal("哆啦", f.commit());
        check(!f.has(CHINESE), "language toggle to English");
        equal("A", engine.send(KEY, 'A', true).commit());
        equal("b", engine.send(KEY, 'B').commit());
        check(engine.send(CLICK, -3).has(CHINESE), "language toggle to Chinese");
        type("meng");
        picked("梦");
        engine.send(RESET, 0);
        type("duolaameng");
        picked("哆啦A梦");
        check(!engine.send(CONFIG, NO_LEARN | START_EN).has(CHINESE), "English startup");
        check(engine.send(CONFIG, NO_LEARN).has(CHINESE), "Chinese startup");
    }

    private void correction() {
        phase = "correction and inline";
        Frame f = type("haodi");
        first("好滴");
        equal("hao'di", f.reading());
        check(f.info[2] == 0 && f.info[4] == 0, "valid spelling was repaired");
        engine.send(KEY, BACK);
        first("好的");
        type("i");
        equal("好滴", engine.send(KEY, SPACE).commit());
        type("shouduao");
        first("收到");
        equal("shou'duao", f.reading());
        check(f.info[1] == 6 && f.info[2] == 1, "strikethrough range " + Arrays.toString(f.info));
        equal("", f.inlineText());
        engine.send(CLICK, -13);
        check(f.has(INLINE), "inline toggle");
        equal("shoudao", f.inlineText());
        equal("shouduao", f.raw());
        equal("shouduao", engine.send(KEY, ENTER).commit());
        engine.send(CONFIG, NO_LEARN | INLINE);
        type("beijng");
        first("北京");
        equal("beijing", f.inlineText());
        check(f.info[3] >= 0 && f.info[4] == 1 && f.reading().charAt(f.info[3]) == 'i', "inserted letter");
        picked("北京");
        engine.send(CONFIG, NO_LEARN | (1 << 7));
        type("shouduao");
        check(f.info[2] == 0 && f.info[4] == 0, "correction disabled");
    }

    private void schemes() {
        phase = "double pinyin and wubi";
        engine.send(CONFIG, NO_LEARN | (1 << 5));
        equal("ni'hao", type("nihc").reading());
        picked("你好");
        engine.send(CONFIG, NO_LEARN | (2 << 5));
        equal("ni'hao", type("nihk").reading());
        picked("你好");
        engine.send(CONFIG, NO_LEARN | SCHEME);
        Frame f = type("wqvbkhlg");
        first("你好");
        equal("你好", engine.send(KEY, SPACE).commit());
        equal("khlg", f.raw());
        picked("中国");
        engine.send(RESET, 0);
        type("wqvb");
        equal("您好", f.word(1));
        equal("您好", engine.send(CLICK, 1).commit());
    }

    private void extras() {
        phase = "traditional, punctuation and emoji";
        engine.send(CONFIG, NO_LEARN | TRADITIONAL);
        type("zhongguo");
        picked("中國");
        equal("中國", Bridge.traditional("中国"));
        engine.send(CONFIG, NO_LEARN);
        equal("。", engine.send(KEY, 0xbe).commit());
        engine.send(CLICK, -4);
        equal(".", engine.send(KEY, 0xbe).commit());
        engine.send(CLICK, -5);
        equal("１", engine.send(KEY, '1').commit());
        engine.send(CONFIG, NO_LEARN);
        type("dianzan");
        equal("👍", engine.state.word(2));
        equal("👍", engine.send(CLICK, 2).commit());
    }

    private void symbolsAndMath() {
        phase = "symbol catalogue and calculation";
        engine.send(CONFIG,NO_LEARN);
        String[] titles=Bridge.symbols(-1);
        check(titles.length==13,"symbol groups");
        int words=0;
        for(int i=0;i<titles.length;i++){
            String[] group=Bridge.symbols(i);
            check(group.length>0,"empty group");
            words+=group.length;
            if(titles[i].equals("物理")) check(Arrays.asList(group).contains("m/s²"),"unit");
            if(titles[i].equals("颜文字")) check(Arrays.asList(group).contains("(^_^)"),"face");
        }
        check(words>900 && Bridge.symbols(titles.length).length==0,"catalogue bounds");
        Frame f=type("yi");
        equal("意",f.word(3));
        check(f.temporary(4) && !f.temporary(3),"temporary slot");
        equal("①",engine.send(CLICK,4).commit());
        type("jiahao");
        equal("+",engine.send(CLICK,1).commit());
        type("deerta");
        equal("Δ",engine.send(CLICK,1).commit());
        type("vxheart");
        check(f.has(TOOLS) && f.suggestion()==-1,"explicit Emoji");
        picked("❤️");
        type("ve");
        check(f.candidates()==25,"expanded Emoji page");
        equal("比心",Bridge.emojiName(f.word(6)));
        equal("中国",Bridge.emojiName("🇨🇳"));
        check(Bridge.emojiName("白纸")==null,"unknown Emoji label");
        for (int i=0;i<f.candidates();i++) check(!f.temporary(i),"unexpected symbol flag");
        String lowerRow=f.word(17);
        equal(lowerRow,engine.send(CLICK,17).commit());
        type("veheart");
        picked("❤️");
        type("vewuxinghongqi");
        picked("🇨🇳");
        type("vyku");
        picked("(T_T)");
        engine.send(CLICK,OPEN_MATH);
        check(f.has(MATH),"arithmetic keypad");
        type("12");
        engine.send(KEY,187,true);
        type("3");
        engine.send(KEY,'8',true);
        type("2");
        equal("18",f.word(0));
        equal("12+3×2=18",engine.send(CLICK,1).commit());
        check(!f.has(MATH),"return to original layout");
    }

    private void contextual() {
        phase="local context and segmentation";
        for(int flags:new int[]{NO_LEARN,NO_LEARN | (1<<30)}) {
            engine.send(CONFIG,flags);
            type("qiche");picked("汽车");
            equal("。",engine.send(KEY,190).commit());
            type("hao");picked("好");
            equal("。",engine.send(KEY,190).commit());
            type("youxiang");picked(flags==NO_LEARN?"油箱":"邮箱");
        }
        engine.send(CONFIG,NO_LEARN);
        type("womenxianquchidianshenme");
        first("我们先去吃点什么");
        check(engine.state.candidates()>=2,"missing sentence alternatives");
        engine.send(RESET,0);
        type("haodi");
        equal("hao'di",engine.state.reading());
        picked("好滴");
    }

    private void sentenceBoundaries() {
        phase="sentence boundaries, erase and editor actions";
        final int continuous=1<<26, noContext=1<<10;
        engine.send(CONFIG, NO_LEARN | continuous);
        type("kaihui");picked("开会");
        equal("（",engine.send(KEY,'9',true).commit());
        equal("）",engine.send(KEY,'0',true).commit());
        equal("、",engine.send(KEY,220).commit());
        equal("：",engine.send(KEY,186,true).commit());
        equal("《",engine.send(KEY,188,true).commit());
        equal("》",engine.send(KEY,190,true).commit());
        check(!engine.state.has(CONTINUATION),"inline punctuation offered a new reply");
        for(int clear:new int[]{ERASED, RESET}) {
            engine.send(RESET,0);
            type("kaihui");picked("开会");
            if(clear==ERASED) equal("？",engine.send(KEY,191,true).commit());
            else equal("",engine.send(NEW_PARAGRAPH,0).commit());
            check(engine.state.has(CONTINUATION) && engine.state.candidates()>0,"missing next-turn suggestions");
            Frame after=engine.send(clear,0);
            check(!after.has(CONTINUATION) && after.candidates()==0 && after.commit().isEmpty(),
                  "stale reply after delete or send");
        }
        engine.send(CONFIG, NO_LEARN | noContext | continuous);
        type("kaihui");picked("开会");
        check(!engine.send(NEW_PARAGRAPH,0).has(CONTINUATION),"no-context editor exposed a reply");
        engine.send(CONFIG, NO_LEARN);
    }

    private void personalDictionary() throws IOException {
        phase = "private dictionary";
        String sample = "bai zhi ce shi\t白纸测试专用词\n";
        equal("", Bridge.saveWords(context, sample));
        equal(sample, Bridge.words(context));
        check(!Bridge.saveWords(context, "missing").isEmpty(), "malformed dictionary accepted");
        equal(sample, Bridge.words(context));
        try (Bridge bridge = new Bridge(context, NO_LEARN)) {
            engine = bridge;
            type("bzcs");
            picked("白纸测试专用词");
            bridge.send(RESET, 0);
            type("baizhiceshi");
            picked("白纸测试专用词");
            bridge.send(RESET,0);
            type("baizcshi");
            picked("白纸测试专用词");
        }
        phase="isolated dictionary recovery";
        try (java.io.RandomAccessFile bad = new java.io.RandomAccessFile(
                new java.io.File(context.getNoBackupFilesDir(),"baizhi.lex"),"rw")) {
            bad.write(0);
        }
        try (Bridge repaired = new Bridge(context, NO_LEARN)) {
            engine=repaired;
            type("bzcs");
            picked("白纸测试专用词");
        }
        equal("", Bridge.saveWords(context, ""));
        equal("", Bridge.words(context));
    }

    private void smart() throws IOException {
        phase="personalization, dialogue and names";
        Bridge.preferences(context,2,null);
        try(Bridge bridge=new Bridge(context,0)) {
            engine=bridge;
            equal("了",type("l").word(1));
            equal("了",bridge.send(CLICK,1).commit());
            bridge.send(RESET,0);
            type("l");picked("了");
            bridge.send(RESET,0);
            equal("GitHub",type("gith").word(1));
            bridge.send(RESET,0);
            type("kaihui");picked("开会");
            equal("。",bridge.send(KEY,190).commit());
            equal("记得准时参加",type("jd").word(1));
            bridge.send(RESET,0);
            type("zhangwei");
            equal("张伟",bridge.send(CLICK,-30).word(0));
            equal("张薇",bridge.send(CLICK,3).commit());
            bridge.send(RESET,0);
            equal("张薇",type("zw").word(1));
            check(Bridge.preferences(context,0,null).length>0,"personal rules");
        }
    }

    private void learning() throws IOException {
        phase = "nine-key learning and privacy";
        try (Bridge bridge = new Bridge(context, 0)) {
            engine = bridge;
            Frame f = digits("64426");
            int index = Arrays.asList(f.spellings()).indexOf("nigan");
            check(index >= 0, "missing nigan alternative");
            bridge.send(SELECT, index);
            equal("nigan", f.raw());
            picked("你敢");
        }
        try (Bridge bridge = new Bridge(context, 0)) {
            engine = bridge;
            equal("nigan", digits("64426").raw());
            bridge.send(CONFIG, NO_LEARN);
            equal("nihao", digits("64426").raw());
        }
    }
}
