// Sentence-only held-out disambiguation. Never join two unrelated excerpts.
// Only the part to the left of the target may be supplied to the keyboard.
const fs=require('node:fs');
const path=require('node:path');
const {createHash}=require('node:crypto');
const {segment,collisions,context}=require('./semantic-corpus.js');
const prepared=process.argv[2]||'build/agent-corpus';
const out=process.argv[3]||'build';
const priority=text=>[...text].reduce((x,c)=>Math.imul(x^c.charCodeAt(0),16777619)>>>0,0x811c9dc5);
const rows=[];
const file=path.join(prepared,'instruct','heldout.txt');
for(const text of fs.readFileSync(file,'utf8').split(/\r?\n/)) {
    if(!text || text.startsWith('#')) continue;
    if(!/^[\u3400-\u9fff]+$/.test(text)) throw Error('Expected a single cleaned Han excerpt');
    for(const {text:word,start,spelling,count} of segment(text)) {
        const prefix=text.slice(Math.max(0,start-500),start);
        if(word.length<2 || word.length>6 || count<1000 || prefix.length<4 ||
           prefix.includes(word) || (collisions.get(spelling+word.length)?.size||0)<2) continue;
        rows.push({word,spelling,prefix,order:priority(text+word)});
        break;
    }
}
rows.sort((a,b)=>a.order-b.order);
const seen=new Map(),draft=[],empty=[];
let development=0;
for(const row of rows) {
    const n=seen.get(row.word)||0;
    if(n>=4) continue;
    seen.set(row.word,n+1);
    const cue=row.prefix.match(/.{1,32}/g).join('|');
    const line=['gx',cue,row.spelling,row.word].join('\t');
    if(createHash('sha256').update(line).digest()[0]<64) {++development;continue;}
    draft.push(line);
    empty.push(['gx','',row.spelling,row.word].join('\t'));
}
if(!draft.length) throw Error('No eligible homophones');
fs.mkdirSync(out,{recursive:true});
for(const [name,data] of [['draft',draft],['empty',empty]]) {
    fs.writeFileSync(path.join(out,'senses-gx-test-'+name+'.tsv'),data.join('\n')+'\n');
}
console.log('GX excerpts',{available:rows.length,development,test:draft.length});


// The broad conversation control keeps every eligible turn from the same
// whole-dialogue test partition as semantic-corpus.js. Do not add this
// count to the 320-item test since that set is a subset of this one.
const comparison=[];
let state=0x4c616e67;
const chat=path.join(prepared,'chat','heldout.tsv');
for(const row of fs.readFileSync(chat,'utf8').split(/\r?\n/)) {
    if(!row || row.startsWith('#')) continue;
    state^=state<<13; state^=state>>>17; state^=state<<5;
    if((state>>>0)<0x40000000) continue;
    const [source,...turns]=row.split('\t');
    for(let i=1;i<turns.length;i++) {
        const earlier=context(turns.slice(0,i)).join('').replace(/[.|]/g,'');
        for(const {text,spelling,count,start} of segment(turns[i])) {
            if(text.length<2 || count<1000 || earlier.includes(text) ||
               (collisions.get(spelling+text.length)?.size||0)<2) continue;
            const prefix=turns[i].slice(0,start);
            const cue=(prefix.slice(-500).match(/.{1,32}/g)||[]).join('|');
            comparison.push({order:priority(turns[i]+text+turns[i-1]),
                             line:[source,cue,spelling,text].join('\t')});
            break;
        }
    }
}
if(!comparison.length) throw Error('No eligible conversation controls');
comparison.sort((a,b)=>a.order-b.order);
fs.writeFileSync(path.join(out,'senses-chat-broad-draft.tsv'),comparison.map(r=>r.line).join('\n')+'\n');
console.log('Broad chat control',{test:comparison.length});
