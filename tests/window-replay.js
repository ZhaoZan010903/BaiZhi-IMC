// Synthetic distance probe. Public examples only. The target is typed by
// Session one key at a time after confirmed fragments in a temporary profile.
'use strict';
const fs=require('node:fs');
const path=require('node:path');
const {execFileSync}=require('node:child_process');
const assert=require('node:assert/strict');
const [quality='build/test-quality.exe',lex='build/baizhi.lex',out='build/window-eval']=process.argv.slice(2);
const topics=[['乘法','除法'],['程序','触发'],['违规','处罚'],['火锅','出发']];
const fills=[0,8,31,127,249,398,498,499];
const cases=[];
for(const [cue,target] of topics) {
    for(const size of fills) {
        const parts=[cue+'.'];
        for(let left=size;left>0;left-=60) parts.push('龘'.repeat(Math.min(left,60))+'.');
        const line=parts.join('|');
        assert.equal(line.replace(/[.|]/g,'').length,size+cue.length);
        assert(!line.includes(target));
        cases.push(['fill'+size,line,'chufa',target].join('\t'));
    }
}
fs.mkdirSync(out,{recursive:true});
const input=path.join(out,'window.tsv');
fs.writeFileSync(input,cases.join('\n')+'\n','utf8');
const result=execFileSync(quality,[lex,input,'--replay'],{encoding:'utf8'}).trimEnd().split(/\r?\n/);
assert.equal(result.length,cases.length+fills.length);
const summary=['cue\tconfirmed\tfirst\ttarget\trank\tpage'];
for(const [i,line] of cases.entries()) {
    const [tag,,code,goal]=line.split('\t');
    const [name,raw,expected,k,...page]=result[i].split('\t');
    assert.deepEqual([name,raw,expected],[tag,code,goal]);
    assert(page.length);
    assert.equal(page.indexOf(goal)+1,Number(k));
    const cue=topics[Math.floor(i/fills.length)][0];
    const total=fills[i%fills.length]+cue.length;
    if(total===2 || (cue==='乘法' && total===500)) assert.equal(page[0],goal);
    if(total===501) assert.equal(page[0],'出发');
    summary.push([cue,total,page[0],goal,k,page.join(' | ')].join('\t'));
}
for(const tail of result.slice(cases.length)) assert(tail.endsWith(' partial=0'));
fs.writeFileSync(path.join(out,'positions.tsv'),summary.join('\n')+'\n','utf8');
console.log(summary.join('\n'));
