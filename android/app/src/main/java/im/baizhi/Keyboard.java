package im.baizhi;

import android.content.*;
import android.graphics.*;
import android.inputmethodservice.InputMethodService;
import android.os.*;
import android.text.*;
import android.text.style.*;
import android.view.*;
import android.view.inputmethod.*;
import android.widget.*;
import java.io.IOException;
import static android.view.ViewGroup.LayoutParams.*;
import static im.baizhi.Bridge.*;
import static im.baizhi.KeyViews.*;

/** The IME owns one native session. Only a confirmed candidate enters the editor by default. */
public final class Keyboard extends InputMethodService implements SharedPreferences.OnSharedPreferenceChangeListener {
    private static final int LETTERS=0, NINE=1, INK=2, SYMBOL=3, NUMBER=4, SHELF=5, CALC=6;
    private int symbolGroup, symbolPage;
    private String[] sectionTitles, sectionWords;
    private static final int NO_CONTEXT=1<<10;
    private final Handler main=new Handler(Looper.getMainLooper());
    private SharedPreferences settings;
    private Bridge bridge;
    private final EditorPause pause=new EditorPause();
    private Frame f=new Frame();
    private KeyViews ui;
    private LinearLayout root, grid, top;
    private LinearLayout toolbar, upper, lower, codes, choices;
    private final TextView[] caps=new TextView[26];
    private TextView language, comma, period, spacebar, symbolMode;
    private View shiftKey;
    private boolean wasShift, wasLock;
    private int barMode=-1;
    private ClipShelf shelf;
    private boolean showShelf,showLayouts,showClips,hasCode,multiline,customAction;
    private int fieldType;
    private TextView returnKey;
    private long lastAction;
    private InkPad pad;
    private String[] inkWords={};
    private int flags, layout, built=-1, symbols, action, nextCursor=-1;
    private boolean secure, numeric, noLearn, inline, shifted, locked, dead, failed, active;
    private String enter="换行";
    private long lastShift;
    private final Runnable eraseRepeat=new Runnable(){
        @Override public void run() {
            if (!active || dead) return;
            erase();
            main.postDelayed(this,68);
        }
    };

    @Override public void onCreate(){
        super.onCreate();
        settings=getSharedPreferences("baizhi",MODE_PRIVATE);
        shelf=new ClipShelf(this,this::paste);
        CodeListener.setListener(this::updateCode);
        settings.registerOnSharedPreferenceChangeListener(this);
        readOptions();
        Context app=getApplicationContext();
        int startFlags=options();
        new Thread(()->{
            try {
                Bridge ready=new Bridge(app,startFlags);
                main.post(()->{
                    if(dead){ready.close();return;}
                    bridge=ready;
                    configure();
                });
            } catch (IOException|RuntimeException|LinkageError error) {
                main.post(()->{failed=true;if(!dead) refresh();});
            }
        },"baizhi-open").start();
    }

    @Override public void onDestroy(){
        dead=true;
        main.removeCallbacks(eraseRepeat);
        settings.unregisterOnSharedPreferenceChangeListener(this);
        CodeListener.setListener(null);
        shelf.clear();
        // InputMethodService calls back into onFinishInputView and onFinishInput
        // while tearing down an active keyboard. Keep their resources alive.
        try {super.onDestroy();}
        finally {
            if(pad!=null) {pad.close();pad=null;}
            if(bridge!=null) {bridge.close();bridge=null;}
        }
    }
    @Override public boolean onEvaluateFullscreenMode(){return false;}
    @Override public View onCreateInputView(){
        if(showShelf) {shelf.dismiss();showShelf=false;}
        ui=new KeyViews(this);
        root=ui.line(true);
        root.setBackgroundColor(ui.paper);
        root.setPadding(ui.dp(2),0,ui.dp(2),ui.dp(4));
        top=ui.line(true);
        toolbar=upper=lower=null;
        barMode=-1;
        grid=ui.line(true);
        root.addView(top,MATCH_PARENT,ui.header);
        root.addView(grid,MATCH_PARENT,ui.row*4);
        built=-1;
        refresh();
        return root;
    }

    private void readOptions(){
        layout=Math.max(0,Math.min(INK,settings.getInt("layout",0)));
        flags=settings.getInt("flags",0);
        showLayouts=settings.getBoolean("showLayouts",false);
        showClips=settings.getBoolean("clipboard",true);
    }
    private int options(){
        int enabled=layout==LETTERS ? flags : flags&~SCHEME;
        if (secure || noLearn) enabled|=NO_LEARN|NO_CONTEXT;
        return enabled;
    }
    @Override public void onSharedPreferenceChanged(SharedPreferences prefs,String key){
        if(dead) return;
        if("smsCode".equals(key) || "clipboard".equals(key) || "showLayouts".equals(key)){
            readOptions();
            if(!showClips) {shelf.clear();showShelf=false;}
            barMode=-1;
            updateCode();
            return;
        }
        if (dead || !("flags".equals(key) || "layout".equals(key))) return;
        if (prefs.getInt("layout",0)==layout && prefs.getInt("flags",0)==flags) return;
        cancelInline();
        readOptions();
        configure();
    }
    private void configure(){
        pause.clear();
        nextCursor=-1;
        if(showShelf) {showShelf=false;shelf.dismiss();}
        clearInk();
        shifted=locked=false;
        symbols=0;
        if (bridge!=null) f=bridge.send(CONFIG,options());
        built=-1;
        refresh();
    }
    @Override public void onStartInput(EditorInfo info,boolean restarting){
        super.onStartInput(info,restarting);
        main.removeCallbacks(eraseRepeat);
        int type=info.inputType, cls=type&InputType.TYPE_MASK_CLASS, v=type&InputType.TYPE_MASK_VARIATION;
        fieldType=cls;
        shelf.clear();
        showShelf=false;
        numeric=cls==InputType.TYPE_CLASS_NUMBER || cls==InputType.TYPE_CLASS_PHONE || cls==InputType.TYPE_CLASS_DATETIME;
        secure=type==InputType.TYPE_NULL || (cls==InputType.TYPE_CLASS_TEXT &&
                (v==InputType.TYPE_TEXT_VARIATION_PASSWORD || v==InputType.TYPE_TEXT_VARIATION_WEB_PASSWORD ||
                 v==InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD)) ||
                (cls==InputType.TYPE_CLASS_NUMBER && v==InputType.TYPE_NUMBER_VARIATION_PASSWORD);
        noLearn=(info.imeOptions&EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING)!=0;
        multiline=cls==InputType.TYPE_CLASS_TEXT && (type&InputType.TYPE_TEXT_FLAG_MULTI_LINE)!=0;
        boolean suppressed=(info.imeOptions&EditorInfo.IME_FLAG_NO_ENTER_ACTION)!=0;
        action=suppressed ? 0 : info.imeOptions&EditorInfo.IME_MASK_ACTION;
        customAction=!suppressed && !TextUtils.isEmpty(info.actionLabel) && info.actionId!=0;
        lastAction=0;
        switch(action){
            case EditorInfo.IME_ACTION_DONE: enter="完成"; break;
            case EditorInfo.IME_ACTION_GO: enter="前往"; break;
            case EditorInfo.IME_ACTION_SEND: enter="发送"; break;
            case EditorInfo.IME_ACTION_SEARCH: enter="搜索"; break;
            case EditorInfo.IME_ACTION_NEXT: enter="下一个"; break;
            case EditorInfo.IME_ACTION_PREVIOUS: enter="上一个"; break;
            default: enter=multiline?"换行":"完成";
        }
        if(customAction) {action=info.actionId;enter=info.actionLabel.toString();}
        nextCursor=-1;
        cursor=info.initialSelStart;
        inline=false;
        inlineLength=0;
        readOptions();
        configure();
    }
    @Override public void onStartInputView(EditorInfo info,boolean restarting){
        super.onStartInputView(info,restarting);
        if(pause.pending()) {
            boolean same=pause.resume(getCurrentInputConnection(),info.packageName,info.fieldId,cursor,
                !plain() && !noLearn && (options()&(NO_LEARN|NO_CONTEXT))==0);
            if(bridge!=null) f=bridge.send(same?RESUME_EDITOR:RESET,0);
        }
        active=true;
        refresh();
        updateCode();
    }
    @Override public void onFinishInputView(boolean finishing){
        EditorInfo info=getCurrentInputEditorInfo();
        boolean keep=info!=null && pause.save(getCurrentInputConnection(),info.packageName,info.fieldId,cursor,
            active && !finishing && !dead && !plain() && !noLearn && !inline && !composing() &&
            !hasInk() && !showShelf && nextCursor<0 && (options()&(NO_LEARN|NO_CONTEXT))==0);
        if(!keep) pause.clear();
        active=false;
        shelf.clear();
        showShelf=false;
        if(grid!=null && (built&15)==SHELF){grid.removeAllViews();built=-1;}
        main.removeCallbacks(eraseRepeat);
        cancelInline();
        clearInk();
        if(bridge!=null) f=bridge.send(keep?PAUSE_EDITOR:RESET,0);
        super.onFinishInputView(finishing);
    }
    @Override public void onFinishInput(){
        pause.clear();
        active=false;
        shelf.clear();
        showShelf=false;
        main.removeCallbacks(eraseRepeat);
        cancelInline();
        clearInk();
        if(bridge!=null) f=bridge.send(RESET,0);
        super.onFinishInput();
    }

    @Override public void onUpdateSelection(int oldStart,int oldEnd,int start,int end,int spanStart,int spanEnd){
        super.onUpdateSelection(oldStart,oldEnd,start,end,spanStart,spanEnd);
        if(pause.moved(start,end) && bridge!=null) f=bridge.send(RESET,0);
        cursor=start;
        if(!active) return;
        EditorPause.Selection change=EditorPause.selection(oldStart,oldEnd,start,end,spanStart,spanEnd,nextCursor,inline);
        if(change==EditorPause.Selection.UNCHANGED) return;
        nextCursor=-1;
        if(change==EditorPause.Selection.ACKNOWLEDGED) return;
        // A move to a different cursor position ends this composition and its context.
        if (inline && spanStart<0) {inline=false;inlineLength=0;}
        if (bridge!=null && !secure && !numeric) reset();
    }

    private void cancelInline(){
        if (!inline) return;
        inline=false;
        inlineLength=0;
        InputConnection c=getCurrentInputConnection();
        if (c!=null) {
            c.setComposingText("",1);
            c.finishComposingText();
        }
    }
    private void reset(){
        nextCursor=-1;
        cancelInline();
        clearInk();
        if (bridge!=null) f=bridge.send(RESET,0);
        refresh();
    }
    private boolean plain(){return secure || numeric || bridge==null;}
    private boolean chinese(){return !plain() && f.has(CHINESE);}
    private boolean composing(){return !f.raw().isEmpty() || f.has(EMOJI);}
    private boolean hasInk(){return pad!=null && pad.hasInk();}
    private int surface(){
        if (showShelf) return SHELF;
        if (numeric) return NUMBER;
        if (!plain() && f.has(MATH)) return CALC;
        if (symbols!=0) return SYMBOL;
        return chinese() && !f.has(EMOJI) ? layout : LETTERS;
    }
    private void commit(String text){
        InputConnection c=getCurrentInputConnection();
        if(c==null || text.isEmpty()) return;
        // Remember the expected cursor after our own commit so that the next character
        // can use the previous word. Never read the text surrounding the cursor.
        if (!plain()) {
            nextCursor=cursor<0 ? -1 : cursor+text.length()-inlineLength;
            cursor=nextCursor;
        }
        if(!c.commitText(text,1)) {
            cursor=nextCursor=-1;
            if(!plain()) f=bridge.send(RESET,0);
        }
        inlineLength=0;
        inline=false;
    }
    private int cursor=-1, inlineLength;
    private void send(int kind,int value){send(kind,value,false);}
    private void send(int kind,int value,boolean shift){
        if(bridge==null || secure || numeric) return;
        InputConnection c=getCurrentInputConnection();
        if (c==null) return;
        f=bridge.send(kind,value,shift);
        c.beginBatchEdit();
        try {
            if (!f.commit().isEmpty()) commit(f.commit());
            String edit=f.has(INLINE) && !f.has(EMOJI) ? f.inlineText() : "";
            if (!edit.isEmpty()) {
                inline=c.setComposingText(edit,1);
                if (inline) inlineLength=edit.length();
            }
            else cancelInline();
        } finally { c.endBatchEdit(); }
        refresh();
    }

    private void erase(){
        if (hasInk()) {
            inkWords=new String[0];
            pad.undo();
            refresh();
        } else if (composing()) send(KEY,8);
        else {
            if (!plain()) {
                // ERASED has already discarded the dialogue. Acknowledging a
                // single-unit deletion lets Session validate a quick correction
                // without reading the text that the editor removed.
                nextCursor=cursor>0 ? cursor-1 : -1;
                cursor=nextCursor;
                f=bridge.send(ERASED,0);
                refresh();
            }
            sendDownUpKeyEvents(KeyEvent.KEYCODE_DEL);
        }
    }
    private void enterKey(LinearLayout line,float weight){
        returnKey=ui.button(line,enter,weight,15,Color.WHITE,ui.accent,()->finish(false));
        if(multiline && (customAction || action>EditorInfo.IME_ACTION_NONE))
            returnKey.setOnLongClickListener(v->{finish(true);return true;});
    }
    private void finish(boolean newline){
        if(!active) return;
        long now=SystemClock.uptimeMillis();
        if (hasInk()) {lastAction=now;pickInk(0); return;}
        if (composing()) {lastAction=now;send(KEY,32); return;}
        InputConnection c=getCurrentInputConnection();
        if (c==null) return;
        if (!newline && (customAction || action>EditorInfo.IME_ACTION_NONE)){
            if (lastAction!=0 && now-lastAction<350) return;
            if (!plain()) reset();
            lastAction=now;
            c.performEditorAction(action);
        } else if(multiline) {
            // Raw Enter events can be intercepted as Send in chat editors.
            if(!plain()) f=bridge.send(NEW_PARAGRAPH,0);
            commit("\n");
            refresh();
        } else {
            if(!plain()) reset();
            requestHideSelf(0);
        }
    }
    private void clearInk(){
        if(pad!=null) pad.clear();
        inkWords=new String[0];
    }
    private void pickInk(int i){
        if(i>=inkWords.length || !hasInk()) return;
        commit(inkWords[i]);
        clearInk();
        refresh();
    }
    private void letter(int key){
        boolean upper=shifted;
        if(!locked) shifted=false;
        if(plain()){
            commit(String.valueOf((char)(upper ? key : key+32)));
            if(upper) refresh();
        } else send(KEY,key,upper);
    }
    private void space(){
        if(hasInk()) pickInk(0);
        else if(plain()) commit(" ");
        else send(KEY,32);
    }
    private void symbol(char ch) {
        if (hasInk()) {
            if (inkWords.length==0) return;
            pickInk(0);
        }
        if(plain()){commit(String.valueOf(ch));return;}
        if(ch>='0' && ch<='9') {send(KEY,ch);return;}
        String plainKeys=";=,-./"+(char)96+"[\\]'";
        String upperKeys=":+<_>?~{|}\"";
        int k=plainKeys.indexOf(ch);
        boolean shift=k<0;
        if(shift) k=upperKeys.indexOf(ch);
        if(k>=0) {send(KEY,k<7?186+k:219+k-7,shift);return;}
        k=")!@#$%^&*(".indexOf(ch);
        if(k>=0) {send(KEY,'0'+k,true);return;}
        send(RESET,0);
        commit(String.valueOf(ch));
    }
    private void toggleLanguage(){
        if(plain()) return;
        symbols=0;
        shifted=locked=false;
        clearInk();
        send(CLICK,-3);
    }
    private void setLayout(int which){
        if(plain()) return;
        if(!chinese()) send(CLICK,-3);
        layout=which;
        settings.edit().putInt("layout",layout).apply();
        configure();
    }
    private void switchSymbols(){
        if(hasInk() || f.has(EMOJI)) return;
        if(chinese() && (flags&SCHEME)==0 && f.raw().equals("v")) {
            shifted=locked=false;
            send(KEY,187);
            return;
        }
        if (composing()) send(KEY,32);
        if (composing()) return;
        shifted=locked=false;
        symbols=symbols==0?1:0;
        refresh();
    }
    private void refresh(){
        if(root==null || dead) return;
        int signature=surface() | symbols<<4 | (f.has(EMOJI)?2048:0) |
                (plain()?4096:0) | (surface()!=LETTERS && f.has(PUNCT)?1024:0);
        if(built!=signature) {
            built=signature;
            grid.animate().cancel();
            grid.setAlpha(1);
            grid.setTranslationY(0);
            shiftKey=language=comma=period=spacebar=symbolMode=returnKey=null;
            grid.removeAllViews();
            switch(surface()){
                case SHELF: grid.addView(shelf.open(ui),MATCH_PARENT,MATCH_PARENT); break;
                case INK: handwriting(); break;
                case NINE: nineKeys(); break;
                case SYMBOL: symbolKeys(); break;
                case NUMBER: numberKeys(); break;
                case CALC: calculationKeys(); break;
                default: letters();
            }
            // A fast thumb may land on the new layout before the next vsync.
            if(grid.getWidth()>0 && grid.getHeight()>0){
                grid.measure(View.MeasureSpec.makeMeasureSpec(grid.getWidth(),View.MeasureSpec.EXACTLY),
                        View.MeasureSpec.makeMeasureSpec(grid.getHeight(),View.MeasureSpec.EXACTLY));
                grid.layout(grid.getLeft(),grid.getTop(),grid.getRight(),grid.getBottom());
            }
        }
        updateKeys();
        if (composing() || hasInk() || (!plain() && f.has(CONTINUATION))) candidates();
        else toolbar();
    }
    private void updateKeys(){
        if(returnKey!=null){
            String label=hasInk()?"选字":composing()?"上屏":enter;
            if(!TextUtils.equals(returnKey.getText(),label)) returnKey.setText(label);
        }
        if(shiftKey!=null && (wasShift!=shifted || wasLock!=locked)){
            wasShift=shifted;
            wasLock=locked;
            for(int i=0;i<26;i++) caps[i].setText(String.valueOf((char)((shifted?'A':'a')+i)));
            shiftKey.setSelected(shifted);
            shiftKey.setContentDescription(locked?"取消大写锁定":shifted?"小写":"大写");
            ui.touch(shiftKey,shifted?ui.accent:ui.function,3,ui.compact?2:3,8,this::shift);
        }
        if(language!=null && language.isSelected()!=chinese()){
            language.setSelected(chinese());
            language.setText(chinese()?"中":"英");
            language.setContentDescription(chinese()?"切换到英文":"切换到中文");
            boolean cn=f.has(PUNCT);
            comma.setText(cn?"，":",");
            period.setText(cn?"。":".");
            String[] names={"空格","小鹤双拼","自然码","五笔 86"};
            spacebar.setText(chinese() && layout==LETTERS?names[(flags&SCHEME)>>5]:"空格");
            if(symbols!=0) symbolMode.setText(backName());
        }
    }
    private void shift(){
        long now=SystemClock.uptimeMillis();
        locked=!locked && shifted && now-lastShift<370;
        shifted=locked || !shifted;
        lastShift=now;
        updateKeys();
    }

    private void updateCode(){
        if(dead) return;
        hasCode=active && !noLearn && !CodeListener.current(this).isEmpty();
        refresh();
    }
    private void insertCode(){
        if(!active || noLearn || composing() || hasInk() || !hasCode) return;
        String code=CodeListener.current(this);
        InputConnection c=getCurrentInputConnection();
        if(!code.isEmpty() && c!=null && c.commitText(code,1)){
            if(!plain()) f=bridge.send(RESET,0);
            CodeListener.clear();
        }
        updateCode();
    }
    private void paste(String text){
        if(!active || !showShelf || !showClips || noLearn || secure) return;
        if(!plain()) f=bridge.send(RESET,0);
        commit(text);
        switchShelf();
    }
    private void switchShelf(){
        if(!active || !showClips || composing() || hasInk()) return;
        if(secure || noLearn) {
            // The target editor handles Paste without exposing its contents to the IME.
            InputConnection c=getCurrentInputConnection();
            if(c!=null) c.performContextMenuAction(android.R.id.paste);
            return;
        }
        showShelf=!showShelf;
        if(!showShelf) shelf.dismiss();
        refresh();
        if(showShelf && android.animation.ValueAnimator.areAnimatorsEnabled()){
            grid.setAlpha(.68f);
            grid.setTranslationY(ui.dp(6));
            grid.animate().alpha(1f).translationY(0).setDuration(180)
                    .setInterpolator(new android.view.animation.PathInterpolator(.23f,1,.32f,1)).start();
        }
    }
    @Override public boolean onKeyDown(int keyCode,KeyEvent event){
        if(keyCode==KeyEvent.KEYCODE_BACK && showShelf) {switchShelf();return true;}
        if(keyCode==KeyEvent.KEYCODE_BACK && !plain() && f.has(MATH)) {reset();return true;}
        if(keyCode==KeyEvent.KEYCODE_BACK && symbols==3) {symbols=1;refresh();return true;}
        return super.onKeyDown(keyCode,event);
    }
    private void toolbar(){
        showFullSentences=false;
        boolean showCode=hasCode && !showShelf && symbols==0;
        int mode=showShelf?20:plain()?(secure?11:numeric?12:failed?13:14):(chinese() && symbols==0 ? layout : 3);
        if(!plain() && !showShelf && symbols!=0) mode=chinese()?15:16;
        if(showCode) mode+=32;
        if(upper!=null){upper.setVisibility(View.GONE);lower.setVisibility(View.GONE);}
        if(barMode==mode && toolbar!=null){toolbar.setVisibility(View.VISIBLE);return;}
        barMode=mode;
        if(toolbar!=null) top.removeView(toolbar);
        LinearLayout l=ui.line(false);
        toolbar=l;
        l.setPadding(ui.dp(3),0,ui.dp(3),0);
        top.addView(l,MATCH_PARENT,ui.dp(ui.compact?42:46));
        if(showShelf){
            l.addView(ui.icon(LEFT,"返回键盘",ui.ink,0,this::switchShelf),ui.dp(52),MATCH_PARENT);
            ui.add(l,ui.label("剪贴板",16,ui.ink),1);
            l.addView(ui.icon(HIDE,"收起键盘",ui.ink,0,()->requestHideSelf(0)),ui.dp(52),MATCH_PARENT);
            return;
        }
        ImageView logo=new ImageView(this);
        logo.setImageResource(R.drawable.plane);
        logo.setScaleType(ImageView.ScaleType.CENTER_INSIDE);
        logo.setContentDescription("白纸设置");
        ui.touch(logo,0,2,4,10,()->startActivity(new Intent(this,Home.class)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK|Intent.FLAG_ACTIVITY_CLEAR_TOP|Intent.FLAG_ACTIVITY_SINGLE_TOP)));
        logo.setPadding(ui.dp(6),ui.dp(10),ui.dp(6),ui.dp(10));
        ui.add(l,logo,1);
        if(showCode){
            TextView hint=ui.button(l,"填入验证码",2.8f,14,ui.blue,ui.key,this::insertCode);
            hint.setOnLongClickListener(v->{CodeListener.clear();updateCode();return true;});
        } else if(plain()){
            String text=secure?"密码输入 · 不学习":numeric?"数字键盘":failed?"词库不可用 · 英文":"正在准备词库…";
            ui.add(l,ui.label(text,14,ui.muted),3.6f);
        } else if(symbols!=0){
            ui.button(l,"符号",1.6f,15,ui.blue,ui.key,()->openSymbols(symbolGroup,0));
            if(chinese()) ui.button(l,"算式",1.6f,15,ui.blue,ui.key,()->{
                symbols=0;
                send(CLICK,OPEN_MATH);
            });
            ui.button(l,"颜文字",1.8f,14,ui.blue,ui.key,()->{
                if(sectionTitles==null) sectionTitles=Bridge.symbols(-1);
                openSymbols(sectionTitles.length-1,0);
            });
        } else if(showLayouts){
            String[] names={"26 键","9 键","手写"};
            for(int i=0;i<names.length;i++){
                int index=i;
                boolean selected=chinese() && layout==i && symbols==0;
                TextView tab=ui.button(l,names[i],1.26f,13,selected?ui.blue:ui.muted,
                        selected?ui.key:0,()->setLayout(index));
                if(selected) tab.setTypeface(Typeface.DEFAULT_BOLD);
                tab.setSelected(selected);
            }
        }
        if(!plain()) ui.add(l,ui.icon(FACE,"表情",ui.ink,0,()->{
            symbols=0;
            shifted=locked=false;
            send(CLICK,-6);
        }),1);
        if(showClips) ui.add(l,ui.icon(CLIP,secure||noLearn?"粘贴":"剪贴板",ui.ink,0,this::switchShelf),1);
        ui.add(l,ui.icon(GLOBE,"切换系统输入法",ui.ink,0,
                ()->getSystemService(InputMethodManager.class).showInputMethodPicker()),1);
        ui.add(l,ui.icon(HIDE,"收起键盘",ui.ink,0,()->requestHideSelf(0)),1);
    }

    private CharSequence marked(){
        String s=f.reading().isEmpty()?f.raw():f.reading();
        SpannableString visible=new SpannableString(s);
        for(int i=1;i<=3;i+=2) {
            int a=f.info[i], b=a+f.info[i+1];
            if(a<0 || b<=a || b>s.length()) continue;
            if(i==1) visible.setSpan(new StrikethroughSpan(),a,b,Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            visible.setSpan(new ForegroundColorSpan(i==1?0xffe75155:ui.blue),a,b,Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        }
        return visible;
    }
    private LinearLayout scroll(LinearLayout parent){
        HorizontalScrollView host=new HorizontalScrollView(this);
        host.setHorizontalScrollBarEnabled(false);
        host.setOverScrollMode(View.OVER_SCROLL_NEVER);
        LinearLayout content=ui.line(false);
        host.addView(content,WRAP_CONTENT,MATCH_PARENT);
        ui.add(parent,host,1);
        return content;
    }
    private TextView numberLabel,readingLabel,category,split,nameMode,sentenceSwitch;
    private boolean showFullSentences;
    private View prev,next;
    private int shownCount;
    private boolean inkChoices;
    private void buildStrip(){
        int height=ui.dp(ui.compact?19:22);
        upper=ui.line(false);
        top.addView(upper,MATCH_PARENT,height);
        codes=scroll(upper);
        numberLabel=cell(codes,12,ui.muted,8,null);
        readingLabel=cell(codes,ui.compact?14:15,ui.ink,9,()->{
            if(!f.has(EMOJI) && !hasInk()) send(KEY,13);
        });
        split=ui.label("'",19,ui.blue);
        split.setContentDescription("拼音分词");
        ui.touch(split,0,1,0,6,()->send(KEY,222));
        upper.addView(split,ui.dp(36),MATCH_PARENT);
        nameMode=ui.label("人名",13,ui.blue);
        ui.touch(nameMode,0,1,0,6,()->send(CLICK,-30));
        upper.addView(nameMode,ui.dp(50),MATCH_PARENT);
        category=ui.label("换一组",13,ui.blue);
        ui.touch(category,0,1,0,6,()->send(CLICK,-7));
        upper.addView(category,ui.dp(60),MATCH_PARENT);
        upper.addView(ui.icon(CANCEL,"取消",ui.muted,0,()->{
            if(f.has(EMOJI)) send(CLICK,-8);
            else reset();
        }),ui.dp(42),MATCH_PARENT);
        lower=ui.line(false);
        top.addView(lower,MATCH_PARENT,ui.header-height);
        sentenceSwitch=ui.label("全句",13,ui.blue);
        ui.touch(sentenceSwitch,ui.key,2,1,7,()->{
            showFullSentences=!showFullSentences;
            candidates();
        });
        lower.addView(sentenceSwitch,ui.dp(44),MATCH_PARENT);
        choices=scroll(lower);
        prev=ui.icon(LEFT,"上一页",ui.muted,0,()->send(CLICK,-1));
        next=ui.icon(RIGHT,"下一页",ui.ink,0,()->send(CLICK,-2));
        lower.addView(prev,ui.dp(38),MATCH_PARENT);
        lower.addView(next,ui.dp(38),MATCH_PARENT);
    }
    private TextView cell(LinearLayout line,int size,int color,int padding,Runnable fn){
        TextView item=ui.label("",size,color);
        if(fn!=null) ui.touch(item,0,1,0,6,fn);
        item.setPadding(ui.dp(padding),0,ui.dp(padding),0);
        line.addView(item,WRAP_CONTENT,MATCH_PARENT);
        return item;
    }
    // The system font may predate a symbol or a joined sequence. Change only
    // the label. Selection always uses the original slot and Unicode string.
    private void showCandidate(TextView item,String value,boolean emoji) {
        String label=null;
        if(emoji || (!value.isEmpty() && (Character.isHighSurrogate(value.charAt(0)) ||
                value.indexOf('\ufe0f')>=0))) label=Bridge.emojiName(value);
        if(!TextUtils.equals(item.getContentDescription(),label)) item.setContentDescription(label);
        if(label!=null && !item.getPaint().hasGlyph(value)) {
            SpannableString caption=new SpannableString(label);
            caption.setSpan(new RelativeSizeSpan(.76f),0,label.length(),Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            item.setText(caption);
        } else item.setText(value);
    }
    private SentencePreview[] compareSentences(int count){
        if(count==0 || f.word(0).length()<9) return null;
        String[] words=new String[count];
        for(int i=0;i<count;i++) words[i]=f.word(i);
        int buttons=44+(f.has(PREV)?38:0)+(f.has(NEXT)?38:0);
        int area=top.getWidth()-ui.dp(buttons);
        int columns=area>0 ? (area/2-ui.dp(24))/ui.dp(ui.compact?18:20) : 6;
        return SentencePreview.make(words,Math.min(11,columns));
    }
    private void showExcerpt(TextView item,String word,SentencePreview preview){
        // The entire word is spoken by accessibility services. Tap and
        // long-press actions retain the slot from the original engine frame.
        item.setContentDescription(word);
        SpannableString text=new SpannableString(preview.text);
        if(preview.begin<preview.end)
            text.setSpan(new ForegroundColorSpan(ui.blue),preview.begin,preview.end,Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        item.setText(text);
    }
    private void candidates(){
        if(upper==null) buildStrip();
        if(toolbar!=null) toolbar.setVisibility(View.GONE);
        upper.setVisibility(View.VISIBLE);
        lower.setVisibility(View.VISIBLE);
        boolean ink=hasInk(), emoji=f.has(EMOJI);
        numberLabel.setVisibility(f.digits().isEmpty()?View.GONE:View.VISIBLE);
        numberLabel.setText(f.digits());
        readingLabel.setText(ink?"手写":marked());
        category.setVisibility(emoji?View.VISIBLE:View.GONE);
        boolean pinyin=!ink && !emoji && !f.has(CONTINUATION|TOOLS) && surface()==LETTERS && (flags&SCHEME)==0;
        split.setVisibility(pinyin?View.VISIBLE:View.GONE);
        nameMode.setVisibility(pinyin?View.VISIBLE:View.GONE);
        nameMode.setText(f.has(NAMES)?"退出":"人名");
        String[] spellings=f.spellings();
        int at=2;
        for(int i=0;i<spellings.length;i++){
            if(spellings[i].equals(f.raw())) continue;
            TextView alt=(TextView)codes.getChildAt(at++);
            if(alt==null){
                alt=cell(codes,14,ui.muted,10,null);
                TextView current=alt;
                ui.touch(alt,0,1,0,6,()->send(SELECT,(Integer)current.getTag()));
                alt.setPadding(ui.dp(10),0,ui.dp(10),0);
            }
            alt.setTag(i);
            alt.setText(spellings[i]);
            alt.setVisibility(View.VISIBLE);
        }
        for(;at<codes.getChildCount();at++) codes.getChildAt(at).setVisibility(View.GONE);
        int count=ink?inkWords.length:f.candidates();
        boolean literal=!ink && count==0 && !emoji && !f.has(MATH);
        SentencePreview[] preview=ink || emoji || f.has(TOOLS|CONTINUATION)?null:compareSentences(count);
        if(preview==null) showFullSentences=false;
        sentenceSwitch.setVisibility(preview==null?View.GONE:View.VISIBLE);
        sentenceSwitch.setText(showFullSentences?"差异":"全句");
        sentenceSwitch.setContentDescription(showFullSentences?"只看候选差异":"显示完整候选句");
        shownCount=literal?1:count;
        inkChoices=ink;
        for(int i=0;i<shownCount;i++){
            TextView item=(TextView)choices.getChildAt(i);
            if(item==null){
                int index=i;
                item=cell(choices,ui.compact?18:20,i==0?ui.blue:ui.ink,12,()->{
                    if(index>=shownCount) return;
                    if(inkChoices) pickInk(index);
                    else if(f.candidates()==0) send(KEY,13);
                    else send(CLICK,index);
                });
                if(i==0) item.setTypeface(Typeface.DEFAULT_BOLD);
                item.setOnLongClickListener(v -> {
                    if(inkChoices || index>=f.candidates() || f.has(EMOJI|CONTINUATION|TOOLS) || f.temporary(index) ||
                       noLearn || (flags&NO_LEARN)!=0) return false;
                    PopupMenu menu=new PopupMenu(this,v);
                    int[] ids={40,50,60,110,120,80,70};
                    String[] labels={"固定为首选","移除手动规则","记为常用人名","优先推荐","移到末尾","忘记偏好","不再显示"};
                    String chosen=f.word(index),code=f.raw();
                    for(int j=0;j<ids.length;++j) if(ids[j]!=60 || (flags&SCHEME)==0)
                        menu.getMenu().add(0,ids[j],j,labels[j]);
                    menu.setOnMenuItemClickListener(entry->{
                        if(index<f.candidates() && code.equals(f.raw()) && chosen.equals(f.word(index)))
                            send(CLICK,-entry.getItemId()-index);
                        return true;
                    });
                    menu.show();return true;
                });
            }
            item.setVisibility(View.VISIBLE);
            item.setTextColor(i==0 || (!ink && f.suggestion()==i)?ui.blue:ui.ink);
            if(!showFullSentences && preview!=null && preview[i]!=null)
                showExcerpt(item,f.word(i),preview[i]);
            else showCandidate(item,ink?inkWords[i]:literal?f.raw():f.word(i),emoji);
        }
        for(int i=shownCount;i<choices.getChildCount();i++) choices.getChildAt(i).setVisibility(View.GONE);
        prev.setVisibility(!ink && f.has(PREV)?View.VISIBLE:View.GONE);
        next.setVisibility(!ink && f.has(NEXT)?View.VISIBLE:View.GONE);
        HorizontalScrollView trail=(HorizontalScrollView)codes.getParent();
        if(f.has(MATH)) trail.post(()->trail.fullScroll(View.FOCUS_RIGHT));
        else if(pinyin) {
            TextView activeReading=readingLabel;
            // Wait for the updated TextView width before following the end
            // of the spelling. Keep manual horizontal scrolling available.
            trail.post(()->{
                if(activeReading==readingLabel)
                    trail.scrollTo(Math.max(0,activeReading.getRight()-trail.getWidth()),0);
            });
        }
        else trail.scrollTo(0,0);
        ((HorizontalScrollView)choices.getParent()).scrollTo(0,0);
    }
    private LinearLayout row(){
        LinearLayout r=ui.line(false);
        grid.addView(r,MATCH_PARENT,ui.row);
        return r;
    }
    private TextView key(LinearLayout line,String name,float weight,int size,boolean special,Runnable fn){
        return ui.button(line,name,weight,size,ui.ink,special?ui.function:ui.key,fn);
    }
    private void eraseKey(LinearLayout l,float weight) {
        View v=ui.icon(ERASE,"退格",ui.ink,ui.function,this::erase);
        v.setOnLongClickListener(b->{eraseRepeat.run();return true;});
        v.setOnTouchListener((k,event)->{
            if(event.getActionMasked()!=MotionEvent.ACTION_DOWN && event.getActionMasked()!=MotionEvent.ACTION_MOVE)
                main.removeCallbacks(eraseRepeat);
            return false;
        });
        ui.add(l,v,weight);
    }
    private void letters(){
        for(String line:new String[]{"QWERTYUIOP","ASDFGHJKL","ZXCVBNM"}){
            LinearLayout l=row();
            boolean home=line.length()==9, lower=line.length()==7;
            if(home) ui.add(l,new Space(this),.5f);
            if(lower){
                wasShift=!shifted;
                shiftKey=ui.icon(SHIFT,"大写",ui.ink,ui.function,this::shift);
                ui.add(l,shiftKey,1.5f);
            }
            for(char code:line.toCharArray()) {
                char ch=shifted ? code : Character.toLowerCase(code);
                caps[code-'A']=key(l,String.valueOf(ch),1,ui.compact?20:23,false,()->letter(code));
            }
            if(home) ui.add(l,new Space(this),.5f);
            if(lower) eraseKey(l,1.5f);
        }
        bottom();
    }
    private void nineKeys(){
        String[] names={"'","ABC","DEF","GHI","JKL","MNO","PQRS","TUV","WXYZ"};
        for(int i=0;i<3;i++){
            LinearLayout l=row();
            for(int j=0;j<3;j++){
                int n=i*3+j;
                if(n==0) {
                    key(l,"'  分词",1,15,false,()->send(KEY,222)).setContentDescription("分词");
                } else {
                    SpannableString s=new SpannableString((n+1)+"  "+names[n]);
                    s.setSpan(new RelativeSizeSpan(.72f),0,1,Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                    s.setSpan(new ForegroundColorSpan(ui.muted),0,1,Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                    ui.button(l,s,1,ui.compact?17:19,ui.ink,ui.key,()->send(DIGIT,n+1));
                }
            }
            if(i==0) eraseKey(l,.70f);
            if(i==1) key(l,f.has(PUNCT)?"？":"?",.70f,21,true,()->symbol('?'));
            if(i==2) key(l,f.has(PUNCT)?"！":"!",.70f,21,true,()->symbol('!'));
        }
        bottom();
    }
    private void handwriting(){
        LinearLayout line=ui.line(false);
        grid.addView(line,MATCH_PARENT,ui.row*3);
        if (pad==null) pad=new InkPad(this,words->{
            if(dead || surface()!=INK || !active) return;
            inkWords=words;
            if((flags&TRADITIONAL)!=0) for(int i=0;i<words.length;i++) inkWords[i]=Bridge.traditional(words[i]);
            refresh();
        });
        if(pad.getParent() instanceof ViewGroup) ((ViewGroup)pad.getParent()).removeView(pad);
        android.graphics.drawable.GradientDrawable bg=new android.graphics.drawable.GradientDrawable();
        bg.setColor(ui.key);
        bg.setCornerRadius(ui.dp(11));
        pad.setBackground(bg);
        LinearLayout.LayoutParams padParams=new LinearLayout.LayoutParams(0,MATCH_PARENT,4.2f);
        int d=ui.dp(3);
        padParams.setMargins(d,d,d,d);
        line.addView(pad,padParams);
        LinearLayout tools=ui.line(true);
        ui.add(line,tools,1);
        for(int i=0;i<3;i++){
            LinearLayout l=ui.line(false);
            tools.addView(l,MATCH_PARENT,ui.row);
            if(i==0) eraseKey(l,1);
            if(i==1) key(l,"撤笔",1,15,true,()->{
                inkWords=new String[0];pad.undo();refresh();
            });
            if(i==2) key(l,"清空",1,15,true,()->{clearInk();refresh();});
        }
        bottom();
    }

    private void openSymbols(int group,int page) {
        if(plain() || composing()) return;
        if(sectionTitles==null) sectionTitles=Bridge.symbols(-1);
        if(sectionWords==null || group!=symbolGroup) sectionWords=Bridge.symbols(group);
        symbolGroup=group;
        symbolPage=page;
        symbols=3;
        built=-1;
        refresh();
    }
    private void catalog(){
        LinearLayout tabs=scroll(row());
        boolean faces=symbolGroup==sectionTitles.length-1;
        for(int i=0;i<sectionTitles.length;i++){
            final int group=i;
            TextView tab=cell(tabs,14,i==symbolGroup?ui.blue:ui.muted,12,()->openSymbols(group,0));
            tab.setText(sectionTitles[i]);
            if(i==symbolGroup) {
                tab.setTypeface(Typeface.DEFAULT_BOLD);
                HorizontalScrollView host=(HorizontalScrollView)tabs.getParent();
                tab.post(()->host.scrollTo(tab.getLeft()-(host.getWidth()-tab.getWidth())/2,0));
            }
        }
        int columns=faces?2:7, pageSize=2*columns;
        int pages=(sectionWords.length+pageSize-1)/pageSize;
        for(int i=0;i<2;i++){
            LinearLayout l=row();
            for(int j=0;j<columns;j++){
                int id=pageSize*symbolPage+columns*i+j;
                if(id>=sectionWords.length) {ui.add(l,new Space(this),1);continue;}
                String word=sectionWords[id];
                TextView label=key(l,word,1,faces?16:word.length()>2?14:20,false,()->{
                    if(!active || plain() || symbols!=3) return;
                    f=bridge.send(RESET,0);
                    commit(word);
                });
                label.setAutoSizeTextTypeUniformWithConfiguration(ui.dp(10),ui.dp(faces?16:21),1,
                        android.util.TypedValue.COMPLEX_UNIT_PX);
            }
        }
        LinearLayout l=row();
        key(l,backName(),1.4f,15,true,this::switchSymbols);
        key(l,"123",1.1f,15,true,()->{symbols=1;refresh();});
        ui.add(l,ui.icon(LEFT,"上一页",ui.ink,ui.function,
                ()->openSymbols(symbolGroup,(symbolPage+pages-1)%pages)),1);
        ui.add(l,ui.label((symbolPage+1)+" / "+pages,14,ui.muted),1.35f);
        ui.add(l,ui.icon(RIGHT,"下一页",ui.ink,ui.function,
                ()->openSymbols(symbolGroup,(symbolPage+1)%pages)),1);
        eraseKey(l,1.25f);
    }
    private void calculationKeys(){
        for(String keys:new String[]{"789/(","456*)","123-^","0.+%="}){
            LinearLayout l=row();
            for(char c:keys.toCharArray()){
                String title=c=='*'?"×":c=='/'?"÷":String.valueOf(c);
                if(c=='=') ui.button(l,title,1,21,Color.WHITE,ui.accent,this::space);
                else key(l,title,1,21,c<'0' || c>'9',()->symbol(c));
            }
            if(keys.startsWith("7")) eraseKey(l,1.25f);
            if(keys.startsWith("4")) key(l,"清空",1.25f,15,true,()->{reset();send(CLICK,OPEN_MATH);});
            if(keys.startsWith("1")) key(l,"算式",1.25f,15,true,()->{
                if(f.candidates()>0) send(CLICK,f.candidates()-1);
            });
            if(keys.startsWith("0")) key(l,"返回",1.25f,15,true,this::reset);
        }
    }
    private void symbolKeys(){
        if(symbols==3){catalog();return;}
        String[] lines=symbols==1?new String[]{"1234567890","-/:;()$&@\"","'!?+*=#"}:
                new String[]{"[]{}#%^*+=","_\\|~<>€£¥•","&@…·—°"+(char)96};
        for(int i=0;i<3;i++){
            LinearLayout l=row();
            if(i==2) key(l,symbols==1?"#+=":"123",1.5f,15,true,()->{symbols=3-symbols;refresh();});
            for(char c:lines[i].toCharArray()){
                String shown=String.valueOf(c);
                if (!plain() && f.has(PUNCT)){
                    String from=":;()$\"'!?[]{}\\<>^", to="：；（）￥“‘！？【】｛｝、《》…";
                    int pos=from.indexOf(c);
                    if(pos>=0) shown=to.substring(pos,pos+1);
                }
                key(l,shown,1,20,false,()->symbol(c));
            }
            if(i==2) eraseKey(l,1.5f);
        }
        bottom();
    }
    private void numberKeys(){
        for(int i=0;i<4;i++){
            LinearLayout l=row();
            for(int j=0;j<3;j++){
                String keys=fieldType==InputType.TYPE_CLASS_PHONE?"123456789*0#":
                        fieldType==InputType.TYPE_CLASS_DATETIME?"123456789-0/":"123456789-0.";
                char c=keys.charAt(i*3+j);
                key(l,String.valueOf(c),1,22,false,()->symbol(c));
            }
            if(i==0) eraseKey(l,.85f);
            if(i==1) key(l,"+",.85f,21,true,()->symbol('+'));
            if(i==2){
                char extra=fieldType==InputType.TYPE_CLASS_DATETIME?':':fieldType==InputType.TYPE_CLASS_PHONE?',':'#';
                key(l,String.valueOf(extra),.85f,21,true,()->symbol(extra));
            }
            if(i==3) enterKey(l,.85f);
        }
    }
    private String backName(){
        return chinese()?(layout==NINE?"9 键":layout==INK?"手写":(flags&SCHEME)==SCHEME?"五笔":"拼音"):"ABC";
    }
    private void bottom(){
        LinearLayout l=row();
        if(f.has(EMOJI)){
            key(l,"返回",1.5f,15,true,()->send(CLICK,-8));
            key(l,"换一组",1.7f,15,true,()->send(CLICK,-7));
            key(l,"选择表情",3.4f,16,false,this::space);
            ui.button(l,"关闭",1.6f,16,Color.WHITE,ui.accent,()->send(CLICK,-8));
            return;
        }
        symbolMode=key(l,symbols==0?"123":backName(),1.42f,16,true,this::switchSymbols);
        if(!plain()){
            language=ui.button(l,"",1.25f,17,ui.blue,ui.function,this::toggleLanguage);
            language.setSelected(!chinese());
        }
        boolean cn=!plain() && f.has(PUNCT);
        comma=key(l,cn?"，":",",1,21,false,()->symbol(','));
        comma.setOnLongClickListener(v->{symbol('\'');return true;});
        spacebar=key(l,"空格",3.42f,15,false,this::space);
        spacebar.setTextColor(ui.muted);
        period=key(l,cn?"。":".",1,21,false,()->symbol('.'));
        enterKey(l,1.68f);
    }
}
