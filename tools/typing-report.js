// Run tests/quality.cpp from each source tree. Package only authored tests.
// Held-out public articles, conversations and personal text stay outside.
'use strict';
const fs=require('node:fs');
const path=require('node:path');
const {execFileSync}=require('node:child_process');
const assert=require('node:assert/strict');
const args=process.argv.slice(2),current=args.at(-1)==='--093';
if(current) args.pop();
const metricIndex=args.indexOf('--metrics');
let metrics;
if(metricIndex>=0) {
    assert(metricIndex+1<args.length,'Provide the comparison JSON after --metrics');
    metrics=args.splice(metricIndex,2)[1];
}
const [oldExe,oldLex,newExe,newLex,dest='build/writing-report']=args;
const [oldTag,newTag]=current?['092','093']:['091','092'];
const version=s=>s.split('').join('.');
if(!newLex) throw Error('Usage: node tools/typing-report.js previous-test-quality.exe previous.lex current-test-quality.exe current.lex [out] [--metrics comparison.json] [--093]');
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
// The public-corpus replay contains real conversations. Render only numeric
// aggregates from the two matched runs. Never embed individual corpus rows.
function totals(file) {
    if(!file)return '';
    assert(current,'Aggregate comparison requires --093');
    const snapshot=JSON.parse(fs.readFileSync(file,'utf8'));
    assert.equal(snapshot.split,'test');
    const section=snapshot.complete;
    const number=x=>{assert(Number.isSafeInteger(x) && x>=0);return x.toLocaleString('en-US');};
    const rate=(value,n)=>{
        assert(Number.isSafeInteger(value) && Number.isSafeInteger(n) && value>=0 && value<=n && n>0);
        return (100*value/n).toFixed(1)+'%';
    };
    const row=(title,n,r)=>{
        const score=(item,k)=>rate(item[k],n);
        assert.equal(r.after.first-r.before.first,r.gained-r.lost);
        return `<tr><th scope="row">${title}</th><td>${number(n)}</td><td>${score(r.before,'first')}</td><td><strong>${score(r.after,'first')}</strong></td><td>${score(r.after,'top5')}</td></tr>`;
    };
    const start='<table><thead><tr><th scope="col">拼法</th><th scope="col">样本</th><th scope="col">旧首选</th><th scope="col">新首选</th><th scope="col">新前五</th></tr></thead><tbody>';
    const phrase=snapshot.paired['letters-cue'];
    return `<details class="measure"><summary>公开语料实测　·　${number(section.sentences)} 句、四种拼法</summary>
<p>同一组句子，每句从空白上文开始。全句逐字一致才算命中。旧版为 0.9.2，新版为 0.9.3。</p>
${start}
${row('全拼',section.sentences,section.groups.Full)}
${row('每四字简写一字',section.sentences,section.groups.Quarter)}
${row('隔字简写',section.sentences,section.groups.Alt)}
${row('全用首字母',section.sentences,section.groups.Initials)}
</tbody></table>
<p>下面改为逐词确认，先输入上文。普通抽词每轮最多取一个词。同码组选用相同按键、不同目标的两段对话，查看两次能否分别选对。</p>
${start}
${row('全拼词语',snapshot.ordinary['full-cue'].n,snapshot.ordinary['full-cue'])}
${row('简拼词语',snapshot.ordinary['letters-cue'].n,snapshot.ordinary['letters-cue'])}
${row('单字母选字',snapshot.ordinary['one-cue'].n,snapshot.ordinary['one-cue'])}
${row('同码简拼',phrase.n,phrase)}
</tbody></table>
<p>同码简拼共 ${number(phrase.n/2)} 对，两次首选都正确的从 ${number(phrase.before.both)} 对增至 ${number(phrase.after.both)} 对。各组材料可能重叠，不能相加估算日常准确率。</p>
<p>下方可以搜索项目自编的案例。公开语料仅展示汇总，示例没有纳入上方分母。</p></details>`;
}
const template=fs.readFileSync(path.join(__dirname,'typing-report.html'),'utf8');
const marker='/*RESULTS*/[]';
assert.equal(template.split(marker).length,2);
const html=template.replaceAll('PREVIOUS_VERSION',version(oldTag)).replaceAll('CURRENT_VERSION',version(newTag))
    .replaceAll('REPORT_TAG',newTag).replace('/*CURRENT*/false',String(current))
    .replace('<!--REPLAY_TOTALS-->',()=>totals(metrics))
    .replace(marker,()=>JSON.stringify(rows).replaceAll('<','\\u003c'));
fs.mkdirSync(dest,{recursive:true});
fs.writeFileSync(path.join(dest,`results-${newTag}.tsv`),table.join('\n')+'\n');
fs.writeFileSync(path.join(dest,`BaiZhi-IMC-${version(newTag)}-Report.html`),html);
console.log({rows:rows.length,better:rows.filter(r=>r.b===1&&r.a!==1).length,worse:rows.filter(r=>r.a===1&&r.b!==1).length});
