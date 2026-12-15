// End-to-end check for the two-syllable cohort in 问题记录.md.
// node tests/spelling.js [--all] [engine.exe] [baizhi.lex]
'use strict';
const {readFileSync} = require('node:fs');
const {execFileSync} = require('node:child_process');
const all=process.argv[2]==='--all';
const [engine='build/engine.exe', lex='release/baizhi.lex'] = process.argv.slice(all?3:2);
const singles=new Set(), top=new Map();
for (const line of readFileSync('data/lexicon.tsv','utf8').split(/\r?\n/)) {
    const [py, text, n] = line.split('\t');
    if (!text || !n || !/^[a-z]+(?: [a-z]+)*$/.test(py)) continue;
    const code=py.replaceAll(' ','');
    if (!py.includes(' ')) singles.add(code);
    if (!top.has(code) || Number(n)>top.get(code).freq)
        top.set(code,{code,text,freq:Number(n),two:py.split(' ').length===2});
}
const rows=[...top.values()].filter(r=>!r.code.startsWith('v') &&
    (all || (r.two && !singles.has(r.code) && [...r.text].length===2)));
if (!rows.length) throw Error('No test cases');
let changes=0, lostInitial=0, missing=0;
for (let i=0;i<rows.length;) {
    // CreateProcess limits the combined Windows command line to 32K.
    let limit=i, bytes=0;
    while (limit<rows.length && bytes<28000 && limit-i<1300) bytes+=rows[limit++].code.length+1;
    const batch=rows.slice(i,limit);
    i=limit;
    const output=execFileSync(engine,[lex,...batch.map(r=>r.code)],{encoding:'utf8',windowsHide:true});
    const lines=output.trimEnd().split(/\r?\n/);
    if (lines.length!==batch.length) throw Error('Incomplete batch');
    lines.forEach((line,j)=>{
        const entry=batch[j], match=line.match(/^([a-z]+) \[([^\]]*)\]\s*(.*)$/);
        if (!match || match[1]!==entry.code || !match[3]) throw Error(line);
        const reading=match[2].replaceAll("'",'');
        if (reading!==entry.code) {
            if (changes<8) console.error(line);
            ++changes;
            if (reading===entry.code.slice(1)) ++lostInitial;
        }
        if (!match[3].trim().split(/\s+/).includes(entry.text)) ++missing;
    });
}
console.log({groups:rows.length,changes,lostInitial,topWordOffPage:missing});
// Homophones can change the order, but keep the strongest one on page one.
if (changes || missing) process.exitCode=1;
