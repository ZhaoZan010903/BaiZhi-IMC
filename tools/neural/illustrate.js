// Build README illustrations from the two shipped neural tables and replay
// aggregates. Run at the repository root after compiling explain.cpp.
'use strict';
const fs=require('node:fs');
const assert=require('node:assert/strict');
const read=p=>JSON.parse(fs.readFileSync(p,'utf8'));
const v=read(process.argv[2] || 'build/measurements.json');
const stats=read('docs/replay-093.json');
const check=process.argv.includes('--check');
assert.equal(v.gates.length,128);
assert.equal(v.topics.length,4);
assert.equal(stats.split,'test');
const math=v.topics[3];
const blue='#1553df',ink='#142f54',muted='#506c93',teal='#067a70',line='#c6d9fa',white='#ffffff';
const str=s=>String(s).replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;');
const n=x=>Math.round(100*x)/100;
const rect=(x,y,w,h,r,fill=white,stroke='none',extras='')=>
    `<rect x="${n(x)}" y="${n(y)}" width="${n(w)}" height="${n(h)}" rx="${r}" fill="${fill}" stroke="${stroke}" ${extras}/>`;
const label=(x,y,s,size=22,color=ink,weight=500,anchor='start',extra='')=>
    `<text x="${n(x)}" y="${n(y)}" font-size="${size}" fill="${color}" font-weight="${weight}" text-anchor="${anchor}" ${extra}>${str(s)}</text>`;
const mid=(x,y,s,size,color,weight,extra)=>label(x,y,s,size,color,weight,'middle',extra);
const num=(x,y,s,size=22,color=ink,anchor='middle')=>label(x,y,s,size,color,600,anchor,'class="num"');
const path=(d,color,width=2,attrs='')=>`<path d="${d}" stroke="${color}" stroke-width="${width}" fill="none" stroke-linecap="round" ${attrs}/>`;
function flow(d,delay=0,other=false) {
    const color=other?teal:blue,tone=other?'#82cfc3':'#94b8fa';
    return path(d,tone,2.8,`marker-end="url(#${other?'green':'blue'})"`)+
        path(d,color,3.3,`class="flow" pathLength="100" style="animation-delay:${delay}s"`);
}
const pulse=(x,y,w,h,r,delay=0,color=blue)=>rect(x,y,w,h,r,'none',color,
    `stroke-width="2.8" class="pulse" style="animation-delay:${delay}s"`);
const mix=(a,b,f)=>'#'+a.map((s,i)=>Math.round(s+(b[i]-s)*Math.min(1,Math.max(0,f))).toString(16).padStart(2,'0')).join('');
function draw(file,height,kicker,title,description,body) {
    const s=`<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1200 ${height}" width="1200" height="${height}" role="img" aria-labelledby="title desc" lang="zh-CN">
<title id="title">${str(title)}</title>
<desc id="desc">${str(description)}</desc>
<defs>
  <linearGradient id="paper" x2="1" y2=".25"><stop stop-color="#f5f9ff"/><stop offset="1" stop-color="#eaf2ff"/></linearGradient>
  <marker id="blue" viewBox="0 0 10 10" markerWidth="5.5" markerHeight="5.5" refX="8" refY="5" orient="auto"><path d="M0 0L10 5 0 10Z" fill="#729ff2"/></marker>
  <marker id="green" viewBox="0 0 10 10" markerWidth="5.5" markerHeight="5.5" refX="8" refY="5" orient="auto"><path d="M0 0L10 5 0 10Z" fill="#4fb3a3"/></marker>
  <style>
    text{font-family:"Microsoft YaHei UI","Microsoft YaHei","PingFang SC","Noto Sans CJK SC",sans-serif}
    .num{font-family:Consolas,"SFMono-Regular","Liberation Mono",monospace;font-variant-numeric:tabular-nums}
    .flow,.pulse{opacity:0}
    @media (prefers-reduced-motion:no-preference){
      .flow{stroke-dasharray:15 150;animation:move 6.8s ease-in-out infinite}
      .pulse{animation:light 6.8s ease-in-out infinite}
      @keyframes move{0%{stroke-dashoffset:16;opacity:0}4%{opacity:1}19%{opacity:1}24%,100%{stroke-dashoffset:-100;opacity:0}}
      @keyframes light{0%,24%,100%{opacity:0}6%,18%{opacity:.9}}
    }
  </style>
</defs>
${rect(0,0,1200,height,26,'url(#paper)')}
${label(42,58,title,31,ink,700)}
${num(1156,55,kicker,19,blue,'end')}
${body.join('\n')}
</svg>
`;
    const out='docs/'+file+'-093.svg';
    if(check)assert.equal(fs.readFileSync(out,'utf8'),s,'outdated '+out);
    else fs.writeFileSync(out,s,'utf8');
    console.log((check?'Verified ':'Wrote ')+out);
}

{
    const a=[rect(30,87,1140,326,18)];
    const x=[141,370,600,830,1059];
    for(const [i,key] of [...'wxzby'].entries()) {
        const center=x[i],focus=i===2;
        a.push(rect(center-75,114,150,58,12,focus?blue:'#edf4ff'),
               num(center,152,key,32,focus?white:blue));
        if(i<2) a.push(mid(center,245,'我现'[i],39,ink,600));
        if(i>2) a.push(mid(center,245,i===3?'不':'用',36,'#7c91b3',500));
    }
    a.push(flow('M179 231H322',0),flow('M405 231L519 260',1.2),
           flow('M984 143H915',0,true),flow('M755 143H685',1.2,true),
           flow('M600 174V211',2.4),
           rect(68,287,381,87,14,'#eef4ff'),rect(751,287,381,87,14,'#e6f8f4'),
           mid(258,321,'左路 GRU  ·  128 维',23,blue,700),mid(258,353,'上文和候选前缀「我现」',21,ink),
           mid(941,321,'右路 GRU  ·  128 维',23,teal,700),mid(941,353,'倒着读按键  y → b → z',21,ink),
           flow('M450 331H524',2),flow('M750 331H676',2,true),
           rect(534,221,132,153,18,'#e8f0ff',line),
           mid(600,282,'在',48,blue,700),mid(600,334,'zài',25,blue,600),
           pulse(534,221,132,153,18,3.5),
           mid(600,457,'试算「我现在不用」的第三个字时，右路只看你已经敲出的拼音。',23,muted));
    draw('reader',493,'01  /  READER','同一个 z，左右两边怎样提供线索？',
         '沿着我现在不用这条候选路径，左侧按顺序读我、现，右侧逆序读 y、b、z。两路独立 GRU 在当前位置融合。',a);
}

{
    const [old,r,z,c,h]=v.gates[0];
    const val=x=>(x<0?'−':'')+Math.abs(x).toFixed(4);
    for(const [a,b,d,e,f] of v.gates) {
        assert(b>=0 && b<=1 && d>=0 && d<=1);
        assert(Math.abs(a*d+(1-d)*e-f)<.00001);
    }
    const a=[rect(30,88,1140,342,18),
        label(62,131,'左路读入「现」时',23,ink,600),
        mid(625,130,'128 个分量，每个小格代表一维',20,muted),
        mid(1060,131,'第 1 维',20,muted,600)];
    const names=['旧状态 h','重置门 r','更新门 z','候选态 n','新状态 h′'];
    for(let i=0;i<5;i++) {
        const y=154+i*53,gate=i===1||i===2;
        a.push(label(61,y+25,names[i],22,i===4?blue:ink,600));
        for(let j=0;j<128;j++) {
            const value=v.gates[j][i];
            const dark=value<0?[0,145,130]:[27,86,224];
            a.push(rect(225+6*j,y,5.2,33,1,mix([236,243,255],dark,Math.abs(value))));
        }
        a.push(num(1060,y+25,val(v.gates[0][i]),23,gate?muted:(v.gates[0][i]<0?teal:blue)));
        a.push(pulse(1010,y-5,101,45,8,i*1.02));
    }
    a.push(rect(219,147,17,259,5,'none',ink,'stroke-width="1.5"'),
           num(600,484,`${val(z)} × ${val(old)} + ${val(1-z)} × (${val(c)}) ≈ ${val(h)}`,29,blue),
           mid(600,534,'蓝色为正，青色为负。颜色越深，绝对值越大。两个门的取值都在 0 和 1 之间。',20,muted));
    draw('reader-gates',575,'02  /  GRU','门控循环单元如何更新记忆？',
         `左侧 GRU 的第一个分量，旧值 ${val(old)}，重置门 ${val(r)}，更新门 ${val(z)}，候选态 ${val(c)}，新值 ${val(h)}。五行色块来自实际权重。`,a);
}

{
    const a=[rect(30,88,1140,222,18),
        label(56,127,'最近 500 个已确认汉字',22,blue,700),
        label(848,127,'本次已输入的读音',22,teal,700),
        label(56,176,'距光标',20,muted),label(56,239,'例子',20,muted)];
    const spans=['1','2','3–8','9–32','33–128','129–500'];
    const cells=['法','乘','空','空','空','空','chu','fa'];
    for(let i=0;i<8;i++) {
        const x=i<6?191+111*i:925+144*(i-6),last=i>=6;
        a.push(mid(x,176,last?'音节 '+(i-5):spans[i],19,muted,500),
               rect(x-(last?61:49),196,last?122:98,66,12,last?'#def6f2':i<2?'#e1ecff':'#f2f6fd'),
               mid(x,239,cells[i],last?27:i<2?30:20,last?teal:i<2?blue:'#6880a3',600),
               pulse(x-(last?61:49),196,last?122:98,66,12,.18*i,last?teal:blue));
    }
    a.push(mid(481,294,'六个位置，每个位置 96 维',19,muted),
           mid(996,294,'最多 48 个位置',19,muted),
           flow('M480 313V340',1.4),flow('M996 313V340',1.4,true),
           rect(30,349,1140,120,18,'#173f91'),
           label(60,399,'重复 4 层',25,white,700),label(60,437,'每层 4 个头',21,'#c3ddff'),
           rect(245,369,401,80,12,'#2457ae'),
           mid(445,401,'归一化 → 自注意力 → 残差相加',21,white,600),
           mid(445,431,'每个头 24 维，拼回 96 维',18,'#d4ebff'),
           path('M663 410h42m-10-9 10 9-10 9','#a6efdd',2.5),
           rect(726,369,412,80,12,'#2457ae'),
           mid(932,401,'归一化 → 前馈网络 → 残差相加',21,white,600),
           mid(932,431,'96 → 192 → SiLU → 96',19,'#d4ebff'),
           mid(600,519,'这里只有「乘法」两个历史字。空段保留位置向量，读音位置负责给候选字打分。',21,muted));
    draw('listener',558,'03  /  TRANSFORMER','打完「乘法」，再敲 chu 和 fa',
        '最近 500 字依距离汇总成六个 96 维向量，与本次读音拼接。乘法的法落在第一段，乘落在第二段。四层 Transformer 每层四个 24 维注意力头。',a);
}

{
    const labels=['法','乘','段 3','段 4','段 5','段 6','chu','fa'];
    const a=[rect(30,88,1140,387,18),
        label(61,137,'第 4 层',22,ink,700),mid(511,128,'六个历史位置',20,blue,600),
        mid(994,128,'两个读音位置',20,teal,600)];
    labels.forEach((name,i)=>a.push(mid(210+119*i,171,name,22,i<6?ink:teal,600)));
    math.chu.forEach((row,i)=>{
        assert.equal(row.length,8);
        assert(Math.abs(row.reduce((a,b)=>a+b)-1)<.00001);
        const y=188+i*67;
        a.push(mid(95,y+37,'头 '+(i+1),21,ink,600));
        row.forEach((p,j)=>{
            const x=210+j*119,d=Math.sqrt(p/.72);
            const color=mix([240,246,255],[21,78,211],d);
            a.push(rect(x-55,y,110,58,8,color),
                   num(x,y+37,(100*p).toFixed(1)+'%',22,d>.60?white:ink));
        });
        const j=row.indexOf(Math.max(...row));
        a.push(pulse(210+j*119-56,y-1,112,60,9,i*1.67,teal));
    });
    a.push(mid(600,523,'每一行加起来约为 100%。这是 chu 从各位置取信息的比例，不能当作某个字的命中率。',21,muted));
    draw('attention',563,'04  /  ATTENTION','轮到 chu，四个注意力头各看哪里？',
        '上文为乘法加句号，按键拆为 chu、fa。第四层中 chu 这一行的权重由导出的实际模型复算。四个头的分布不同，第三到第六段保留了空段的位置向量。',a);
}

{
    const samples=fs.readFileSync('docs/results-093.tsv','utf8').split(/\r?\n/).map(x=>x.split('\t'));
    const replay=samples.find(row=>row[1]==='sample' && row[2]==='乘法.' && row[3]==='chufa');
    assert(replay && replay[6]==='1');
    const front=replay[8].split(' | ').slice(0,4);
    const terms=['出发','触发','处罚','除法'];
    const ordered=math.scores[1].map(([gru,att,total],index)=>{
        assert(Math.abs(.65*gru+.35*att-total)<.0001);
        return {term:terms[index],total};
    }).sort((a,b)=>b.total-a.total);
    assert.equal(front[0],'除法');
    assert.equal(ordered[0].term,'出发');
    const a=[rect(30,88,490,337,18),rect(680,88,490,337,18),
        label(56,135,'只取两路网络的分数',24,ink,700),
        label(707,135,'完整引擎的候选栏',24,ink,700),
        mid(600,188,'词典',20,muted,600),mid(600,220,'词语关联',20,muted,600),
        mid(600,252,'同音消歧',20,muted,600),flow('M535 283H665',1.5),
        mid(600,340,'偏好保护',20,muted,600)];
    for(let i=0;i<4;++i) {
        const y=158+i*64;
        const {term,total}=ordered[i];
        const theme=term==='除法'?teal:term==='出发'?blue:muted;
        a.push(rect(52,y,446,54,10,term==='除法'?'#e5f8f3':term==='出发'?'#e9f1ff':'#f5f8fe'),
               num(80,y+35,i+1,20,muted),label(112,y+36,term,25,theme,700),
               num(467,y+36,total.toFixed(2),23,theme,'end'));
        const k=front[i];
        assert(terms.includes(k));
        const color=k==='除法'?teal:k==='出发'?blue:muted;
        a.push(rect(702,y,446,54,10,k==='除法'?'#e5f8f3':k==='出发'?'#e9f1ff':'#f5f8fe'),
               num(735,y+35,i+1,20,muted),label(768,y+36,k,25,color,700));
        if(term==='除法') a.push(pulse(52,y,446,54,10,0,teal));
        if(k==='除法') a.push(pulse(702,y,446,54,10,3.3,teal),label(1117,y+34,'首选',20,teal,700,'end'));
    }
    a.push(mid(600,475,'左边只比较四个词的神经分，分数越大越靠前。右边是确认「乘法。」再敲 chufa 的实际前四项。',20,muted));
    draw('fusion',512,'05  /  RANKING','网络最看好「出发」，白纸为什么选了「除法」？',
         '把四个候选放进两套网络试算时，出发领先。完整引擎同时参考词典、语境关联与用户规则，这次实际首选为除法。',a);
}

{
    const groups=[
        ['普通词语简拼',stats.ordinary['letters-cue'],512],
        ['单字母选字',stats.ordinary['one-cue'],512],
        ['每四字简写一字',stats.complete.groups.Quarter,2304],
        ['全拼与首字母交替',stats.complete.groups.Alt,2304],
        ['整句全用首字母',stats.complete.groups.Initials,2304],
        ['整句全拼',stats.complete.groups.Full,2304]
    ];
    const a=[rect(30,87,1140,455,18),
        label(62,134,'输入方式',20,muted,600),
        rect(320,118,24,12,4,'#9cb9ee'),num(356,132,'0.9.2',20,muted,'start'),
        rect(466,118,24,12,4,blue),num(501,132,'0.9.3',20,blue,'start'),
        mid(912,134,'首选命中次数',20,muted,600),mid(1080,134,'新版占比',20,muted,600)];
    for(let i=0;i<groups.length;i++) {
        const [labelText,row,n]=groups[i],y=167+i*62;
        const b=row.before.first,t=row.after.first;
        assert.equal(n,row.n||stats.complete.sentences);
        a.push(label(62,y+23,labelText,22,ink,600),
               rect(320,y,450,12,4,'#eff4fc'),rect(320,y+19,450,12,4,'#eff4fc'),
               rect(320,y,450*b/n,12,4,'#9cb9ee'),rect(320,y+19,450*t/n,12,4,blue),
               num(910,y+23,b+' → '+t,21,ink),num(1080,y+23,(t*100/n).toFixed(1)+'%',23,blue),
               pulse(1031,y-6,98,43,9,i*1.13));
    }
    a.push(mid(600,592,'前两行各 512 次，给定上文。后四行各 2,304 句，从空白会话开始，整句逐字一致才算命中。',20,muted));
    draw('replay',627,'06  /  REPLAY','用同一批按键比较两个版本',
         '一个词只打首字母时，512 次首选从 206 增至 326。整句全部简拼时，2304 句从 17 增至 173。全拼整句仍为 1228。',a);
}
