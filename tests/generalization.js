// node tests/generalization.js [prepared-corpus-directory] [output-directory] [--verify]
// With --verify, reapply corpus exclusions and check every existing replay
// byte for byte, without writing over an earlier experiment.
// Split whole public conversations before sampling. The transcriptions are
// synthetic keystrokes, not user logs. No model, profile or rank is read.
// The four columns match the no-context input of longtext-bench.cpp.
// For segmentation alone: test-boundaries.exe --cuts <output>/dev-cuts.tsv
'use strict';
const fs=require('node:fs');
const path=require('node:path');
const crypto=require('node:crypto');
const home=path.resolve(__dirname,'..');
const prepared=path.resolve(process.argv[2]||path.join(home,'build/agent-corpus'));
const output=path.resolve(process.argv[3]||path.join(home,'build/generalization'));
const verify=process.argv[4]==='--verify';
if(process.argv.length>5 || (process.argv[4] && !verify) || process.argv.slice(2,4).includes('--verify'))
    throw Error('Expected --verify after both paths');
const project=file=>path.join(home,file);
const input=file=>path.join(prepared,file);
const digest=()=>crypto.createHash('sha256');
const hash=text=>digest().update(text).digest('hex');
const lines=text=>text.split(/\r?\n/).filter(line=>line && !line.startsWith('#'));
const read=file=>fs.readFileSync(file,'utf8');
const inputs={},outputs={};
const report={inputs,outputs,domains:{},matched:{},samples:{}};
const manifest={};
function checked(file) {
    const body=read(input(file));
    if(!manifest[file] || hash(body)!==manifest[file]) throw Error('Unexpected corpus snapshot '+file);
    inputs[file]=manifest[file];
    return body;
}
function reports(name,prefix='') {
    for(const row of lines(read(project('data/corpora/'+name+'.tsv')))) {
        const [file,expected]=row.split('\t');
        manifest[prefix+file]=expected;
        if(!prefix) Object.assign(manifest,JSON.parse(checked(file)).outputs);
    }
}
reports('reports');
for(const name of ['extension','chat','commerce','instruct']) {
    if(name==='extension' || name==='chat' || fs.existsSync(project('data/corpora/'+name+'-reports.tsv')))
        reports(name+'-reports',name+'/');
}

const bins=[8,14,24,40];
const domains={chat:'chat/heldout.tsv',dialog:'dialogs/heldout.tsv',meetings:'dialogs/meetings-heldout.tsv'};
const candidates=new Map();
const lists={dev:{},test:{}};
for(const [domain,file] of Object.entries(domains)) {
    const totals=report.domains[domain]={turns:0,outOfRange:0,duplicate:0,excluded:0,unreadable:0};
    for(const set of Object.values(lists)) set[domain]=[];
    for(const row of lines(checked(file))) {
        const [source,...turns]=row.split('\t');
        const conversation=hash(row);
        const split=parseInt(conversation.slice(0,8),16)%5===0?'dev':'test';
        for(const target of turns) {
            ++totals.turns;
            if(!/^[\u3400-\u9fff]{5,40}$/.test(target)) {++totals.outOfRange;continue;}
            const old=candidates.get(target);
            if(old) {
                ++totals.duplicate;
                // Repeated cross-conversation formulae are not independent.
                old.repeated=true;
                continue;
            }
            candidates.set(target,{domain,source,split,target,conversation,id:hash(target),
                bin:bins.findIndex(n=>target.length<=n)});
        }
    }
}

// Exact substring exclusion. Index by three BMP characters (48 bits),
// then confirm the entire string. Memory is bounded by the held-out set,
// even for a large training file. Newlines and tabs separate utterances.
const prefix=(s,i)=>s.charCodeAt(i)*4294967296+s.charCodeAt(i+1)*65536+s.charCodeAt(i+2);
const starts=new Map();
for(const item of candidates.values()) {
    if(item.repeated) {++report.domains[item.domain].duplicate;continue;}
    const key=prefix(item.target,0);
    if(!starts.has(key)) starts.set(key,[]);
    starts.get(key).push(item);
}
function exclude(body,kind,own=false) {
    for(let i=0;i+5<=body.length;++i) {
        const matches=starts.get(prefix(body,i));
        if(!matches) continue;
        for(const item of matches) {
            if(item.excluded || (own && body===item.target) || !body.startsWith(item.target,i)) continue;
            item.excluded=true;
            ++report.domains[item.domain].excluded;
            report.matched[kind]=(report.matched[kind]||0)+1;
        }
    }
}
async function screen(file,kind,tracked=false) {
    const id=tracked?'repo/'+file:file;
    const sha=digest();
    let tail='';
    for await(const chunk of fs.createReadStream(tracked?project(file):input(file),{
        encoding:'utf8',highWaterMark:1024*1024
    })) {
        sha.update(chunk);
        const text=tail+chunk;
        exclude(text,kind);
        tail=text.slice(-39);
    }
    inputs[id]=sha.digest('hex');
    if(!tracked && inputs[id]!==manifest[file]) throw Error('Unexpected corpus snapshot '+file);
}

// Same fixed word readings and Viterbi objective as tests/heldout.js.
// Retain only potentially useful dictionary entries, without asking the IME
// which words it would return for the resulting full or abbreviated keys.
function transcribe() {
    const pairs=new Set();
    for(const {target} of candidates.values())
        for(let i=1;i<target.length;++i) pairs.add(target.slice(i-1,i+1));
    const dictionary=new Map();
    const lex=read(project('data/lexicon.tsv'));
    if(hash(lex)!==inputs['repo/data/lexicon.tsv']) throw Error('Dictionary changed during evaluation');
    // Keep the snapshot in one buffer rather than an array of every row.
    for(let start=0;start<lex.length;) {
        const nl=lex.indexOf('\n',start);
        const row=lex.slice(start,nl<0?lex.length:nl);
        start=nl<0?lex.length:nl+1;
        if(!row || row.startsWith('#')) continue;
        const [spelling,word,count]=row.split('\t');
        if(!word || word.length>10 || (word.length>1 && !pairs.has(word.slice(0,2)))) continue;
        const keys=spelling.split(' ');
        if(keys.length!==word.length || !keys.every(s=>/^[a-z]{1,7}$/.test(s))) continue;
        const score=Math.log((Number(count)+1)/1e8);
        if(!dictionary.has(word) || dictionary.get(word).score<score) dictionary.set(word,{keys,score});
    }
    for(const item of candidates.values()) {
        if(item.excluded || item.repeated) continue;
        const text=item.target,best=[{score:0,keys:[]}];
        for(let end=1;end<=text.length;++end) for(let i=Math.max(0,end-10);i<end;++i) {
            if(!best[i]) continue;
            const found=dictionary.get(text.slice(i,end));
            if(!found) continue;
            const score=best[i].score+found.score;
            if(!best[end] || best[end].score<score) best[end]={score,keys:best[i].keys.concat(found.keys)};
        }
        item.keys=best[text.length]?.keys;
        if(!item.keys || item.keys.join('').length>192) {++report.domains[item.domain].unreadable;continue;}
        lists[item.split][item.domain].push(item);
    }
}

// Interleave lengths, preferring different conversations within each band.
// Scarce short utterances are counted, never duplicated or cut from a turn.
function balanced(items) {
    const bands=bins.map(()=>[]);
    const counts=bins.map(()=>new Map());
    for(const item of items.sort((a,b)=>a.id<b.id?-1:a.id>b.id?1:0)) {
        const seen=counts[item.bin];
        item.layer=seen.get(item.conversation)||0;
        seen.set(item.conversation,item.layer+1);
        bands[item.bin].push(item);
    }
    for(const band of bands) band.sort((a,b)=>a.layer-b.layer);
    const ordered=[];
    for(let i=0;ordered.length<items.length;++i)
        for(const band of bands) if(i<band.length) ordered.push(band[i]);
    return ordered;
}
function save(name,body) {
    const file=path.join(output,name);
    if(verify) {
        if(!fs.readFileSync(file).equals(Buffer.from(body,'utf8')))
            throw Error('Changed replay '+name+'. Keep the original files and use a new output directory.');
    } else fs.writeFileSync(file,body);
    outputs[name]=hash(body);
}
// Derive an additional key-only probe without supplying segmentation hints
// to the regular sentence replay. The last column is used only AFTER parse().
function cuts(split,items) {
    const rows=[];
    for(const {keys,id} of items) {
        let state=Buffer.from(id,'hex').readUInt32LE(0);
        function random() {
            state^=state<<13;state^=state>>>17;state^=state<<5;
            return (state>>>0)/4294967296;
        }
        function add(mode,shorten,digraph=false,manual=false) {
            const parts=keys.map((s,i)=>shorten(i)?s.slice(0,digraph && /^[zcs]h/.test(s)?2:1):s);
            const raw=parts.map((s,i)=>(manual && i && random()<.25?"'":"")+s).join('');
            if(raw.length<=192) rows.push([mode,raw,parts.join("'")].join('\t'));
        }
        add('Initials',()=>true);
        add('Full',()=>false);
        add('Alt',i=>i%2);
        add('Quarter',i=>i%4===3);
        for(const ratio of [25,50,75]) add('Random'+ratio,()=>random()*100<ratio);
        let short=random()<.5;
        add('Bursts',()=>{if(random()<.23) short=!short;return short;});
        add('Digraph',()=>true,true);
        add('DigraphMix',()=>random()<.6,true);
        add('Explicit',()=>random()<.5,false,true);
    }
    save(split+'-cuts.tsv',rows.join('\n')+'\n');
}
function emit(name,items) {
    const rows=[],groups={},index=[];
    for(const {domain,source,id,conversation,keys,target,bin} of items) {
        (groups[domain]??=bins.map(()=>0))[bin]++;
        index.push({id,domain,source,conversation,bin});
        for(const [mode,every] of [['Initials',1],['Alt',2],['Quarter',4],['Full',0]]) {
            const code=keys.map((key,i)=>every && (i+1)%every===0?key[0]:key).join('');
            rows.push([mode,'',code,target].join('\t'));
        }
    }
    const dialogs=new Set(index.map(i=>i.conversation)).size;
    report.samples[name]={sentences:items.length,dialogs,upperBounds:bins,groups};
    save(name+'.tsv',rows.join('\n')+'\n');
    save(name+'-index.json',JSON.stringify(index)+'\n');
    console.log(name,items.length,dialogs,'conversations',groups);
}
async function main() {
    // Never accept a label already present in public training, earlier
    // writing tests, project dictionaries, examples or regression fixtures.
    for(const file of Object.keys(manifest).sort()) {
        if(Object.values(domains).includes(file) || !/\.(tsv|txt)$/.test(file)) continue;
        const kind=file.includes('heldout')?'otherHeldout':file.startsWith('dictionaries/')?'dictionary':'training';
        await screen(file,kind);
    }
    for(const dir of ['data','data/writing','tests','tests/examples']) {
        for(const name of fs.readdirSync(project(dir)).sort()) {
            if(!name.endsWith('.tsv') && !(dir==='tests' && name.endsWith('.cpp'))) continue;
            await screen(dir+'/'+name,dir.startsWith('tests')?'tests':'project',true);
        }
    }
    for(const item of candidates.values()) exclude(item.target,'nested',true);
    transcribe();
    if(!verify) fs.mkdirSync(output,{recursive:true});
    for(const [split,all] of Object.entries(lists)) {
        const available=Object.values(all).map(balanced);
        const size=Math.min(split==='dev'?96:768,...available.map(a=>a.length));
        if(!size) throw Error('No usable '+split+' examples');
        const rows=[];
        for(let i=0;i<size;++i) for(const source of available) rows.push(source[i]);
        emit(split,rows);
        cuts(split,rows);
        emit(split+'-keys',rows.slice(0,(split==='dev'?16:32)*available.length));
    }
    if(verify) {
        console.log('Verified unchanged replays',Object.keys(outputs).length,'against the base and',
                    Object.keys(inputs).filter(name=>name.endsWith('/train.txt')));
    } else fs.writeFileSync(path.join(output,'report.json'),JSON.stringify(report,null,2)+'\n');
    console.log('excluded',report.matched);
}
main().catch(e=>{console.error(e.message);process.exitCode=1;});
