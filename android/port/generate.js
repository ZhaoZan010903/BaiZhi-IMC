'use strict';

// Generate Android translation units directly from the Windows engine. Neither
// the desktop build nor JNI should need a second copy of the decoder logic.
const fs = require('node:fs');
const path = require('node:path');
const root = path.resolve(__dirname, '../..');
const out = path.join(root, 'build/android/port');
function read(file) {
    return fs.readFileSync(path.join(root, file), 'utf8').replace(/\r\n/g, '\n');
}
function emit(file, source) {
    const dest = path.join(out, file);
    fs.mkdirSync(path.dirname(dest), {recursive:true});
    if (!fs.existsSync(dest) || fs.readFileSync(dest, 'utf8') !== source)
        fs.writeFileSync(dest, source);
}

// CLDR 45 Simplified-Traditional.xml. Reverse-only rules are unused.
// The seven contextual rules are evaluated in hant.hpp.
function compileHant() {
    const xml = read('android/port/data/Simplified-Traditional.xml');
    const rows = [];
    let contexts = 0;
    for (let line of xml.split('\n')) {
        line = line.split('#')[0].trim();
        if (!/[↔→]/.test(line)) continue;
        if (/[{}]/.test(line)) { ++contexts; continue; }
        const pair = /^([\u3400-\u9fff]+)[↔→]([\u3400-\u9fff]+);$/.exec(line);
        if (!pair || pair[1].length !== pair[2].length) throw Error('Unknown CLDR rule ' + line);
        rows.push([pair[1],pair[2]]);
    }
    if (contexts !== 7 || rows.length !== 3612) throw Error('Review CLDR mappings before updating');
    rows.sort(([a],[b]) => a.charCodeAt(0)-b.charCodeAt(0) || b.length-a.length);
    let pool = '';
    const rules = rows.map(([a,b]) => {
        const rule = '{' + pool.length + ',' + a.length + '},';
        pool += a+b;
        return rule;
    });
    if (pool.length > 65535) throw Error('Oversized CLDR string pool');
    emit('engine/hant.inc', '// Unicode CLDR 45. See data/emoji/LICENSE.txt.\n' +
        'inline constexpr char16_t pool[] =\n    u"' + pool.match(/.{1,80}/g).join('"\n    u"') + '";\n' +
        'inline constexpr Rule rules[] = {\n' + rules.join('\n') + '\n};\n');
}

function port(file, target=file) {
    let source = read(file);
    // Fail on drift instead of silently dropping part of a Windows update.
    function edit(anchor, replacement, until) {
        const start = source.indexOf(anchor);
        const end = until ? source.indexOf(until, start+anchor.length) : start+anchor.length;
        if (start<0 || end<0 || source.lastIndexOf(anchor)!==start)
            throw Error('Check ' + file + ' at ' + anchor);
        source = source.slice(0,start) + replacement + source.slice(end);
    }
    // Only the desktop test programs need entry-point and OS adaptation.
    // Production code uses the same implementation and a platform storage API.
    switch (file) {
    case 'tests/engine.cpp':
        edit('#include <windows.h>\n#include <psapi.h>', '#include "hant.hpp"\nusing namespace baizhi;');
        edit('    std::string r(w.size()*4,0);', '    return std::filesystem::path(w).string();\n', '}\n');
        edit('std::filesystem::temp_directory_path()', 'std::filesystem::current_path()');
        edit('GetCurrentProcessId()', 'getpid()');
        source=source.slice(0,source.indexOf('void memory(')) + '#include "probe.hpp"\n';
        source=source.replaceAll('.wstring()', '.u16string()');
        break;
    case 'android/tests/t9.cpp':
        edit('fs::temp_directory_path()', 'fs::current_path()');
        edit('std::to_wstring(GetCurrentProcessId())', 'decimal(getpid())');
        edit('std::to_wstring(GetTickCount64())', 'decimal(unsigned(uptimeMillis()))');
        edit('.wstring()', '.u16string()');
        edit('int wmain(', 'int main() {\n    const char16_t* argv[]{u"probe",u"t9.lex",u"baizhi.lex"};\n', '    baizhi::T9 t;');
        break;
    }
    // Android wchar_t is 32 bits. Use explicit two-byte code units, including
    // wide literals, without changing Bionic or libc++ ABI. Skip narrow strings.
    source = source.replace(/\bstd::wstring(_view)?\b/g, 'std::u16string$1')
        .replace(/\bwchar_t\b/g, 'char16_t')
        .replace(/\/\/[^\n]*|\/\*[\s\S]*?\*\/|L?"(?:\\.|[^"\\\n])*"|L?'(?:\\.|[^'\\\n])*'/g,
            token => token.startsWith('L') ? 'u'+token.slice(1) : token);
    emit(target, source);
}

compileHant();
for (const name of fs.readdirSync(path.join(root,'engine')))
    if (/\.(h|hpp|cpp|inc)$/.test(name)) port('engine/'+name);
port('include/baizhi/session.hpp');
port('build/trends.inc');
port('build/terms.inc');
port('build/language.inc');
port('build/topics.inc');
emit('data/writing/senses.inc', read('data/writing/senses.inc'));
emit('data/writing/boundaries.inc', read('data/writing/boundaries.inc'));
port('android/native/t9.hpp','engine/t9.hpp');
if (process.argv.includes('--tests')) {
    port('tests/engine.cpp','tests/engine.cpp');
    port('android/tests/t9.cpp','tests/t9.cpp');
}
