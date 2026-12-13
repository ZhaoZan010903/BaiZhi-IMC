package im.baizhi;

import java.util.Arrays;

/** Run on the host JVM with no clipboard or Android device attached. */
public final class ClipShelfTest {
    private static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        ClipShelf.Session clips = new ClipShelf.Session();
        clips.show(null, false);
        check(!clips.canSave() && clips.current == null, "empty clipboard");
        clips.show("日程\n周一上午十点", false);
        check(clips.canSave() && clips.history.isEmpty(), "reading must never save");
        clips.retain();
        clips.retain();
        check(!clips.canSave() && clips.history.size() == 1, "deduplicate");
        clips.dismiss();
        check(clips.current == null && clips.history.size() == 1, "dismiss leaves only explicit history");
        clips.show("日程\n周一上午十点", true);
        check(clips.masked && clips.history.isEmpty(), "forget an item newly flagged sensitive");
        clips.retain();
        check(clips.history.isEmpty(), "system flagged clip retained");

        String[] hidden = {
            "123456", "１２３ ４５６", "验证码为 582914", "2879 is your verification code",
            "安全码：２３４５", "Your login code is 8912", "1234-5678-9876-5432",
            "账号 1234\u200b1234\u200b1234\u200b1234", "卡 ６２１７　７７７７　８８８８　９９９９",
            "交易 1234.1234.1234.1234 已确认", "身份证 123", "Password: A9!b", "Bearer token",
            "私钥内容", new String(new char[16385]).replace('\0', 'a')
        };
        for (String item : hidden) {
            clips.show(item, false);
            check(clips.masked && !clips.canSave(), "unmasked private clip");
            check(item.equals(clips.current), "paste must preserve the exact original");
            clips.retain();
            check(clips.history.isEmpty(), "private clip retained");
            clips.dismiss();
            check(clips.current == null && !clips.masked, "snapshot survived dismiss");
        }
        for (String line : new String[]{"第一条", "第二条", "第三条", "第四条", "明天 9:30", "最后一条"}) {
            clips.show(line, false);
            clips.retain();
            clips.dismiss();
        }
        check(clips.history.equals(Arrays.asList("最后一条", "明天 9:30", "第四条", "第三条", "第二条")),
                "keep five newest explicitly retained items");
        clips.history.remove(2);
        clips.show("第四条", false);
        check(clips.canSave(), "deleted text should be retainable again");
        clips.history.clear();
        check("第四条".equals(clips.current), "clearing saved items must preserve current snapshot");
        System.out.println("PASS clipboard: opt-in, masking, deduplication, eviction and dismissal");
    }
}
