package im.baizhi;

/** A display-only window into a long Chinese candidate. The original string
 * and the engine's slot are also used for accessibility and every action. */
final class SentencePreview {
    final String text;
    final int first, begin, end;

    private SentencePreview(String text,int first,int begin,int end){
        this.text=text;
        this.first=first;
        this.begin=begin;
        this.end=end;
    }

    // Do not cut through surrogate pairs, emoji sequences or Latin words.
    private static boolean han(String s){
        if(s.isEmpty()) return false;
        for(int i=0;i<s.length();i++) if(s.charAt(i)<'\u4e00' || s.charAt(i)>'\u9fff') return false;
        return true;
    }

    private static int anchor(String[] words,int slot,int start,int stop){
        int focus=start,fewest=words.length+1;
        for(int at=start;at<stop;at++){
            int same=0;
            for(String w:words)
                if(at<w.length() && w.charAt(at)==words[slot].charAt(at)) same++;
            if(same<fewest){fewest=same;focus=at;}
        }
        return focus;
    }

    // Reserve at least two characters of context where the screen permits.
    // Nearby changes share one aligned window. If they are far apart, each
    // option shows its most distinctive character, never the common prefix.
    static SentencePreview[] make(String[] words,int columns){
        if(words.length==0 || words[0].length()<9 || !han(words[0])) return null;
        columns=Math.max(4,columns);
        final String base=words[0];
        if(base.length()<=columns) return null;
        int[] start=new int[words.length],stop=new int[words.length];
        int from=base.length(),to=0;
        for(int i=1;i<words.length;i++){
            String word=words[i];
            if(!han(word) || word.length()*2<base.length() || word.equals(base)) continue;
            int a=0,b=word.length(),c=base.length();
            while(a<b && a<c && word.charAt(a)==base.charAt(a)) a++;
            while(b>a && c>a && word.charAt(b-1)==base.charAt(c-1)){b--;c--;}
            start[i]=Math.min(a,word.length()-1);
            stop[i]=Math.max(b,start[i]+1);
            from=Math.min(from,start[i]);
            to=Math.max(to,stop[i]);
        }
        SentencePreview[] result=new SentencePreview[words.length];
        for(int i=0;i<words.length;i++){
            String word=words[i];
            if(!han(word)) continue;
            int n=word.length(),focus=n,body=columns-2;
            if(to>from && to-from<=body) focus=(from+to)/2;
            else if(stop[i]>0) focus=stop[i]-start[i]<=body ? (start[i]+stop[i])/2 :
                    anchor(words,i,start[i],stop[i]);
            int first=Math.max(0,Math.min(focus-body/2,n-body));
            int last=Math.min(n,first+body);
            if(first==0) last=Math.min(n,columns-1);
            if(last==n) first=Math.max(0,n-columns+1);
            if(n<=columns){first=0;last=n;}
            String text=(first==0?"":"…")+word.substring(first,last)+(last==n?"":"…");
            int offset=first-(first==0?0:1);
            int begin=Math.max(first,start[i]),end=Math.min(last,stop[i]);
            result[i]=new SentencePreview(text,first,begin<end?begin-offset:0,begin<end?end-offset:0);
        }
        // Two repeated phrases can have identical local text. Distinguish
        // those options by their one-based position in the sentence.
        for(int i=result.length-1;i>0;i--){
            SentencePreview item=result[i];
            if(item==null) continue;
            for(int k=0;k<i;k++) if(result[k]!=null && item.text.equals(result[k].text)){
                String position=(start[i]+1)+"·";
                result[i]=new SentencePreview(position+item.text,item.first,
                        item.begin+position.length(),item.end+position.length());
                break;
            }
        }
        return result;
    }
}
