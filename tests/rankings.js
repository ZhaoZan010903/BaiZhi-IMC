// Invoked from tools/Compare.ps1. Both versions receive the same test source.
// Save both hits and misses so a net increase cannot hide lost first choices.
'use strict';
const assert=require('node:assert/strict');
const {execFileSync}=require('node:child_process');
const {readFileSync,writeFileSync}=require('node:fs');
const [oldExe,oldLex,newExe,newLex,version,output]=process.argv.slice(2);
assert(output && version,'expected two executable/dictionary pairs, version and TSV destination');
const report=[['set','group','context','keys','target','rank_0.8.3','rank_'+version,'first_0.8.3','first_'+version]];
function evaluate(exe,lex,file,questions) {
    const log=execFileSync(exe,[lex,file,'--verbose'],{encoding:'utf8',windowsHide:true});
    const rows=log.split(/\r?\n/).filter(Boolean);
    console.log(rows.filter(line=>!line.includes('\t')).join('\n'));
    const results=rows.filter(line=>line.includes('\t')).map(line=>line.split('\t'));
    assert.equal(results.length,questions.length,'incomplete replay of '+file);
    return results.map(([group,keys,target,rank,...items],i)=>{
        const [expected,,code,text]=questions[i];
        assert.deepEqual([group,keys,target],[expected,code,text],'task changed at '+file+' #'+(i+1));
        assert.equal(Number(rank),items.indexOf(target)+1,'inconsistent rank at '+file+' #'+(i+1));
        return {rank:Number(rank),first:items[0]||''};
    });
}
for(const file of ['tests/quality.tsv','tests/validation.tsv','tests/segments.tsv','build/segment-validation.tsv']) {
    const questions=readFileSync(file,'utf8').split(/\r?\n/).filter(s=>s&&!s.startsWith('#')).map(s=>s.split('\t'));
    console.log(file+' (0.8.3 then '+version+')');
    const a=evaluate(oldExe,oldLex,file,questions),b=evaluate(newExe,newLex,file,questions);
    const changes=new Map();
    for(const [i,row] of questions.entries()) {
        const key=row[0];
        if(!changes.has(key)) changes.set(key,{both:0,gained:0,lost:0,neither:0});
        const first=a[i].rank===1,now=b[i].rank===1;
        const result=first ? (now?'both':'lost') : (now?'gained':'neither');
        ++changes.get(key)[result];
        report.push([file,...row,a[i].rank,b[i].rank,a[i].first,b[i].first]);
    }
    for(const [group,count] of changes) console.log(group,'top1',count);
}
writeFileSync(output,report.map(row=>row.join('\t')+'\n').join(''));
console.log(report.length-1,'paired outcomes saved in',output);
