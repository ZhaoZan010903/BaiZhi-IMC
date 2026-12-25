// Run tests/quality.cpp from each source tree. Package only authored tests.
// Held-out public articles, conversations and personal text stay outside.
'use strict';
const fs=require('node:fs');
const path=require('node:path');
const {execFileSync}=require('node:child_process');
const assert=require('node:assert/strict');
const args=process.argv.slice(2),current=args.at(-1)==='--093';
if(current) args.pop();
const [oldExe,oldLex,newExe,newLex,dest='build/writing-report']=args;
const [oldTag,newTag]=current?['092','093']:['091','092'];
const version=s=>s.split('').join('.');
if(!newLex) throw Error('Usage: node tools/typing-report.js previous-test-quality.exe previous.lex current-test-quality.exe current.lex [out] [--093]');
const sets=[
    ['使用示例','tests/examples/followups.tsv'],['同音词','tests/examples/senses.tsv'],
    ['整句变体','build/spelling-variants.tsv'],['独立短句','build/independent.tsv'],
    ['长文回放','build/typing-variants.tsv'],['验证题','tests/validation.tsv'],
    ['基础题','tests/quality.tsv'],['接续选字','tests/segments.tsv']
];
if(current) sets.splice(1,0,['简拼与语境','tests/examples/typing-093.tsv']);
const names={
    single:'单键选字',short:'同码换语境',writing:'办公短语',mixed:'长短混拼',spelling:'拼写与人名',
    sample:'日常示例',daily:'日常语境',work:'工作语境',
    abbr:'全简拼',abbrOne:'缩写一字',alt:'交替混拼',near_middle:'中间邻键',repeat_middle:'中间重键',
    sentence:'全拼',char:'单字',word:'词语',homophone:'同音词',multi:'跨句',prefix:'前缀',control:'干扰对照',
    Full:'全拼',Quarter:'四分之一简写',Alt:'交替混拼',Initials:'全简拼'
};
function run(exe,lex,file) {
    const text=execFileSync(exe,[lex,file,'--verbose'],{encoding:'utf8',maxBuffer:12*1024*1024});
    return text.split(/\r?\n/).filter(r=>r.includes('\t')).map(x=>x.split('\t'));
}
const rows=[];
for(const [label,filename] of sets) {
    const source=fs.readFileSync(filename,'utf8').split(/\r?\n/).filter(x=>x && !x.startsWith('#'));
    const before=run(oldExe,oldLex,filename),after=run(newExe,newLex,filename);
    assert.equal(source.length,before.length);assert.equal(source.length,after.length);
    for(let i=0;i<source.length;++i) {
        const [group,context,keys,target]=source[i].split('\t');
        function verify(parts) {
            const [tag,k,t,r,...items]=parts;
            assert.deepEqual([tag,k,t],[group,keys,target]);
            assert.equal(items.indexOf(target)+1,Number(r));
            assert.ok(items.length<=5);
            // A clock candidate reflects the time the two runs happened.
            // Preserve its position without presenting it as a regression.
            const fixed=items.map(s=>/^\d{1,2}:\d{2}(:\d{2})?$/.test(s)
                ?(s.split(':').length===3?'当前时分秒':'当前时分'):s);
            return [Number(r),fixed];
        }
        const [a,left]=verify(before[i]),[b,right]=verify(after[i]);
        const mode=names[group.replace(/^(long|regular)/,'')]||group;
        rows.push({label,group,mode,context,keys,target,a,b,left,right});
    }
    console.log(label,source.length);
}
const table=[`set\tgroup\tcontext\tkeys\ttarget\trank${oldTag}\trank${newTag}\titems${oldTag}\titems${newTag}`];
for(const r of rows) table.push([r.label,r.group,r.context,r.keys,r.target,r.a,r.b,r.left.join(' | '),r.right.join(' | ')].join('\t'));
const template=fs.readFileSync(path.join(__dirname,'typing-report.html'),'utf8');
const marker='/*RESULTS*/[]';
assert.equal(template.split(marker).length,2);
const html=template.replaceAll('PREVIOUS_VERSION',version(oldTag)).replaceAll('CURRENT_VERSION',version(newTag))
    .replaceAll('REPORT_TAG',newTag).replace('/*CURRENT*/false',String(current))
    .replace(marker,()=>JSON.stringify(rows).replaceAll('<','\\u003c'));
fs.mkdirSync(dest,{recursive:true});
fs.writeFileSync(path.join(dest,`results-${newTag}.tsv`),table.join('\n')+'\n');
fs.writeFileSync(path.join(dest,`BaiZhi-IMC-${version(newTag)}-Report.html`),html);
console.log({rows:rows.length,better:rows.filter(r=>r.b===1&&r.a!==1).length,worse:rows.filter(r=>r.a===1&&r.b!==1).length});
