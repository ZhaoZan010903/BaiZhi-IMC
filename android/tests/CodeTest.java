package im.baizhi;

/** Synthetic messages only. Runs on the host JVM without Android or an SMS provider. */
public final class CodeTest {
    private static int checks;

    private static void expect(String expected, String sample) {
        checks++;
        String result = CodeParser.extract(sample);
        if (!expected.equals(result)) throw new AssertionError("Code parser sample " + checks + " failed");
    }

    public static void main(String[] args) {
        expect("083521", "【白纸】登录验证码为 083521，五分钟内有效。请勿转发。");
        expect("0031", "验证码：0031。有效期 120 秒。");
        expect("87654321", "本次操作的动态口令是：87654321。");
        expect("543210", "【测试】验证码：５４３２１０，２分钟有效。");
        expect("135790", "簡訊驗證碼為「135790」，請勿洩露。");
        expect("345678", "【验证码】345678，请勿泄露。");
        expect("098765", "00881234 是订单号，验证码 098765，限时五分钟。");
        expect("023456", "您的手机尾号 5555，动态码【023456】，请确认。");
        expect("678901", "678901 是您的登录验证码。");
        expect("000000", "000000为您本次登录的验证码");
        expect("9865", "一次性密码 9865");
        expect("377221", "Your verification code is: 377221. It expires in 5 minutes.");
        expect("999111", "G-999111 is your Google verification code.");
        expect("046281", "Google verification code: G-046281");
        expect("111456", "your OTP is 111-456, valid for 10 minutes");
        expect("808703", "Use one-time passcode 808 703 to sign in.");
        expect("581702", "Your sign-in code is 581\u202f702.");
        expect("04251234", "Your one time password: 0425 1234.");
        expect("456012", "456012 is your OTP");
        expect("123456", "Verification code:\n123456\nDo not share it.");
        expect("29212", "Security code 29212");
        expect("070123", "验证码 070123，请输入验证码 070123。");

        for (String invalid : new String[] {
                null, "", "123456", "新的短信", "验证码已隐藏", "验证码：••••••", "OTP: ******",
                "收货码：1234", "取件码 517890", "快递单号：688900", "订单号 123456，验证码稍后发送。",
                "订单号：00881234，请勿告知他人验证码。", "密码是 123456", "客服电话 12345",
                "Your order code is 123456.", "Payment code: 274602", "Discount code 12568",
                "Your postal code: 12345", "verification code is valid for 1200 seconds",
                "OTP: 123", "OTP: 987654321", "校验码：13300001234", "验证码为0x1234",
                "验证码：1234AB", "验证码 1234.90 元", "验证码 2026-12-13", "验证码：2026年",
                "验证码：1234秒", "验证码 336-482-7055", "验证码：1234 56789", "验证码：12345-6789",
                "验证码 012345，验证码 543210", "OTP: 4567. 9330 is your login code.",
                "https://example.com/?otp=298402", "NOTP: 123456", "verification codebook 9090",
                "请勿向他人透露验证码，订单金额为 2300 元。", "短信验证码请查收，尾号 1234"
        }) expect("", invalid);
        expect("", "验证码：123456" + new String(new char[CodeParser.LIMIT]));
        System.out.println("PASS " + checks + " synthetic code parser cases");
    }
}
