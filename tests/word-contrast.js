// Context-sensitive word choice. Select pairs with EXACTLY the same keys,
// two different correct answers, and separate public conversations. No
// predictions, user profiles or model scores enter the selection procedure.
'use strict';
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto');
const {segment,context}=require('./semantic-corpus.js');
const root=process.argv[2]||'build/agent-corpus';
const out=process.argv[3]||'build/word-contrast';
const split=process.argv[4]||'dev';
if(!['dev','test'].includes(split))throw Error('expected dev or test');
const read=p=>fs.readFileSync(p,'utf8');
const hash=s=>crypto.createHash('sha256').update(s).digest('hex');
const rows=s=>s.split(/\r?\n/).filter(x=>x && !x.startsWith('#'));
const sets=['dialogs/heldout.tsv','dialogs/meetings-heldout.tsv','chat/heldout.tsv','commerce/heldout.tsv'];
const pinned={};
for(const row of rows(read('data/corpora/reports.tsv'))){
    const [file,digest]=row.split('\t'),body=read(path.join(root,file));
    if(hash(body)!==digest)throw Error('Invalid report '+file);
    Object.assign(pinned,JSON.parse(body).outputs);
}
for(const name of ['chat','commerce']){
    for(const row of rows(read('data/corpora/'+name+'-reports.tsv'))){
        const [file,digest]=row.split('\t');
        pinned[name+'/'+file]=digest;
    }
}
const ordinary=process.argv.includes('--ordinary');
const samples=[],characters=[];
const limits={full:200,letters:180,phrase:150};
const groups={full:new Map(),letters:new Map(),phrase:new Map()};
const stats={split,source:{},results:{}};
function add(kind,keys,item) {
    const map=groups[kind],tag=keys+'-'+item.text.length;
    if(!map.has(tag)) map.set(tag,new Map());
    const pool=map.get(tag);
    const other=pool.get(item.text);
    if(!other || item.order<other.order)pool.set(item.text,{...item,keys});
}
for(const name of sets){
    const body=read(path.join(root,name));
    if(hash(body)!==pinned[name]) throw Error('Unexpected heldout set '+name);
    const total=stats.source[name]={dialogs:0,turns:0,choices:0};
    const byTurn=new Map(),byLetter=new Map();
    for(const line of rows(body)){
        const conversation=hash(line);
        // Same document split as tests/generalization.js.
        if((parseInt(conversation.slice(0,8),16)%5===0)!==(split==='dev'))continue;
        const [, ...turns]=line.split('\t');
        total.dialogs++;
        for(let i=0;i<turns.length;++i){
            total.turns++;
            const text=turns[i],parts=segment(text);
            for(let j=0;j<parts.length;++j) {
                const word=parts[j];
                // Separate single-key stress check. Include common repeated
                // particles. The target must be a whole segmented character
                // after a committed prefix in this clause.
                if(ordinary && word.text.length===1 && word.start>=2 &&
                   /^[b-df-hj-np-tw-z]$/.test(word.initials)) {
                    const tag=conversation+'-'+i,order=hash('single-'+tag+'-'+j);
                    if(!byLetter.has(tag) || byLetter.get(tag).order>order) {
                        const prior=turns.slice(0,i),prefix=text.slice(0,word.start);
                        const fields=context([...prior,prefix]);
                        byLetter.set(tag,{text:word.text,one:word.initials,order,position:hash('single-'+tag),
                            draft:(prefix.slice(-500).match(/.{1,32}/g)||[]).join('|'),
                            prior:fields.slice(0,-1).join('|'),cue:fields.join('|').slice(0,-1)});
                    }
                }
                if(word.text.length<2 || word.text.length>6 || word.count<300)continue;
                const prefix=text.slice(0,word.start);
                const prior=turns.slice(0,i);
                const history=[...prior,prefix].join('').slice(-500);
                if(history.length<4 || history.includes(word.text)) continue;
                ++total.choices;
                const fields=context(prefix?[...prior,prefix]:prior);
                const cue=prefix?fields.join('|').slice(0,-1):fields.join('|');
                const draft=prefix?(prefix.slice(-500).match(/.{1,32}/g)||[]).join('|'):'';
                const last=fields.length>1?fields.slice(0,-1).join('|'):'';
                const entry={text:word.text,conversation,cue,draft,prior:prefix?last:cue,
                    order:hash(conversation+'-'+i+'-'+j)};
                if(ordinary) {
                    // One dictionary word per conversation turn. Select it before
                    // knowing how many other words share its spelling or initials.
                    const tag=conversation+'-'+i;
                    if(!byTurn.has(tag) || byTurn.get(tag).order>entry.order)
                        byTurn.set(tag,{...entry,full:word.spelling,letters:word.initials,
                                        position:hash('turn-'+tag)});
                    continue;
                }
                add('full',word.spelling,entry);
                add('letters',word.initials,entry);
                // A longer composition can begin or end inside a message.
                if(word.text.length>=3)add('phrase',word.initials,entry);
                let next=word.text,keys=word.initials;
                for(let k=j+1;k<parts.length;++k){
                    const other=parts[k];
                    if(other.start!==word.start+next.length || next.length+other.text.length>6)break;
                    next+=other.text;
                    keys+=other.initials;
                    if(next.length>=4 && !history.includes(next))
                        add('phrase',keys,{...entry,text:next});
                }
            }
        }
    }
    if(ordinary) {
        const take=[...byTurn.values()].sort((a,b)=>a.position.localeCompare(b.position))
                                       .slice(0,split==='dev'?48:128);
        total.sample=take.length;
        samples.push(...take);
        const single=[...byLetter.values()].sort((a,b)=>a.position.localeCompare(b.position))
                                           .slice(0,split==='dev'?48:128);
        total.single=single.length;
        characters.push(...single);
    }
}
fs.mkdirSync(out,{recursive:true});
if(ordinary) {
    if(!samples.length)throw Error('No comparable words');
    for(const kind of ['full','letters','one']) {
        for(const mode of ['empty','draft','prior','cue']) {
            const lines=(kind==='one'?characters:samples).map(c=>{
                const cue=c[mode]||'',plain=cue.replace(/[.|]/g,'');
                if(plain.length>500 || (kind!=='one' && plain.includes(c.text))) throw Error('Cue contains target');
                return [kind,cue,c[kind],c.text].join('\t');
            });
            fs.writeFileSync(path.join(out,[split,'ordinary',kind,mode].join('-')+'.tsv'),lines.join('\n')+'\n');
        }
    }
    fs.writeFileSync(path.join(out,split+'-ordinary.json'),JSON.stringify(stats,null,2)+'\n');
    console.log(split,'sampled words',samples.length,'isolated characters',characters.length);
    return;
}
for(const [kind,group] of Object.entries(groups)){
    const eligible=[];
    for(const [tag,map] of group){
        if(map.size<2)continue;
        const items=[...map.values()].sort((a,b)=>a.order.localeCompare(b.order));
        const a=items[0],b=items.find(i=>i.text!==a.text && i.conversation!==a.conversation && i.cue!==a.cue);
        if(!b)continue;
        eligible.push({a,b,order:hash(tag)});
    }
    eligible.sort((a,b)=>a.order.localeCompare(b.order));
    const pairs=eligible.slice(0,limits[kind]);
    stats.results[kind]={eligible:eligible.length,pairs:pairs.length};
    if(!pairs.length)continue;
    for(const mode of ['empty','draft','prior','cue']){
        const cases=pairs.flatMap(({a,b})=>[a,b]);
        const lines=cases.map(c=>[kind,c[mode]||'',c.keys,c.text].join('\t'));
        for(const c of cases){
            const plain=(c[mode]||'').replace(/[.|]/g,'');
            if(plain.length>500 || plain.includes(c.text))throw Error('Cue contains target');
        }
        fs.writeFileSync(path.join(out,[split,kind,mode].join('-')+'.tsv'),lines.join('\n')+'\n');
    }
}
fs.writeFileSync(path.join(out,split+'-pairs.json'),JSON.stringify(stats,null,2)+'\n');
console.log(split,stats.results);
