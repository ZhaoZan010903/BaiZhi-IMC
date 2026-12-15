// Builds the offline stroke templates. Only the build host downloads data.
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const zlib = require('node:zlib');
const crypto = require('node:crypto');
const {execFileSync} = require('node:child_process');
const version = '2.0.1';
const name = 'hanzi-writer-data-' + version + '.tgz';
const url = 'https://registry.npmjs.org/hanzi-writer-data/-/' + name;
const expected = '72baf3d82b114e60d6e40ea05f24d2262a05cd39d544e2f322ba2fceb7beff15';
const build = path.resolve(__dirname, '../../build/android');
const cache = path.join(build, 'ink');
const assets = path.join(build, 'assets-v2');
fs.mkdirSync(cache, {recursive:true});
fs.mkdirSync(assets, {recursive:true});
const source = path.join(cache, name);
if (!fs.existsSync(source)) {
    const tmp = source + '.tmp';
    execFileSync('curl', ['-q','-fsSL','--retry','2','--max-time','180',url,'-o',tmp], {stdio:'inherit'});
    if (sha(fs.readFileSync(tmp)) !== expected) throw Error('Bad hanzi-writer-data download');
    fs.renameSync(tmp, source);
}
function sha(data) {return crypto.createHash('sha256').update(data).digest('hex');}
const tgz = fs.readFileSync(source);
if (sha(tgz) !== expected) throw Error('Invalid hanzi-writer-data SHA-256: ' + source);
const raw = zlib.gunzipSync(tgz, {maxOutputLength: 64<<20});

// GB2312 level one is a weak tie breaker, never a restriction on recognition.
const common = new Set();
const decoder = new TextDecoder('gb18030');
for (let a=0xb0; a<=0xd7; a++) for (let b=0xa1; b<=(a===0xd7?0xf9:0xfe); b++)
    common.add(decoder.decode(Uint8Array.of(a,b)));

// Match InkRecognizer's touch sampling. Preserve relative aspect ratios for
// nearly flat glyphs. Remove part of the typeface's upward bias in horizontals.
function sample(strokes) {
    const points = strokes.flat();
    const xs = points.map(p=>p[0]), ys = points.map(p=>p[1]);
    const x0=Math.min(...xs), x1=Math.max(...xs), y0=Math.min(...ys), y1=Math.max(...ys);
    const w=x1-x0, h=y1-y0, size=Math.max(w,h);
    const sx=255/(.65*w+.35*size), sy=255/(.65*h+.35*size);
    if (!size) throw Error('Invalid bounding box');
    return strokes.map(stroke=>{
        const line = stroke.map(([x,y])=>[(x-(x0+x1)/2)*sx+127.5,(y-(y0+y1)/2)*sy+127.5]);
        const len=[0];
        for (let i=1;i<line.length;i++) len.push(len[i-1]+Math.hypot(line[i][0]-line[i-1][0],line[i][1]-line[i-1][1]));
        let samples=[];
        for (let k=0,i=1;k<5;k++) {
            const d=len[len.length-1]*k/4;
            while (i<len.length-1 && len[i]<d) i++;
            const ratio=(d-len[i-1])/(len[i]-len[i-1]) || 0;
            samples.push(line[i-1].map((v,j)=>Math.round(v+ratio*((line[i]||line[i-1])[j]-v))));
        }
        return samples;
    });
}

// A normalized spatial histogram of horizontal, falling, vertical and rising
// edges. Trilinear votes tolerate small shifts and changes of writing angle.
function histogram(lines) {
    const v=new Array(3*3*4).fill(0);
    for(const line of lines) for(let i=1;i<line.length;i++) {
        const [x,y]=line[i-1], [u,w]=line[i], dx=u-x, dy=w-y;
        const angle=(Math.atan2(dy,dx)*4/Math.PI+4)%4, dir=Math.floor(angle);
        const weight=Math.max(3,Math.hypot(dx,dy));
        const px=Math.min(1.99999,(x+u)/255), py=Math.min(1.99999,(y+w)/255);
        const ax=Math.floor(px), ay=Math.floor(py);
        for (let j=ay;j<=ay+1;j++) for(let k=ax;k<=ax+1;k++) {
            const vote=(1-Math.abs(px-k))*(1-Math.abs(py-j))*weight, base=(3*j+k)*4;
            v[base+dir]+=vote*(1-(angle-dir));
            v[base+(dir+1)%4]+=vote*(angle-dir);
        }
    }
    const scale=127/Math.hypot(...v);
    return v.map(n=>Math.round(n*scale));
}

function compile(ch, data) {
    const rawStrokes = data.medians.map(s=>s.map(([x,y])=>[x, -y+0.06*x]));
    const strokes = sample(rawStrokes);
    if (strokes.length<1 || strokes.length>40 || !strokes.flat(2).every(n=>Number.isInteger(n) && n>=0 && n<=255))
        throw Error('Bad outline for '+ch);
    const code = ch.charCodeAt(0);
    return Buffer.from([code>>8, code&255, common.has(ch)?1:0, strokes.length, ...histogram(strokes), ...strokes.flat(2)]);
}

// Read only known regular entries from this pinned archive in memory. In
// particular, never unpack arbitrary tar filenames onto the host filesystem.
const templates=[];
const licenses = new Map([['package/ARPHICPL.TXT','ARPHICPL.TXT'],
    ['package/APL/zh_CN.UTF-8/ARPHICPL.TXT','ARPHICPL-zh-CN.txt']]);
const chars=new Set();
for (let pos=0;pos+512<=raw.length;) {
    const file=raw.toString('utf8',pos,pos+100).split('\0')[0];
    if (!file) break;
    const n=parseInt(raw.toString('ascii',pos+124,pos+136),8);
    if (!Number.isInteger(n) || n<0 || pos+512+n>raw.length) throw Error('Bad archive length');
    const type=raw[pos+156];
    pos+=512;
    const value=raw.subarray(pos,pos+n);
    pos+=Math.ceil(n/512)*512;
    if (type!==48 && type!==0) continue;
    if (licenses.has(file)) {
        fs.writeFileSync(path.join(assets,licenses.get(file)),value);
        licenses.delete(file);
    } else if (/^package\/[^\uD800-\uDFFF]\.json$/.test(file)) {
        const ch=file[8];
        if (chars.has(ch)) throw Error('Duplicate character '+ch);
        chars.add(ch);
        templates.push(compile(ch,JSON.parse(value.toString('utf8'))));
    }
}
if (licenses.size || templates.length!==9574) throw Error('Missing licenses or incomplete character table');
templates.sort((a,b)=>a[3]-b[3] || a.readUInt16BE()-b.readUInt16BE());
const payload=Buffer.concat(templates);
const notice=Buffer.from([
    'BaiZhi handwriting data. Copyright (C) 1999 Arphic Technology Co., Ltd.',
    'Derived from Make Me a Hanzi via hanzi-writer-data '+version+'.',
    'Modified 2026-12-13 by BaiZhi IMC: normalized and resampled stroke medians,',
    'computed spatial direction features, added common character flags and converted to BZI1.',
    'This modified data is freely redistributable under the Arphic Public License.',
    'No warranty. See ARPHICPL.TXT in the same directory. Original archive:',
    url, 'SHA-256 '+expected, ''
].join('\n'));
function crc32(data) {
    let c=-1;
    for (const b of data) {
        c^=b;
        for(let j=0;j<8;j++) c=(c>>>1) ^ (c&1?0xedb88320:0);
    }
    return (~c)>>>0;
}
const header=Buffer.alloc(16);
header.write('BZI1');
header.writeUInt16BE(notice.length,4);
header.writeUInt16BE(templates.length,6);
header.writeUInt32BE(payload.length,8);
header.writeUInt32BE(crc32(payload),12);
const model=Buffer.concat([header,notice,payload]);
fs.writeFileSync(path.join(assets,'NOTICE-ink.txt'),notice);
fs.writeFileSync(path.join(assets,'ink.bin'), model);
console.log('Ink: %d templates (%d GB2312 level 1), %d bytes. SHA-256 %s',
    templates.length,templates.filter(t=>t[2]).length,model.length,sha(model));
