package im.baizhi;

import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** A small, context-bound matcher shared by the clipboard and SMS suggestions. */
final class CodeParser {
    private CodeParser() {}
    static final int LIMIT = 1024;

    // Require an explicit verification label right next to the number. In
    // particular, "code", "密码", a date and an isolated number do not suffice.
    private static final String LABEL =
        "(?:验证码|驗證碼|校验码|校驗碼|认证码|認證碼|动态码|動態碼|动态口令|動態口令|"
        + "安全码|安全碼|登录码|登入碼|一次性(?:密码|密碼|口令)|"
        + "(?<![a-z0-9])(?:otp(?: code)?|one[ -]?time[ -]?(?:password|passcode|code)|"
        + "(?:verification|security|authentication|login|sign[ -]?in|2fa|two[ -]factor) (?:pass)?code)(?![a-z]))";
    private static final String GAP = "[\\s:,\"'“‘「【】()\\[\\]]{0,8}";
    private static final String NUMBER =
        "(?<![a-z0-9])(?<![0-9][- ./+:])([0-9]{3}[ -][0-9]{3}|[0-9]{4}[ -][0-9]{4}|[0-9]{4,8})"
        + "(?![a-z0-9]|[- ./+:][0-9]|\\s{0,3}(?:年|月|日|元|秒|分钟|分鐘|小时|小時|天|minutes?\\b|seconds?\\b))";
    private static final Pattern[] PATTERNS = {
        Pattern.compile(LABEL + GAP + "(?:(?:是|为|為|is)" + GAP + ")?(?:G-)?" + NUMBER,
            Pattern.CASE_INSENSITIVE),
        Pattern.compile(NUMBER + "\\s{0,5}(?:(?:是|为|為|作为|作為)(?:(?:您|你)的?)?(?:本次)?"
            + "(?:登录|登入|注册|註冊|短信|手机|手機)?的?|is (?:your )?(?:[a-z][a-z0-9]{0,23} )?)"
            + LABEL, Pattern.CASE_INSENSITIVE)
    };

    static String extract(String text) {
        if (text == null || text.length() < 4 || text.length() > LIMIT) return "";
        // Normalize full-width digits and punctuation without touching Han text.
        StringBuilder normalized = null;
        for (int i = 0; i < text.length(); i++) {
            char c = text.charAt(i);
            char replacement;
            if (c >= '\uff01' && c <= '\uff5e') replacement = (char)(c - 0xfee0);
            else if (c == '\u3000' || c == '\u00a0' || c == '\u202f') replacement = ' ';
            else if (c == '\u2010' || c == '\u2011') replacement = '-';
            else continue;
            if (normalized == null) normalized = new StringBuilder(text);
            normalized.setCharAt(i, replacement);
        }
        CharSequence source = normalized == null ? text : normalized;
        String result = "";
        for (Pattern pattern : PATTERNS) {
            Matcher m = pattern.matcher(source);
            while (m.find()) {
                String candidate = m.group(1).replace(" ", "").replace("-", "");
                if (!result.isEmpty() && !candidate.equals(result)) return "";
                result = candidate;
            }
        }
        return result;
    }
}
