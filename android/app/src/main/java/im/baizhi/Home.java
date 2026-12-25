package im.baizhi;

import android.animation.ValueAnimator;
import android.app.Activity;
import android.app.AlertDialog;
import android.app.NotificationManager;
import android.content.ActivityNotFoundException;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.res.ColorStateList;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Insets;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.Settings;
import android.text.InputType;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.animation.PathInterpolator;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.ArrayAdapter;
import android.widget.EditText;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.ScrollView;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;

import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

import static android.view.ViewGroup.LayoutParams.MATCH_PARENT;
import static android.view.ViewGroup.LayoutParams.WRAP_CONTENT;

/** Local setup, settings and a real editor for trying the selected system IME. */
public final class Home extends Activity implements SharedPreferences.OnSharedPreferenceChangeListener {
    private static final int INK=0xFF15203A, MUTED=0xFF606D86, BLUE=0xFF245BFF,
            PAPER=0xFFF3F5FA, LINE=0xFFE7EBF3;
    private static final PathInterpolator RELEASE=new PathInterpolator(.23f,1,.32f,1);
    private static final String SMS="smsCode", SMS_PENDING="pendingSmsGrant";
    // Persist exactly the engine's Modes bits, including the 26-key scheme
    // while handwriting or the 9-key keyboard is active.
    private static final int EN_MARKS=1, ZH_MARKS=2, WIDE=4, INLINE=16, SCHEME=3<<5,
            NO_CORRECTION=1<<7, NO_FUZZY=1<<8, NO_LEARNING=1<<9, NO_CONTEXT=1<<10,
            NO_QUICK=1<<11, NO_EMOJI=1<<12, START_ENGLISH=1<<13, TRADITIONAL=1<<14,
            NO_SENTENCES=1<<16, NO_TRENDS=1<<17, NO_ADAPTIVE=1<<18;
    private static final int IMPORT=21, EXPORT=22, WORD_LIMIT=500000;
    private static final String[] SCHEMES={"全拼","小鹤双拼","自然码双拼","五笔 86"};
    private static final String[] EXAMPLES={"nihao","nihc","nihk","wqvb"};
    private final ExecutorService files=Executors.newSingleThreadExecutor();
    private final ArrayList<Runnable> bindings=new ArrayList<>();
    private final LinearLayout[] tiles=new LinearLayout[3];
    private final TextView[] labels=new TextView[3];
    private SharedPreferences preferences;
    private InputMethodManager keyboards;
    private LinearLayout page;
    private TextView stage, action, scheme;
    private Switch sms;
    private TextView smsDetail;
    private EditText trial, words;
    private AlertDialog editor;
    private boolean enabled, current, syncing, pendingSms;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        preferences=getSharedPreferences("baizhi", MODE_PRIVATE);
        pendingSms=state!=null && state.getBoolean(SMS_PENDING,false);
        keyboards=getSystemService(InputMethodManager.class);
        Context app=getApplicationContext();
        files.execute(() -> {
            try { Bridge.prepare(app); }
            catch (IOException | RuntimeException | LinkageError e) {
                message("词库准备失败，请检查可用空间后重新打开白纸");
            }
        });
        ScrollView scroll=new ScrollView(this);
        scroll.setBackgroundColor(PAPER);
        // Keep scrolled text out of the transparent system bars.
        scroll.setClipToPadding(true);
        if (Build.VERSION.SDK_INT>=30) {
            getWindow().setDecorFitsSystemWindows(false);
            scroll.setOnApplyWindowInsetsListener((v, window) -> {
                Insets bars=window.getInsets(WindowInsets.Type.systemBars() |
                        WindowInsets.Type.displayCutout() | WindowInsets.Type.ime());
                v.setPadding(bars.left,bars.top,bars.right,bars.bottom);
                return WindowInsets.CONSUMED;
            });
        }
        page=column();
        page.setFocusableInTouchMode(true);
        page.setPadding(dp(18),dp(24),dp(18),dp(36));
        scroll.addView(page, new ScrollView.LayoutParams(MATCH_PARENT,WRAP_CONTENT));
        scroll.addOnLayoutChangeListener((v,l,t,r,b,ol,ot,or,ob) -> {
            int side=Math.max(dp(18),(r-l-dp(580))/2);
            if (page.getPaddingLeft()!=side)
                page.setPadding(side,dp(24),side,dp(36));
        });
        addHeader();
        addKeyboard();
        addOptions();
        setContentView(scroll);
        page.requestFocus();
        if (getLastNonConfigurationInstance() instanceof String)
            editWords((String)getLastNonConfigurationInstance());
    }

    @Override protected void onStart() {
        super.onStart();
        preferences.registerOnSharedPreferenceChangeListener(this);
        sync();
    }

    @Override protected void onStop() {
        preferences.unregisterOnSharedPreferenceChangeListener(this);
        super.onStop();
    }

    @Override protected void onResume() {
        super.onResume();
        refreshSetup();
        refreshSms(true);
    }

    @Override protected void onSaveInstanceState(Bundle state) {
        state.putBoolean(SMS_PENDING,pendingSms);
        super.onSaveInstanceState(state);
    }

    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused && stage!=null) {
            refreshSetup();
            refreshSms(false);
        }
    }

    @Override public Object onRetainNonConfigurationInstance() {
        // In-memory only. Never place a large personal dictionary in a saved Bundle.
        return words==null ? null : words.getText().toString();
    }

    @Override protected void onDestroy() {
        if (editor!=null) editor.dismiss();
        files.shutdown();
        super.onDestroy();
    }

    @Override public void onSharedPreferenceChanged(SharedPreferences prefs,String key) {
        if (key==null || key.equals("flags") || key.equals("layout")
                || key.equals("showLayouts") || key.equals("clipboard")) sync();
        if (key==null || SMS.equals(key)) refreshSms(false);
    }

    private void addHeader() {
        LinearLayout header=row();
        ImageView plane=new ImageView(this);
        plane.setImageResource(R.drawable.plane);
        header.addView(plane,dp(48),dp(48));
        LinearLayout brand=column();
        brand.setPadding(dp(13),0,dp(8),0);
        brand.addView(label("白纸输入法",22,INK,true));
        stage=label("",13,MUTED,false);
        brand.addView(stage);
        header.addView(brand,flex());
        action=button("启用");
        action.setOnClickListener(v -> {
            if (!enabled) {
                try { startActivity(new Intent(Settings.ACTION_INPUT_METHOD_SETTINGS)); }
                catch (ActivityNotFoundException | SecurityException e) {
                    message("请在系统设置中搜索「输入法」，手动启用白纸");
                }
            } else keyboards.showInputMethodPicker();
        });
        header.addView(action);
        page.addView(header);
    }

    private void refreshSetup() {
        ComponentName ourIme=new ComponentName(this,Keyboard.class);
        String id=Settings.Secure.getString(getContentResolver(),Settings.Secure.DEFAULT_INPUT_METHOD);
        current=id!=null && ourIme.equals(ComponentName.unflattenFromString(id));
        enabled=current;
        if (!enabled) for (InputMethodInfo info:keyboards.getEnabledInputMethodList()) {
            if (ourIme.equals(info.getComponent())) { enabled=true; break; }
        }
        stage.setText(current ? "正在使用白纸" : enabled ? "第 2 步 · 选择白纸" : "第 1 步 · 在系统中启用");
        stage.setTextColor(current ? 0xFF157557 : MUTED);
        action.setText(current ? "切换" : enabled ? "选择" : "启用");
        action.setTextColor(current ? BLUE : Color.WHITE);
        action.setBackground(ripple(current ? Color.WHITE : BLUE,16));
    }

    private void addKeyboard() {
        LinearLayout card=card("键盘布局");
        LinearLayout modes=row();
        modes.setPadding(dp(9),dp(12),dp(9),dp(8));
        String[] names={"26 键","9 键","手写"};
        ColorStateList tileColors=new ColorStateList(
                new int[][]{{android.R.attr.state_selected},{}},new int[]{BLUE,PAPER});
        for (int i=0;i<3;++i) {
            final int index=i;
            LinearLayout tile=tiles[i]=column();
            GradientDrawable fill=round(PAPER,13);
            fill.setColor(tileColors);
            tile.setBackground(new RippleDrawable(ColorStateList.valueOf(0x26245BFF),fill,round(Color.WHITE,13)));
            tile.setGravity(Gravity.CENTER);
            tile.setPadding(0,dp(12),0,dp(10));
            tile.addView(layoutIcon(i),dp(42),dp(28));
            labels[i]=label(names[i],15,INK,true);
            labels[i].setGravity(Gravity.CENTER);
            labels[i].setPadding(0,dp(5),0,0);
            tile.addView(labels[i]);
            tile.setOnTouchListener(this::tileFeedback);
            tile.setOnClickListener(v -> preferences.edit().putInt("layout",index).apply());
            tile.setFocusable(true);
            LinearLayout.LayoutParams params=flex();
            params.setMargins(dp(3),0,dp(3),0);
            modes.addView(tile,params);
        }
        card.addView(modes);
        scheme=link(card,"26 键方案",v -> chooseScheme());
        trial=new EditText(this);
        trial.setInputType(InputType.TYPE_CLASS_TEXT);
        trial.setSingleLine();
        trial.setImeOptions(EditorInfo.IME_ACTION_DONE | EditorInfo.IME_FLAG_NO_EXTRACT_UI);
        trial.setSaveEnabled(false);
        trial.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO);
        trial.setTextSize(17);
        trial.setTextColor(INK);
        trial.setHintTextColor(MUTED);
        trial.setBackground(round(PAPER,12));
        trial.setPadding(dp(14),dp(14),dp(14),dp(14));
        LinearLayout.LayoutParams params=new LinearLayout.LayoutParams(MATCH_PARENT,WRAP_CONTENT);
        params.setMargins(dp(12),0,dp(12),dp(12));
        card.addView(trial,params);
    }

    // Let normal clicks, keyboard focus and screen-reader actions pass through.
    // Only a finger press scales the tile. Release or scroll cancellation
    // retargets from the current scale without moving its neighbours.
    private boolean tileFeedback(View tile,MotionEvent event) {
        int action=event.getActionMasked();
        if (action!=MotionEvent.ACTION_DOWN && action!=MotionEvent.ACTION_UP &&
                action!=MotionEvent.ACTION_CANCEL) return false;
        if (ValueAnimator.areAnimatorsEnabled()) {
            float scale=action==MotionEvent.ACTION_DOWN ? .97f : 1;
            tile.animate().scaleX(scale).scaleY(scale).setDuration(160).setInterpolator(RELEASE).start();
        } else {
            tile.animate().cancel();
            tile.setScaleX(1);
            tile.setScaleY(1);
        }
        return false;
    }

    private void chooseScheme() {
        new AlertDialog.Builder(this).setTitle("26 键方案")
            .setSingleChoiceItems(SCHEMES,(flags()&SCHEME)>>5,(dialog,index) -> {
                preferences.edit().putInt("flags",(flags()&~SCHEME)|(index<<5))
                        .putInt("layout",0).apply();
                dialog.dismiss();
            }).setNegativeButton("取消",null).show();
    }

    private void addOptions() {
        LinearLayout extras=card("键盘与快捷输入");
        preference(extras,"键盘上显示布局切换","在工具栏切换 26 键、9 键和手写","showLayouts",false);
        preference(extras,"显示剪贴板入口","点按入口时才读取当前剪贴板","clipboard",true);
        addSmsOption(extras);
        toggle(extras,"时间与日期","sj 时间、rq 日期、xq 星期、ts 时间戳",NO_QUICK,true);
        toggle(extras,"候选中显示 Emoji","dianzan 带出 👍。全拼用 vx 搜表情，vy 搜颜文字",NO_EMOJI,true);
        toggle(extras,"本地热梗词库","随应用版本更新",NO_TRENDS,true);
        TextView enter=label("聊天时，轻点发送键发送，长按发送键换行。换行需要应用支持多行输入。",13,MUTED,false);
        enter.setPadding(dp(8),dp(12),dp(8),0);
        page.addView(enter);

        LinearLayout prediction=card("选词与联想");
        toggle(prediction,"知我 · 记住选词习惯","常选的词排在前面，记录保存在本机",NO_LEARNING,true);
        toggle(prediction,"边打边学","根据选词、个人短码与错键调整推荐",NO_ADAPTIVE,true);
        toggle(prediction,"承上 · 根据上文联想","选完「世」，再敲 jie 试试",NO_CONTEXT,true);
        toggle(prediction,"成句 · 长句联想","全拼、简拼混着打，补全后半句",NO_SENTENCES,true);
        toggle(prediction,"拾字 · 拼音纠错","试试把 shoudao 打成 shouduao",NO_CORRECTION,true);
        toggle(prediction,"模糊音","兼顾 z / zh、an / ang、n / l 等读音",NO_FUZZY,true);
        link(prediction,"个人词库",v -> loadWords()).setText("编辑与导入  ›");

        LinearLayout smart=card("智能输入");
        String[] styles={"保守 · 优先第 3 位","均衡 · 优先第 2 位","积极 · 可竞争首选"};
        int[] values={1<<24,0,1<<25};
        TextView placement=link(smart,"推荐位置",v -> {
            int selected=(flags()&(1<<24))!=0?0:(flags()&(1<<25))!=0?2:1;
            new AlertDialog.Builder(this).setTitle("推荐位置")
                .setSingleChoiceItems(styles,selected,(d,i) -> {
                    preferences.edit().putInt("flags",(flags()&~(3<<24))|values[i]).apply();
                    d.dismiss();sync();
                }).show();
        });
        bindings.add(()->placement.setText(((flags()&(1<<24))!=0?"保守":(flags()&(1<<25))!=0?"积极":"均衡")+"  ›"));
        toggle(smart,"神经网络预测","结合当前输入的上下文打分",1<<19,true);
        toggle(smart,"会意 · 话题识别","结合已上屏的文字，区分同音词和短语",1<<30,true);
        toggle(smart,"个人短码","记住你常用的短码和选字",1<<20,true);
        toggle(smart,"续篇 · 跨句预测","临时参考本输入框最近 500 个汉字，换框即清空",1<<21,true);
        toggle(smart,"连续联想","句末有建议时展示，轻点才上屏",1<<26,false);
        toggle(smart,"人名识别","全拼时点候选栏的「人名」可手动切换",1<<22,true);
        toggle(smart,"英文补全","输入 gith 可选择 GitHub",1<<23,true);
        toggle(smart,"个人错键学习",null,1<<28,true);
        toggle(smart,"中英文间加空格",null,1<<27,false);
        link(smart,"我的习惯",v->loadHabits(0,null)).setText("管理  ›");
        link(smart,"重置学习",v -> new AlertDialog.Builder(this).setTitle("重置本机学习")
            .setItems(new String[]{"仅清除自动学习","清除学习和手动规则"},(d,i) ->
                new AlertDialog.Builder(this).setTitle("确认清除？")
                    .setMessage("个人词库和输入设置会保留。此操作无法撤销。")
                    .setNegativeButton("取消",null).setPositiveButton("清除",(dialog,w)->loadHabits(i+1,null)).show()
            ).show()).setText("选择范围  ›");

        LinearLayout format=card("语言与标点");
        toggle(format,"默认使用英文",null,START_ENGLISH,false);
        toggle(format,"繁体输出",null,TRADITIONAL,false);
        toggle(format,"全角字符","例如 ＡＢＣ 和 １２３",WIDE,false);
        toggle(format,"中文状态使用中文标点",null,EN_MARKS,true);
        toggle(format,"英文状态使用中文标点",null,ZH_MARKS,false);
        toggle(format,"在编辑框显示拼音","关闭后仅在键盘候选栏显示",INLINE,false);

        LinearLayout privacy=card("关于白纸");
        link(privacy,"开源许可与数据来源",v -> licenses());
        TextView local=label("输入、手写识别和选词学习均在本机完成。",13,MUTED,false);
        local.setPadding(dp(8),dp(14),dp(8),0);
        page.addView(local);
    }

    private int flags() { return preferences.getInt("flags",0); }

    private void sync() {
        int layout=preferences.getInt("layout",0);
        if (layout<0 || layout>=tiles.length) layout=0;
        for (int i=0;i<tiles.length;++i) {
            boolean active=i==layout;
            if (tiles[i].isSelected()==active) continue;
            tiles[i].setSelected(active);
            labels[i].setTextColor(active ? Color.WHITE : INK);
            tiles[i].getChildAt(0).invalidate();
        }
        int option=(flags()&SCHEME)>>5;
        scheme.setText(SCHEMES[option]+"  ›");
        trial.setHint(layout==2 ? "点这里，手写「你好」" :
                "试打「你好」  ·  "+(layout==1 ? "64426" : EXAMPLES[option]));
        syncing=true;
        for (Runnable bind:bindings) bind.run();
        syncing=false;
    }

    private Switch option(LinearLayout card,String name,TextView caption) {
        LinearLayout line=setting(card);
        LinearLayout words=column();
        words.addView(label(name,16,INK,false));
        if (caption!=null) {
            caption.setPadding(0,dp(4),dp(8),0);
            words.addView(caption);
        }
        line.addView(words,flex());
        Switch control=new Switch(this);
        control.setContentDescription(name);
        line.addView(control);
        line.setOnClickListener(v -> control.toggle());
        return control;
    }

    private void preference(LinearLayout card,String name,String detail,String key,boolean initial) {
        Switch control=option(card,name,label(detail,13,MUTED,false));
        control.setOnCheckedChangeListener((v,checked) -> {
            if (!syncing) preferences.edit().putBoolean(key,checked).apply();
        });
        bindings.add(() -> control.setChecked(preferences.getBoolean(key,initial)));
    }

    private void toggle(LinearLayout card,String name,String detail,int bit,boolean inverted) {
        Switch control=option(card,name,detail==null ? null : label(detail,13,MUTED,false));
        control.setOnCheckedChangeListener((v,checked) -> {
            if (syncing) return;
            int value=checked!=inverted ? flags()|bit : flags()&~bit;
            preferences.edit().putInt("flags",value).apply();
        });
        bindings.add(() -> {
            int stop=bit==(1<<30) ? NO_CONTEXT|NO_ADAPTIVE|(1<<19)
                    : bit==(1<<19) ? NO_CONTEXT|NO_ADAPTIVE
                    : bit==(1<<21) ? NO_CONTEXT
                    : bit==(1<<26) ? NO_CONTEXT|(1<<21) : 0;
            boolean active=(flags()&stop)==0;
            control.setEnabled(active);
            control.setChecked(active && (((flags()&bit)!=0)!=inverted));
        });
    }

    private ComponentName codeListener() {
        return new ComponentName(this,CodeListener.class);
    }

    private boolean notificationAccess() {
        ComponentName component=codeListener();
        try {
            if (Build.VERSION.SDK_INT>=27) {
                NotificationManager manager=getSystemService(NotificationManager.class);
                return manager!=null && manager.isNotificationListenerAccessGranted(component);
            }
            // Android 8.0 lacks the public NotificationManager query.
            String list=Settings.Secure.getString(getContentResolver(),"enabled_notification_listeners");
            if (list!=null) for (String entry:list.split(":"))
                if (component.equals(ComponentName.unflattenFromString(entry))) return true;
        } catch (SecurityException ignored) { }
        return false;
    }

    private void addSmsOption(LinearLayout card) {
        smsDetail=label("需要系统通知使用权",13,MUTED,false);
        sms=option(card,"短信验证码提示",smsDetail);
        sms.setOnCheckedChangeListener((control,checked) -> {
            if (syncing) return;
            boolean granted=notificationAccess();
            if (!checked) {
                pendingSms=false;
                preferences.edit().putBoolean(SMS,false).apply();
                if (granted) new AlertDialog.Builder(this)
                        .setTitle("已关闭验证码提示")
                        .setMessage("系统仍允许白纸读取通知。你可以在系统设置中撤销白纸的通知使用权。")
                        .setPositiveButton("去撤销",(d,i) -> notificationSettings(false))
                        .setNegativeButton("完成",null).show();
                return;
            }
            if (granted) {
                preferences.edit().putBoolean(SMS,true).apply();
                return;
            }
            // Don't show a checked switch while explaining access or waiting
            // for the user. The setting only takes effect on a confirmed grant.
            control.setChecked(false);
            control.jumpDrawablesToCurrentState();
            new AlertDialog.Builder(this).setTitle("允许白纸读取通知？")
                    .setMessage("开启提示需要系统的「通知使用权」。这项权限允许应用读取通知内容。"
                            +"白纸只处理系统默认短信应用发来的验证码通知。\n\n"
                            +"验证码仅在本机内存中保留，5 分钟内有效，不写入文件。部分系统会隐藏验证码，授权后也可能没有提示。")
                    .setPositiveButton("去系统授权",(d,i) -> notificationSettings(true))
                    .setNegativeButton("取消",null).show();
        });
    }

    private void refreshSms(boolean resumed) {
        boolean granted=notificationAccess();
        boolean saved=preferences.getBoolean(SMS,false);
        // Permission alone does not opt the user in. Only a request started
        // from this switch may enable the preference on return from Settings.
        boolean active=granted && (saved || (resumed && pendingSms));
        if (resumed) pendingSms=false;
        if (active!=saved) preferences.edit().putBoolean(SMS,active).apply();
        syncing=true;
        sms.setChecked(active);
        syncing=false;
        smsDetail.setText(active ? "仅提示默认短信应用的验证码，5 分钟内有效，系统可能隐藏"
                : granted ? "提示已关闭，系统仍授予通知使用权" : "需授权，只识别默认短信应用的通知");
    }

    private void notificationSettings(boolean request) {
        pendingSms=request;
        if (Build.VERSION.SDK_INT>=30) {
            Intent details=new Intent(Settings.ACTION_NOTIFICATION_LISTENER_DETAIL_SETTINGS)
                    .putExtra(Settings.EXTRA_NOTIFICATION_LISTENER_COMPONENT_NAME,codeListener().flattenToString());
            try { startActivity(details); return; }
            catch (ActivityNotFoundException | SecurityException ignored) { }
        }
        try { startActivity(new Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS)); }
        catch (ActivityNotFoundException | SecurityException e) {
            pendingSms=false;
            message("请打开系统设置，搜索「通知使用权」并选择白纸输入法");
        }
    }

    private void loadHabits(int action,String row) {
        files.execute(()->{
            try {
                String[] rows=Bridge.preferences(getApplicationContext(),action,row);
                if(rows==null) {message("无法打开学习文件");return;}
                if(action==1 || action==2) {message("已重置学习");return;}
                if(rows.length==0) {message("暂时没有保存的习惯");return;}
                ui(()->new AlertDialog.Builder(this).setTitle("我的习惯 · 点击管理")
                    .setItems(rows,(d,i)->new AlertDialog.Builder(this).setTitle("移除这条规则？")
                        .setMessage(rows[i]).setNegativeButton("取消",null)
                        .setPositiveButton("移除",(dialog,w)->loadHabits(3,rows[i])).show())
                    .setNegativeButton("关闭",null).show());
            } catch (RuntimeException | LinkageError e) {message("管理学习记录失败");}
        });
    }

    private void loadWords() {
        files.execute(() -> {
            try {
                String text=Bridge.words(getApplicationContext());
                if (text==null) throw new IOException();
                ui(() -> { if (editor==null) editWords(text); });
            } catch (IOException | RuntimeException | LinkageError e) { message("个人词库读取失败"); }
        });
    }

    private void editWords(String source) {
        LinearLayout body=column();
        body.setPadding(dp(20),dp(10),dp(20),0);
        TextView help=label("每行一条，编码和短语用空格隔开。用半角单引号标出音节，保存后可混用全拼与首字母。",14,MUTED,false);
        body.addView(help);
        LinearLayout transfer=row();
        TextView read=button("导入文本");
        TextView write=button("导出文本");
        read.setOnClickListener(v -> document(IMPORT));
        write.setOnClickListener(v -> document(EXPORT));
        transfer.addView(read,flex());
        transfer.addView(write,flex());
        body.addView(transfer);
        final EditText input=words=new EditText(this);
        input.setMinLines(3);
        input.setMaxLines(9);
        input.setGravity(Gravity.TOP | Gravity.START);
        input.setTextSize(16);
        input.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE |
                InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        input.setImeOptions(EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING);
        input.setSaveEnabled(false);
        input.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO);
        input.setBackground(round(PAPER,12));
        input.setPadding(dp(12),dp(10),dp(12),dp(10));
        input.setHint("bai'zhi'shu'ru'fa 白纸输入法\nwdz 我的地址");
        input.setText(source);
        body.addView(input);
        AlertDialog dialog=editor=new AlertDialog.Builder(this).setTitle("个人词库")
                .setView(body).setPositiveButton("保存",null).setNegativeButton("取消",null).create();
        dialog.setOnDismissListener(d -> { if (editor==d) { words=null; editor=null; } });
        dialog.show();
        dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
            String draft=input.getText().toString();
            if (draft.length()>WORD_LIMIT) { message("最多可保存 50 万字符"); return; }
            v.setEnabled(false);
            files.execute(() -> {
                String error;
                try { error=Bridge.saveWords(getApplicationContext(),draft); }
                catch (RuntimeException | LinkageError e) { error=null; }
                final String result=error;
                ui(() -> {
                    if (editor!=dialog) return;
                    v.setEnabled(true);
                    if (result==null) message("未能写入词库");
                    else if (!result.isEmpty()) input.setError(result);
                    else {
                        if (draft.contentEquals(input.getText())) dialog.dismiss();
                        message("个人词库已保存");
                    }
                });
            });
        });
    }

    private void document(int request) {
        Intent intent=new Intent(request==IMPORT ? Intent.ACTION_OPEN_DOCUMENT : Intent.ACTION_CREATE_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE).setType(request==IMPORT ? "*/*" : "text/plain");
        if (request==EXPORT) intent.putExtra(Intent.EXTRA_TITLE,"BaiZhi-phrases.txt");
        try { startActivityForResult(intent,request); }
        catch (ActivityNotFoundException | SecurityException e) { message("无法打开系统文件选择器"); }
    }

    @Override protected void onActivityResult(int request,int result,Intent data) {
        super.onActivityResult(request,result,data);
        if (result!=RESULT_OK || data==null || data.getData()==null ||
                (request!=IMPORT && request!=EXPORT)) return;
        if (words==null) { message("请重新打开个人词库"); return; }
        final EditText target=words;
        Uri uri=data.getData();
        String draft=target.getText().toString();
        files.execute(() -> {
            try {
                if (request==IMPORT) {
                    String incoming=readText(getContentResolver().openInputStream(uri),WORD_LIMIT);
                    ui(() -> {
                        if (target!=words) return;
                        String now=target.getText().toString();
                        String next=now+(now.isEmpty() || now.endsWith("\n") ? "" : "\n")+incoming;
                        if (next.length()>WORD_LIMIT) { message("合并后超过 50 万字符"); return; }
                        target.setText(next);
                        message("已追加到草稿，点「保存」后生效");
                    });
                } else {
                    try (OutputStream stream=getContentResolver().openOutputStream(uri,"wt")) {
                        if (stream==null) throw new IOException();
                        stream.write(draft.getBytes(StandardCharsets.UTF_8));
                    }
                    message("已导出个人词库");
                }
            } catch (IOException | RuntimeException e) {
                message(request==IMPORT ? "请选择 50 万字符以内的 UTF-8 文本" : "导出失败，请检查保存位置");
            }
        });
    }

    private static String readText(InputStream stream,int limit) throws IOException {
        if (stream==null) throw new IOException();
        try (InputStreamReader reader=new InputStreamReader(stream,StandardCharsets.UTF_8.newDecoder())) {
            StringBuilder text=new StringBuilder();
            char[] buffer=new char[4096];
            int n;
            while ((n=reader.read(buffer))!=-1) {
                if (text.length()+n>limit) throw new IOException();
                text.append(buffer,0,n);
            }
            if (text.length()>0 && text.charAt(0)=='\ufeff') text.deleteCharAt(0);
            return text.toString();
        }
    }

    private void licenses() {
        String[] titles={"白纸输入法 · MIT","安卓版本声明","数据与第三方声明",
                "Tatoeba 普通话例句","中文语料与 Apache 许可","普通话转写与问答",
                "中文多轮对话","商品咨询对话","中文指令与问答",
                "雾凇拼音","五笔词库",
                "Unicode · Emoji 与繁简转换","手写数据说明","文鼎公众授权书","Arphic Public License",
                "LLVM","Android NDK"};
        String[] assets={"LICENSE.txt","NOTICE-android.md","NOTICE.md",
                "NOTICE.tatoeba.txt","NOTICE-corpora.txt","NOTICE-extension.txt",
                "NOTICE-chat.txt","NOTICE-commerce.txt","NOTICE-instruct.txt",
                "LICENSE.rime-ice.txt","LICENSE.wubi.txt",
                "LICENSE.unicode.txt","NOTICE-ink.txt","ARPHICPL-zh-CN.txt","ARPHICPL.TXT",
                "LICENSE.llvm.txt","NOTICE-ndk.txt"};
        new AlertDialog.Builder(this).setTitle("开源许可与数据来源")
            .setItems(titles,(dialog,index) -> files.execute(() -> {
                try {
                    String text=readText(getAssets().open(assets[index]),1024*1024);
                    String[] paragraphs=text.split("(?:\\r?\\n){2,}");
                    ui(() -> showLicense(titles[index],paragraphs));
                } catch (IOException e) { message("无法读取本地许可"); }
            })).setNegativeButton("关闭",null).show();
    }

    private void showLicense(String title,String[] paragraphs) {
        // NDK attribution alone exceeds half a million characters. Only lay
        // out visible paragraphs, with no truncation or network navigation.
        ListView list=new ListView(this);
        list.setDivider(null);
        list.setPadding(dp(22),dp(8),dp(22),dp(8));
        list.setAdapter(new ArrayAdapter<String>(this,0,paragraphs) {
            @Override public boolean areAllItemsEnabled() { return false; }
            @Override public boolean isEnabled(int position) { return false; }
            @Override public View getView(int position,View recycled,ViewGroup parent) {
                TextView item=recycled==null ? label("",14,INK,false) : (TextView)recycled;
                item.setPadding(0,dp(6),0,dp(6));
                item.setText(getItem(position));
                return item;
            }
        });
        new AlertDialog.Builder(this).setTitle(title).setView(list)
                .setPositiveButton("关闭",null).show();
    }

    private void ui(Runnable task) {
        runOnUiThread(() -> { if (!isFinishing() && !isDestroyed()) task.run(); });
    }
    private void message(String text) {
        ui(() -> Toast.makeText(this,text,Toast.LENGTH_SHORT).show());
    }
    private int dp(int value) {
        return Math.round(getResources().getDisplayMetrics().density*value);
    }
    private LinearLayout column() {
        LinearLayout layout=new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        return layout;
    }
    private LinearLayout row() {
        LinearLayout layout=new LinearLayout(this);
        layout.setOrientation(LinearLayout.HORIZONTAL);
        layout.setGravity(Gravity.CENTER_VERTICAL);
        return layout;
    }
    private LinearLayout.LayoutParams flex() {
        return new LinearLayout.LayoutParams(0,WRAP_CONTENT,1f);
    }
    private GradientDrawable round(int color,int radius) {
        GradientDrawable bg=new GradientDrawable();
        bg.setColor(color);
        bg.setCornerRadius(dp(radius));
        return bg;
    }
    private RippleDrawable ripple(int color,int radius) {
        return new RippleDrawable(ColorStateList.valueOf(0x29245BFF),round(color,radius),round(Color.WHITE,radius));
    }
    private TextView label(String text,int size,int color,boolean strong) {
        TextView item=new TextView(this);
        item.setText(text);
        item.setTextColor(color);
        item.setTextSize(size);
        item.setIncludeFontPadding(false);
        if (strong) item.setTypeface(Typeface.DEFAULT_BOLD);
        return item;
    }
    private TextView button(String name) {
        TextView item=label(name,15,BLUE,true);
        item.setGravity(Gravity.CENTER);
        item.setPadding(dp(19),0,dp(19),0);
        item.setMinHeight(dp(48));
        item.setBackground(ripple(Color.TRANSPARENT,14));
        item.setFocusable(true);
        return item;
    }
    private LinearLayout card(String title) {
        TextView section=label(title,14,MUTED,true);
        section.setPadding(dp(6),dp(24),0,dp(9));
        if (Build.VERSION.SDK_INT>=28) section.setAccessibilityHeading(true);
        page.addView(section);
        LinearLayout body=column();
        body.setBackground(round(Color.WHITE,19));
        body.setClipToOutline(true);
        page.addView(body);
        return body;
    }
    private LinearLayout setting(LinearLayout card) {
        if (card.getChildCount()>0) {
            View rule=new View(this);
            rule.setBackgroundColor(LINE);
            LinearLayout.LayoutParams params=new LinearLayout.LayoutParams(MATCH_PARENT,1);
            params.leftMargin=dp(16);
            card.addView(rule,params);
        }
        LinearLayout line=row();
        line.setPadding(dp(16),dp(13),dp(16),dp(13));
        line.setMinimumHeight(dp(52));
        line.setBackground(ripple(Color.TRANSPARENT,0));
        line.setFocusable(true);
        card.addView(line);
        return line;
    }
    private TextView link(LinearLayout card,String title,View.OnClickListener click) {
        LinearLayout line=setting(card);
        line.addView(label(title,16,INK,false),flex());
        TextView value=label("›",16,BLUE,false);
        line.addView(value);
        line.setOnClickListener(click);
        return value;
    }

    // Vector previews stay sharp at every screen density.
    private View layoutIcon(int index) {
        return new View(this) {
            final Paint brush=new Paint(Paint.ANTI_ALIAS_FLAG);
            final Path stroke=new Path();
            @Override protected void onDraw(Canvas canvas) {
                canvas.save();
                canvas.scale(getWidth()/42f,getHeight()/28f);
                brush.setColor(tiles[index].isSelected() ? Color.WHITE : MUTED);
                if (index==2) {
                    brush.setStyle(Paint.Style.STROKE);
                    brush.setStrokeWidth(2.5f);
                    brush.setStrokeCap(Paint.Cap.ROUND);
                    stroke.reset();
                    stroke.moveTo(5,22);
                    stroke.cubicTo(30,-1,28,-3,18,15);
                    stroke.cubicTo(8,33,32,4,28,18);
                    stroke.quadTo(26,24,37,19);
                    canvas.drawPath(stroke,brush);
                } else {
                    int cols=index==0 ? 6 : 3;
                    float pitch=index==0 ? 7f : 10f;
                    for (int y=0;y<3;y++) {
                        int count=index==0 ? cols-y : cols;
                        for (int x=0;x<count;x++) {
                            float left=21f+(x-count*.5f)*pitch+1f;
                            canvas.drawRoundRect(left,2+y*9,left+pitch-2,8+y*9,1.4f,1.4f,brush);
                        }
                    }
                }
                canvas.restore();
            }
        };
    }
}
