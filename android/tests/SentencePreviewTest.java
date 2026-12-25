package im.baizhi;

import java.util.Arrays;

public final class SentencePreviewTest {
    private static int checks;
    private static void check(boolean ok){
        checks++;
        if(!ok) throw new AssertionError("Sentence preview check "+checks+" failed");
    }
    private static void verify(String[] words,int columns){
        String[] before=words.clone();
        SentencePreview[] rows=SentencePreview.make(words,columns);
        check(rows!=null && rows.length==words.length);
        check(Arrays.equals(before,words));
        for(int i=0;i<rows.length;i++){
            SentencePreview row=rows[i];
            check(row!=null && row.first>=0 && row.first<words[i].length());
            check(row.begin>=0 && row.end<=row.text.length() && row.begin<=row.end);
            if(i>0) check(row.begin<row.end);
            for(int k=0;k<i;k++) check(!row.text.equals(rows[k].text));
        }
    }
    public static void main(String[] args){
        check(SentencePreview.make(new String[]{"你好","您好"},5)==null);
        check(SentencePreview.make(new String[]{"中英混输Github"},5)==null);
        check(SentencePreview.make(new String[]{"中文和🙂及其他表情"},5)==null);
        check(SentencePreview.make(new String[]{"明天上午我们一起开会"},12)==null);
        String prefix="麻烦你把今天下午开会讨论的内容整理成一份会议";
        String[] ends={prefix+"纪要",prefix+"既要",prefix+"记要",prefix+"基要",prefix+"集要"};
        String[] middle={prefix+"纪要发给我",prefix+"摘要发给我",prefix+"纪要发给他",prefix+"纪要再发给我",prefix+"纪要给我"};
        char[] repeated=new char[192];
        Arrays.fill(repeated,'人');
        String base=new String(repeated);
        String[] positions={base,base,base,base,base};
        for(int i=1;i<positions.length;i++) {
            int pos=i*37;
            positions[i]=base.substring(0,pos)+"仁"+base.substring(pos+1);
        }
        for(int columns=4;columns<=11;columns++){
            verify(ends,columns);
            verify(middle,columns);
            verify(positions,columns);
            for(int i=0;i<192;i++){
                String change=base.substring(0,i)+"仁"+base.substring(i+1);
                SentencePreview row=SentencePreview.make(new String[]{base,change},columns)[1];
                check(row.text.length()<=columns);
                check("仁".equals(row.text.substring(row.begin,row.end)));
            }
        }
        SentencePreview[] mixed=SentencePreview.make(new String[]{base,"符号🙂","GitHub","项目"},6);
        check(mixed[1]==null && mixed[2]==null && mixed[3].text.equals("项目"));
        System.out.println("PASS "+checks+" sentence preview checks");
    }
}
