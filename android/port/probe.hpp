// Included by the Android build of tests/engine.cpp. Executed in an isolated
// writable directory containing baizhi.lex, wubi.lex and t9.lex, never an app profile.
int main() {
    Session s;
    const std::u16string lex=u"baizhi.lex";
    if (!s.open(lex,u":disabled:")) return 3;
    check(hant::convert(u"头发发展中国😀") == u"頭髮發展中國😀","CLDR longest match");
    check(hant::convert(u"两只周一丰度一出戏")==u"兩隻週一丰度一齣戲","CLDR contextual rules");
    check(s.replaceSpelling("nihao") && s.click(0)==u"你好","nine-key replacement");
    check(s.replaceSpelling("shengri") && s.click(0)==u"生日" &&
          s.replaceSpelling("k") && std::count(s.view().items.begin(),s.view().items.end(),u"快乐"),
          "replacement preserves context");
    check(!s.replaceSpelling("12") && !s.replaceSpelling(std::string(97,'z')) &&
          s.view().preedit==u"k" && s.replaceSpelling("") && !s.composing(),"replacement bounds");
    s.reset();
    test(s,lex);
    return failures ? 1 : 0;
}
