// Audit evaluation data without using model scores. Run from the repository root.
// No generated file, training log or user input is read here.
'use strict';
const {readFileSync}=require('node:fs');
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

const sentences=new Set(),seen=new Set();
for(const file of ['tests/quality.tsv','tests/validation.tsv']) {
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
        }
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
for(const file of ['data/topics.tsv','data/conversation.tsv','data/dialogues.tsv','engine/predictions.tsv']) {
    for(const row of rows(file)) {
        const [a,b]=row.split('\t');
        const value=file.endsWith('predictions.tsv') ? a+b:b;
        assert(!sentences.has(value),'duplicate evaluation sentence in '+file+' '+value);
    }
}
console.log('PASS '+seen.size+' evaluation readings, '+sentences.size+' sentences outside the template space');
