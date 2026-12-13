package im.baizhi;

import android.content.Context;
import android.content.res.Configuration;
import android.graphics.*;
import android.graphics.drawable.*;
import android.text.TextUtils;
import android.view.*;
import android.widget.*;
import static android.view.ViewGroup.LayoutParams.*;

/** Shared geometry for the key grid and toolbar. The gap around a key is tappable. */
final class KeyViews {
    final Context context;
    final int paper, key, ink, muted, function, blue, accent, press, row, header;
    final boolean compact;
    static final int SHIFT=1, ERASE=2, FACE=3, GLOBE=4, HIDE=5, LEFT=6, RIGHT=7, CANCEL=8, CLIP=9;

    KeyViews(Context c) {
        context=c;
        Configuration cfg=c.getResources().getConfiguration();
        boolean dark=(cfg.uiMode & Configuration.UI_MODE_NIGHT_MASK)==Configuration.UI_MODE_NIGHT_YES;
        compact=cfg.orientation==Configuration.ORIENTATION_LANDSCAPE || cfg.screenHeightDp<490;
        paper=dark?0xff1a1e27:0xffe9edf4;
        key=dark?0xff373e4b:0xffffffff;
        ink=dark?0xfff4f7ff:0xff17223a;
        muted=dark?0xffbcc7dc:0xff54627b;
        function=dark?0xff29303e:0xffd4dce9;
        blue=dark?0xff8eb2ff:0xff245bff;
        accent=dark?0xff355fdd:0xff245bff;
        press=dark?0xff506286:0xffb9cbf7;
        row=dp(compact?39:Math.max(49,Math.min(60,cfg.screenHeightDp/13)));
        header=dp(compact?46:54);
    }
    int dp(float n){return Math.round(context.getResources().getDisplayMetrics().density*n);}
    LinearLayout line(boolean vertical) {
        LinearLayout l=new LinearLayout(context);
        l.setOrientation(vertical?LinearLayout.VERTICAL:LinearLayout.HORIZONTAL);
        l.setGravity(Gravity.CENTER);
        l.setLayoutDirection(View.LAYOUT_DIRECTION_LTR);
        return l;
    }
    void add(LinearLayout parent,View child,float weight) {
        parent.addView(child,new LinearLayout.LayoutParams(0,MATCH_PARENT,weight));
    }
    TextView label(CharSequence text,int size,int color) {
        TextView v=new TextView(context);
        v.setText(text);
        v.setTextSize(android.util.TypedValue.COMPLEX_UNIT_DIP,size);
        v.setTextColor(color);
        v.setGravity(Gravity.CENTER);
        v.setSingleLine(true);
        v.setIncludeFontPadding(false);
        v.setEllipsize(TextUtils.TruncateAt.END);
        v.setLayoutDirection(View.LAYOUT_DIRECTION_LTR);
        v.setTextDirection(View.TEXT_DIRECTION_LTR);
        return v;
    }
    private Drawable rounded(int color,int x,int y,int radius) {
        GradientDrawable d=new GradientDrawable();
        d.setColor(color);
        d.setCornerRadius(dp(radius));
        return new InsetDrawable(d,dp(x),dp(y),dp(x),dp(y));
    }
    void touch(View v,int color,int x,int y,int radius,Runnable fn) {
        StateListDrawable d=new StateListDrawable();
        d.addState(new int[]{android.R.attr.state_pressed},rounded(press,x,y,radius));
        d.addState(new int[0],rounded(color,x,y,radius));
        v.setBackground(d);
        v.setOnClickListener(k->fn.run());
        v.setFocusable(true);
        v.setSoundEffectsEnabled(false);
    }
    TextView button(LinearLayout parent,CharSequence s,float weight,int size,int fg,int bg,Runnable fn) {
        TextView v=label(s,size,fg);
        touch(v,bg,3,compact?2:3,8,fn);
        add(parent,v,weight);
        return v;
    }
    View icon(int kind,String description,int fg,int bg,Runnable fn) {
        View v=new View(context) {
            final Paint p=new Paint(Paint.ANTI_ALIAS_FLAG);
            final Path path=new Path();
            @Override protected void onDraw(Canvas c) {
                super.onDraw(c);
                float f=Math.min(dp(23),Math.min(getHeight(),getWidth())*.78f)/24f;
                c.save();
                c.translate(getWidth()/2f-12*f,getHeight()/2f-12*f);
                c.scale(f,f);
                p.setColor(kind==SHIFT && isSelected()?Color.WHITE:fg);
                p.setStrokeCap(Paint.Cap.ROUND);
                p.setStrokeJoin(Paint.Join.ROUND);
                p.setStyle(Paint.Style.STROKE);
                p.setStrokeWidth(1.7f);
                path.rewind();
                switch(kind) {
                    case SHIFT:
                        path.moveTo(12,2); path.lineTo(22,13); path.lineTo(16.5f,13);
                        path.lineTo(16.5f,21); path.lineTo(7.5f,21); path.lineTo(7.5f,13);
                        path.lineTo(2,13); path.close(); break;
                    case ERASE:
                        path.moveTo(1,12); path.lineTo(8,4); path.lineTo(21,4); path.quadTo(23,4,23,6);
                        path.lineTo(23,18); path.quadTo(23,20,21,20); path.lineTo(8,20); path.close();
                        c.drawLine(11,9,17,15,p); c.drawLine(11,15,17,9,p); break;
                    case FACE:
                        c.drawCircle(12,12,10,p);
                        c.drawArc(7,7,17,17,25,130,false,p);
                        p.setStrokeWidth(2.6f);
                        c.drawPoint(8.5f,9,p); c.drawPoint(15.5f,9,p); break;
                    case GLOBE:
                        c.drawCircle(12,12,10,p); c.drawOval(7.5f,2,16.5f,22,p);
                        c.drawLine(2,12,22,12,p); break;
                    case HIDE:
                        path.moveTo(5,9); path.lineTo(12,16); path.lineTo(19,9); break;
                    case LEFT: case RIGHT:
                        int dx=kind==LEFT?3:-3;
                        path.moveTo(12+dx,6); path.lineTo(12-dx,12); path.lineTo(12+dx,18); break;
                    case CANCEL:
                        c.drawLine(7,7,17,17,p); c.drawLine(7,17,17,7,p); break;
                    case CLIP:
                        path.moveTo(8,4); path.lineTo(6,4); path.quadTo(4,4,4,6); path.lineTo(4,20);
                        path.quadTo(4,22,6,22); path.lineTo(18,22); path.quadTo(20,22,20,20);
                        path.lineTo(20,6); path.quadTo(20,4,18,4); path.lineTo(16,4);
                        c.drawRoundRect(8,2,16,6,1.6f,1.6f,p);
                        c.drawLine(8,11,16,11,p); c.drawLine(8,15,13,15,p); break;
                }
                c.drawPath(path,p);
                c.restore();
            }
        };
        v.setContentDescription(description);
        touch(v,bg,3,compact?2:3,8,fn);
        return v;
    }
}
