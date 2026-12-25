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
const sentences=new Set(),validation=new Set(),seen=new Set(),mixedCases=[];
function perturb(keys,target,output=mixedCases) {
    const middle=Math.floor(keys.length/2), sound=keys[middle];
    const pos=Math.floor(sound.length/2), letter=sound[pos];
    const row=['qwertyuiop','asdfghjkl','zxcvbnm'].find(row=>row.includes(letter));
    const neighbor=row[row.indexOf(letter)+1]||row.at(-2);
    const replace=ch=>keys.map((s,i)=>i===middle?s.slice(0,pos)+ch+s.slice(pos+1):s).join('');
    const add=(group,code)=>output.push([group,'',code,target].join('\t'));
    add('sentence',keys.join(''));
    add('abbrOne',keys.map((s,i)=>i===middle?s[0]:s).join(''));
    add('alt',keys.map((s,i)=>i%2?s[0]:s).join(''));
    add('abbr',keys.map(s=>s[0]).join(''));
    add('repeat_middle',replace(letter+letter));
    add('near_middle',replace(neighbor));
}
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
            if(validation.has(target)) perturb(keys,target);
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
const independent=[];
for(const row of rows('tests/generalization.tsv')) {
    const [reading,target]=row.split('\t');
    const keys=reading.split(' ');
    assert(!sentences.has(target) && keys.length===target.length,'duplicate or misaligned target '+target);
    keys.forEach((key,i)=>assert(sounds.get(target[i])?.includes(key),row));
    sentences.add(target);
    validation.add(target);
    perturb(keys,target,independent);
}
const typed=[];
for(const row of rows('tests/typing.tsv')) {
    const [domain,reading,target]=row.split('\t');
    const keys=reading.split(' ');
    assert(!sentences.has(target) && keys.length===target.length,'duplicate or misaligned target '+target);
    keys.forEach((key,i)=>assert(sounds.get(target[i])?.includes(key),target[i]+' '+key+' in '+row));
    sentences.add(target);
    validation.add(target);
    // The long group includes inputs that exceeded the old composition limit.
    const size=domain==='extended'?'long':'regular';
    for(const [name,period] of [['Full',0],['Quarter',4],['Alt',2],['Initials',1]]) {
        const raw=keys.map((key,i)=>period && i%period===period-1 ? key[0]:key).join('');
        typed.push([size+name,'',raw,target].join('\t'));
    }
}
if(process.argv.includes('--mixed')) {
    mkdirSync('build',{recursive:true});
    // The same rows work with both versions. Only --verify applies the
    // 0.9.1 floors (top one, three and five) to each type of input.
    function emit(file,rows,count,minimum) {
        const header=Object.entries(minimum).map(([group,hits])=>
            ['# min',group,count,...hits].join(' '));
        assert.equal(rows.length,count*header.length);
        writeFileSync('build/'+file+'.tsv',[...header,...rows].join('\n')+'\n');
    }
    emit('spelling-variants',mixedCases,100,{
        sentence:[77,94,97], abbrOne:[66,84,86], alt:[39,52,59],
        abbr:[8,10,14], repeat_middle:[60,73,77], near_middle:[34,61,67]
    });
    emit('independent',independent,20,{
        sentence:[18,19,19], abbrOne:[14,17,18], alt:[9,13,14],
        abbr:[3,5,6], repeat_middle:[16,18,18], near_middle:[12,14,15]
    });
    console.log('build/independent.tsv  '+independent.length+' new variants');
    console.log('build/spelling-variants.tsv  '+mixedCases.length+' sentence variants');
    writeFileSync('build/typing-variants.tsv',typed.join('\n')+'\n');
    console.log('build/typing-variants.tsv  '+typed.length+' continuous inputs');
}

// Check every possible template combination, even those not drawn by the
// deterministic sampler. Walk only prefixes of the evaluation targets.
for(const source of ['data/phrasing.tsv','data/composition.tsv']) {
    const sets=new Map();
    for(const row of rows(source)) {
        if(row.includes('\t')) {
            const [name,words]=row.split('\t');
            sets.set(name,words.split(' '));
            continue;
        }
        const fields=row.split(' ').map(name=>sets.get(name)||[name]);
        for(const target of sentences) {
            const reaches=(index,rest)=>index===fields.length ? !rest :
                fields[index].some(word=>rest.startsWith(word) && reaches(index+1,rest.slice(word.length)));
            assert(!reaches(0,target),'template contains full evaluation sentence '+target+' in '+source+' '+row);
        }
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
