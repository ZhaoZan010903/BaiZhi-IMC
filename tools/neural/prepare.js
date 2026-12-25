// Transcribe only pinned training partitions into (character, syllable)
// identifiers. No editor state, test labels or evaluation text is read.
'use strict';
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto');
const base=process.argv[2]||'build/agent-corpus',dest=process.argv[3]||'build/colab-093/data';
const options=process.argv.slice(4);
if(options.some(s=>!['--chat','--commerce','--instruct'].includes(s)))throw Error('Unknown extra snapshot');
const rows=s=>s.split(/\r?\n/).filter(s=>s&&!s.startsWith('#'));
const read=p=>fs.readFileSync(p,'utf8');
const sha=b=>crypto.createHash('sha256').update(b).digest('hex');
const verified=(p,hash)=>{
  const b=fs.readFileSync(p);
  if(!hash||sha(b)!==hash)throw Error('Training snapshot mismatch: '+p);
  return b.toString('utf8');
};
const manifest={};
for(const row of rows(read('data/corpora/reports.tsv'))){
  const [p,h]=row.split('\t');
  Object.assign(manifest,JSON.parse(verified(path.join(base,p),h)).outputs);
}
for(const row of rows(read('data/corpora/extension-reports.tsv'))){
  const [p,h]=row.split('\t');
  manifest['extension/'+p]=h;
}
const paths=['tatoeba','voice','kdconv','crosswoz','reference','literature','assistant',
   'news','technical','meetings','prompts','spoken','essays'].map(n=>'train/'+n+'.txt');
paths.push('extension/train.txt','dialogs/train.tsv','dialogs/meetings-train.tsv');
const extra=new Map();
for(const name of ['chat','commerce','instruct'])if(options.includes('--'+name)){
  for(const row of rows(read('data/corpora/'+name+'-reports.tsv'))){
    const [p,h]=row.split('\t');
    manifest[name+'/'+p]=h;
  }
  // Emit each chat turn once. Prefer a connected conversation over its
  // duplicate in the flat corpus, then append only the isolated turns.
  if(name==='chat' || name==='commerce'){
    const joined=new Set();
    for(const line of rows(verified(path.join(base,name+'/dialogs.tsv'),manifest[name+'/dialogs.tsv']))){
      for(const s of line.split('\t').slice(1))joined.add(s);
    }
    extra.set(name+'/train.txt',joined);
    paths.push(name+'/dialogs.tsv');
  }
  paths.push(name+'/train.txt');
}
const freq=new Uint32Array(65536);
for(const p of paths.slice(0,14)) {
  let body=verified(path.join(base,p),manifest[p]);
  for(let i=0;i<body.length;i++)freq[body.charCodeAt(i)]++;
}
const chars=Array.from(freq.keys()).filter(i=>i>=0x3400&&i<=0x9fff&&freq[i]);
chars.sort((a,b)=>freq[b]-freq[a]||a-b);
const alphabet=[0,0,0,0,0,...chars.slice(0,6400-5)];
console.log('Distinct characters',chars.length);
if(options.length){
  const rest=new Uint32Array(65536);
  for(const p of paths.slice(16).filter(p=>p.endsWith('/train.txt'))){
    const body=verified(path.join(base,p),manifest[p]);
    for(let i=0;i<body.length;i++)rest[body.charCodeAt(i)]++;
  }
  // Preserve all original IDs for warm starting. The decoder falls back
  // to its dictionary and statistical paths for out-of-inventory names.
  const seen=new Set(alphabet);
  const more=Array.from(rest.keys()).filter(i=>i>=0x3400&&i<=0x9fff&&rest[i]&&!seen.has(i));
  more.sort((a,b)=>rest[b]-rest[a]||a-b);
  alphabet.push(...more.slice(0,6400-alphabet.length));
}
while(alphabet.length<8192)alphabet.push(0);
const symbol=new Uint16Array(65536).fill(4);
for(let i=5;i<alphabet.length&&alphabet[i];i++)symbol[alphabet[i]]=i;
const dictionary=read('data/lexicon.tsv');
const hash=sha(dictionary);
const syllables=Array.from(new Set(rows(dictionary).flatMap(s=>s.split('\t')[0].split(' ')))).sort();
if(syllables.length>480||syllables.some(s=>!/^[a-z]{1,7}$/.test(s)))throw Error('syllable inventory');
const sid=new Map(syllables.map((s,i)=>[s,i+32]));
// Fast dictionary prefix search. Best frequency per spelling, exactly one
// key unit per Han character. Fallback tokens are masked from the loss.
const root=new Map();
for(const ln of rows(dictionary)) {
  const [code,word,f]=ln.split('\t');
  if(!word||word.length>10||!/^[\u3400-\u9fff]+$/.test(word))continue;
  const ids=code.split(' ');
  if(ids.length!==word.length)continue;
  let n=root;
  for(const ch of word){
    if(!n.has(ch))n.set(ch,new Map());
    n=n.get(ch);
  }
  const v=Math.log((Number(f)+1)/1e8);
  if(!n.token || n.token.v<v)n.token={v,ids:ids.map(s=>sid.get(s))};
}
const pairs=[[0,0],[1,1],[2,2],[3,3],[4,4]];
const lookup=new Map(),pairFreq=new Uint32Array(65536);
function get(a,b){
  if(a===4||!b)return 4;
  const k=a*512+b;
  if(!lookup.has(k)){lookup.set(k,pairs.length);pairs.push([a,b]);}
  const index=lookup.get(k);
  if(index>=65536)throw Error('pair overflow');
  pairFreq[index]++;
  return index;
}
const cost=new Float64Array(4097),back=new Array(4097);
const extraBytes=paths.slice(16).filter(p=>p.endsWith('/train.txt')).reduce(
  (total,p)=>total+fs.statSync(path.join(base,p)).size,0);
const out=new Uint16Array(36*1024*1024+Math.ceil(extraBytes/2));
let at=0,unknown=0;
function append(word){
  const len=word.length;
  if(!len||len>=cost.length||at+len+4>=out.length)throw Error('training record length');
  cost.fill(-Infinity,1,len+1);
  for(let i=0;i<len;i++){
    if(cost[i]-22>cost[i+1]){cost[i+1]=cost[i]-22;back[i+1]=null;}
    let n=root;
    for(let j=i;j<len&&j<i+10;j++){
      n=n.get(word[j]);if(!n)break;
      if(n.token&&cost[j+1]<cost[i]+n.token.v){cost[j+1]=cost[i]+n.token.v;back[j+1]=n.token.ids;}
    }
  }
  for(let i=len;i>0;){
    const t=back[i];
    if(!t){out[at+ --i]=4;unknown++;continue;}
    i-=t.length;
    for(let j=0;j<t.length;j++){
      const v=get(symbol[word.charCodeAt(i+j)],t[j]);
      if(v===4)unknown++;
      out[at+i+j]=v;
    }
  }
  at+=len;
}
const groups=[];
for(const p of paths) {
  const start=at;
  let records=0,turns=0;
  for(const line of rows(verified(path.join(base,p),manifest[p]))) {
    if(extra.get(p)?.has(line))continue;
    const parts=p.endsWith('.tsv')?line.split('\t').slice(1):[line];
    for(let j=0;j<parts.length;j++){
      if(j)out[at++]=3;
      append(parts[j]);turns++;
    }
    out[at++]=0;records++;
  }
  groups.push({p,start,end:at,records,turns,sha256:manifest[p]});
  console.log(p,records,turns,at-start-turns);
}
const payload=Buffer.from(out.buffer,0,at*2);
const report={version:1,alphabet,syllables,pairs,occurrences:Array.from(pairFreq.slice(0,pairs.length)),
              groups,unknown,lexicon:hash,sha256:sha(payload)};
fs.mkdirSync(dest,{recursive:true});
fs.writeFileSync(path.join(dest,'tokens.u16'),payload);
fs.writeFileSync(path.join(dest,'layout.json'),JSON.stringify(report)+'\n');
console.log('Pairs',pairs.length,'unknown',unknown,'bytes',payload.length,'SHA',report.sha256);
