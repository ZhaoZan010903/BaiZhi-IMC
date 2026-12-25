// Full-spelling disambiguation in held-out conversations. Ask only about
// dictionary words not yet seen in the last 500 accepted characters.
// Labels and sampling never use candidate rankings. No private text.
const fs=require('node:fs');
const path=require('node:path');
const root=process.argv[2]||'build/agent-corpus';
const out=process.argv[3]||'build';
const read=file=>fs.readFileSync(file,'utf8').split(/\r?\n/).filter(x=>x && !x.startsWith('#'));
const words=new Map(),collisions=new Map();
for(const row of read('data/lexicon.tsv')) {
    const [input,text,freq]=row.split('\t');
    if(!text || text.length>8 || !/^[\u3400-\u9fff]+$/.test(text)) continue;
    if(input.split(' ').length!==text.length) continue;
    const spelling=input.replaceAll(' ','');
    const count=Number(freq);
    if(!words.has(text)||count>words.get(text).count) words.set(text,{text,spelling,count,initials:input.split(' ').map(s=>s[0]).join('')});
    if(count<1000 || text.length<2) continue;
    const key=spelling+text.length;
    if(!collisions.has(key)) collisions.set(key,new Set());
    collisions.get(key).add(text);
}
function segment(line) {
    const best=[{score:0,previous:-1}];
    for(let i=1;i<=line.length;i++){
        let hit;
        for(let j=Math.max(0,i-8);j<i;j++) {
            const word=words.get(line.slice(j,i));
            if(!word) continue;
            const score=best[j].score+Math.log((word.count+1)/1e8);
            if(!hit || hit.score<score) hit={word,score,previous:j};
        }
        best.push(hit||{score:best[i-1].score-21,previous:i-1});
    }
    const result=[];
    for(let i=line.length;i>0;i=best[i].previous) if(best[i].word)
        result.push({...best[i].word,start:best[i].previous});
    return result.reverse();
}
function context(turns) {
    let remaining=500;
    const chunks=[];
    for(let i=turns.length-1;i>=0 && remaining>0;--i) {
        const text=turns[i].slice(-remaining);
        remaining-=text.length;
        chunks.unshift(text.match(/.{1,32}/g).join('|')+'.');
    }
    return chunks;
}
const priority=text=>[...text].reduce((x,c)=>Math.imul(x^c.charCodeAt(0),16777619)>>>0,0x811c9dc5);
module.exports={segment,context,collisions};
if(require.main===module) generate();
function generate() {
fs.mkdirSync(out,{recursive:true});
const inputs=['heldout','meetings-heldout'];
if(process.argv.includes('--chat-test')) inputs.push('chat-test');
for(const file of inputs) {
    const rows=[];
    const chat=file==='chat-test';
    const sourceFile=chat?path.join(root,'chat','heldout.tsv'):path.join(root,'dialogs',file+'.tsv');
    // Keep the two existing regression samples unchanged. For the new
    // conversations use the same whole-dialogue split as forecast-eval.
    let state=0x4c616e67;
    for(const row of read(sourceFile)) {
        if(chat) {
            state^=state<<13;state^=state>>>17;state^=state<<5;
            if((state>>>0)<0x40000000) continue;
        }
        const [source,...turns]=row.split('\t');
        for(let i=1;i<turns.length;i++) {
            const history=context(turns.slice(0,i));
            const earlier=history.join('').replace(/[.|]/g,'');
            for(const word of segment(turns[i])) {
                const {text,spelling,count}=word;
                if(text.length<2 || count<1000 || earlier.includes(text)) continue;
                if((collisions.get(spelling+text.length)?.size||0)<2) continue;
                rows.push({source,text,spelling,history,prefix:turns[i].slice(0,word.start),
                           order:priority(turns[i]+text+turns[i-1])});
                break;
            }
        }
    }
    rows.sort((a,b)=>a.order-b.order);
    const seen=new Map(),sample=[];
    for(const r of rows) {
        // Avoid a single topic, city or filler word dominating this test.
        const n=seen.get(r.text)||0;
        if(n>=4) continue;
        seen.set(r.text,n+1);
        sample.push(r);
        if(sample.length===320) break;
    }
    if(!sample.length) throw Error('no ambiguous terms in '+file);
    console.log(file,{available:rows.length,sample:sample.length,unique:seen.size});
    // A send action can clear the previous message. The strongest cue may then
    // be the portion of the current draft the user has already accepted.
    // Reuse exactly the same targets. Neither suffix nor target is supplied.
    const draft=r=>(r.prefix.slice(-500).match(/.{1,32}/g)||[]).join('|');
    const combined=(r,history)=>{
        const turns=history.map(t=>t.replace(/[.|]/g,''));
        if(!r.prefix) return history.join('|');
        return context([...turns,r.prefix]).join('|').slice(0,-1);
    };
    const modes=[['empty',_=>''],['last',r=>r.history.at(-1)],['full',r=>r.history.join('|')],
                 ['draft',draft],['document',r=>combined(r,r.history)]];
    // Parity approximates someone typing every other turn in a two-person
    // conversation. It is not a speaker annotation and is invalid in meetings.
    if(file==='heldout') modes.push(['alternating',r=>combined(r,
        r.history.filter((_,i)=>(r.history.length-i)%2===0))]);
    for(const [name,select] of modes) {
        const lines=sample.map(r=>[r.source,select(r),r.spelling,r.text].join('\t'));
        if(lines.some(line=>line.split('\t')[1].replace(/[.|]/g,'').length>500))
            throw Error('context limit');
        fs.writeFileSync(path.join(out,'senses-'+file+'-'+name+'.tsv'),lines.join('\n')+'\n');
    }
}
}
