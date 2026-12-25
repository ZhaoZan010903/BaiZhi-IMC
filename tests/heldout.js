// Derive identical replay keys for both releases from unseen Chinese text.
// This is an approximate pronunciation benchmark, NOT recorded keystrokes.
// No network access, user profile, learned ranking, or candidates are used.
const fs=require('node:fs');
const path=require('node:path');
const root=process.argv[2]||'build/agent-corpus';
const out=process.argv[3]||'build/heldout';
const read=file=>fs.readFileSync(file,'utf8').split(/\r?\n/).filter(x=>x && !x.startsWith('#'));
const texts=[];
if(process.argv.includes('--extension')) {
    for(const text of read(path.join(root,'extension','heldout.txt'))) texts.push({src:'extension',text});
} else for(const src of fs.readdirSync(path.join(root,'heldout')).sort()) {
    if(!src.endsWith('.txt')) continue;
    for(const text of read(path.join(root,'heldout',src))) texts.push({src,text});
}
const chars=new Set(texts.map(r=>r.text).join(''));
const dict=new Map();
for(const line of read('data/lexicon.tsv')) {
    const [spelling,word,count]=line.split('\t');
    if(!word || word.length>10 || !chars.has(word[0])) continue;
    const syllables=spelling.split(' ');
    if(syllables.length!==word.length || !syllables.every(x=>/^[a-z]{1,7}$/.test(x))) continue;
    const score=Math.log((Number(count)+1)/1e8);
    const old=dict.get(word);
    if(!old || score>old.score) dict.set(word,{score,syllables});
}
// Viterbi word segmentation, including multi-character readings such as 银行.
// This uses the same fixed dictionary in every trial. A corpus substring is
// never added to the IME, even if it could help the expected answer.
function phonetics(text) {
    const best=[{score:0,keys:[]}];
    for(let end=1;end<=text.length;end++) {
        for(let start=Math.max(0,end-10);start<end;start++) {
            const hit=dict.get(text.slice(start,end));
            if(!hit || !best[start]) continue;
            const score=best[start].score+hit.score;
            if(!best[end] || best[end].score<score) best[end]={score,keys:best[start].keys.concat(hit.syllables)};
        }
    }
    return best[text.length]?.keys;
}
const split={dev:[],test:[]};
let skipped=0;
for(const {text} of texts) {
    if(text.length<4 || text.length>48) {skipped++;continue;}
    const keys=phonetics(text);
    if(!keys) {skipped++;continue;}
    const stamp=[...text].reduce((x,c)=>Math.imul(x^c.charCodeAt(0),16777619)>>>0,0x811c9dc5);
    const dest=stamp%5===0?split.dev:split.test;
    for(const [label,interval] of [['Full',0],['Quarter',4],['Alt',2],['Initials',1]]) {
        const raw=keys.map((s,i)=>interval && (i+1)%interval===0?s[0]:s).join('');
        dest.push([label,'',raw,text].join('\t'));
    }
}
fs.mkdirSync(out,{recursive:true});
for(const [name,rows] of Object.entries(split)) fs.writeFileSync(path.join(out,name+'.tsv'),rows.join('\n')+'\n');
console.log({source:texts.length,skipped,dev:split.dev.length/4,test:split.test.length/4});
