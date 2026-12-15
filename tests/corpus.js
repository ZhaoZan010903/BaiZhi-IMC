// Audit evaluation data without using model scores. Run from the repository root.
// No generated file, training log or user input is read here.
'use strict';
const {readFileSync,writeFileSync,mkdirSync}=require('node:fs');
const assert=require('node:assert/strict');
function rows(name) {
    return readFileSync(name,'utf8').split(/\r?\n/).filter(s=>s && !s.startsWith('#'));
}
const sounds=new Map();
for(const row of rows('data/lexicon.tsv')) {
    const [reading,word]=row.split('\t');
    if(word.length!==1) continue;
    if(!sounds.has(word)) sounds.set(word,[]);
    sounds.get(word).push(reading);
}
function matches(target,code,mixed) {
    let positions=new Set([0]);
    for(const ch of target) {
        const next=new Set();
        for(let p of positions) {
            if(p && code[p]==="'") ++p;
            for(const sound of sounds.get(ch) || []) {
                if(code.startsWith(sound,p)) next.add(p+sound.length);
                if(mixed && sound[0]===code[p]) next.add(p+1);
            }
        }
        positions=next;
    }
    return positions.has(code.length);
}

function splitKeys(target,code) {
    // Preserve the actual recorded pronunciation, including polyphonic
    // characters. Split at every character to avoid selecting easier cases.
    function match(i,offset) {
        if(i===target.length) return offset===code.length ? []:null;
        for(const reading of sounds.get(target[i])) {
            if(!code.startsWith(reading,offset)) continue;
            const rest=match(i+1,offset+reading.length);
            if(rest) return [reading,...rest];
        }
        return null;
    }
    return match(0,0);
}
const sentences=new Set(),validation=new Set(),seen=new Set();
for(const file of ['tests/quality.tsv','tests/validation.tsv','tests/segments.tsv']) {
    const parts=new Set();
    for(const row of rows(file)) {
        const fields=row.split('\t');
        assert.equal(fields.length,4,row);
        const [group,prompt,code,target]=fields;
        const id=fields.slice(1).join('\t');
        assert(!seen.has(id),'duplicate evaluation row '+row);
        seen.add(id);
        assert(matches(target,code,group==='prefix'),'unreachable pronunciation '+row);
        if(group==='sentence') {
            assert(!prompt && !sentences.has(target),'invalid sentence '+row);
            sentences.add(target);
            if(file==='tests/validation.tsv') validation.add(target);
            const keys=splitKeys(target,code);
            assert(keys,row);
            for(let i=1;i<target.length;++i) parts.add(['char',target.slice(0,i),keys[i],target[i]].join('\t'));
        }
    }
    if(parts.size && process.argv.includes('--split')) {
        mkdirSync('build',{recursive:true});
        const path=file.replace('tests/','build/segment-');
        writeFileSync(path,Array.from(parts).join('\n')+'\n');
        console.log(path+'  '+parts.size+' unique next-character tasks');
    }
}

// Check every possible template combination, even those not drawn by the
// deterministic sampler. Walk only prefixes of the evaluation targets.
const sets=new Map();
for(const row of rows('data/phrasing.tsv')) {
    if(row.includes('\t')) {
        const [name,words]=row.split('\t');
        sets.set(name,words.split(' '));
        continue;
    }
    const fields=row.split(' ').map(name=>sets.get(name)||[name]);
    for(const target of sentences) {
        const reaches=(index,rest)=>index===fields.length ? !rest :
            fields[index].some(word=>rest.startsWith(word) && reaches(index+1,rest.slice(word.length)));
        assert(!reaches(0,target),'template contains full evaluation sentence '+target+' in '+row);
    }
}
for(const file of ['data/topics.tsv','data/trends.tsv','data/terms.tsv','data/conversation.tsv','data/dialogues.tsv','engine/predictions.tsv']) {
    for(const row of rows(file)) {
        const [a,b,c]=row.split('\t');
        const value=file.endsWith('predictions.tsv') ? a+b : file.endsWith('terms.tsv') ? c : b;
        assert(!sentences.has(value),'duplicate evaluation sentence in '+file+' '+value);
    }
}
// Topic headers contain examples that rows() normally skips as comments.
for(const row of readFileSync('data/topics.tsv','utf8').split(/\r?\n/)) {
    if(!row.startsWith('#@')) continue;
    for(const cue of row.split('\t')[1].split(' '))
        assert(!sentences.has(cue),'topic cue matches an evaluation sentence: '+cue);
}
// Whole sentences already present in the shared dictionary would count as
// retrieval rather than composition. Report these separately in development.
const direct=new Set();
for(const row of rows('data/lexicon.tsv')) {
    const word=row.split('\t')[1];
    if(!sentences.has(word)) continue;
    assert(!validation.has(word),'whole validation target in base lexicon: '+word);
    direct.add(word);
}
console.log('Whole-sentence entries in base lexicon:',direct.size,'development, 0 validation');
console.log('PASS '+seen.size+' evaluation readings, '+sentences.size+' sentences outside the template space');
