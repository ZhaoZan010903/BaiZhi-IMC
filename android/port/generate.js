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
    if (file==='engine/habits.hpp' || file==='engine/lexicon.hpp')
        edit('#include <windows.h>', '#include "platform.hpp"');
    switch (file) {
    case 'engine/adaptive.hpp':
        edit('*static_cast<const volatile LONG*>(p)', '__atomic_load_n(p,__ATOMIC_ACQUIRE)');
        break;
    case 'engine/habits.hpp':
        edit('// A mapping is owned', '', '// No sentence or keystroke log');
        edit('        FILETIME f{};', '        return uint32_t(std::time(nullptr)/86400 + 134774) & 4095;\n', '    }\n');
        edit('*static_cast<const volatile LONG*>(word)', '__atomic_load_n(word,__ATOMIC_ACQUIRE)');
        break;
    case 'engine/modes.hpp':
        edit('static_cast<const volatile Storage*>(data)->flags','__atomic_load_n(&data->flags,__ATOMIC_ACQUIRE)');
        break;
    case 'engine/custom.hpp':
        edit('FILETIME version_', 'FileStamp version_');
        edit('ULONGLONG nextCheck_', 'uint64_t nextCheck_');
        edit('GetTickCount64()', 'uptimeMillis()');
        edit('        WIN32_FILE_ATTRIBUTE_DATA meta{};', `        FileStamp stamp{};
        if (!FileStamp::read(path_,stamp)) {
            h_=nullptr; version_={}; return;
        }
        if (h_ && version_==stamp) return;
`, '        uint32_t size=0;');
        edit('version_=meta.ftLastWriteTime', 'version_=stamp');
        edit('std::to_wstring(n)', 'decimal(n)');
        edit('        auto tmp=path+', `        if (!replaceFile(path,{bytes.data(),bytes.size()})) {
            error=L"未能写入词库，原文件保持不变。";return false;
        }
`, '        return true;');
        break;
    case 'engine/quick.hpp':
        edit('#include <cwchar>', '#include "calendar.hpp"');
        edit('// Move the calendar date', '', 'inline void addAt(');
        edit('SYSTEMTIME date','CivilTime date');
        edit('    SYSTEMTIME local{};', `    const auto seconds=std::time(nullptr);
    std::tm local{};
    if (!localtime_r(&seconds,&local)) return;
    addAt(kind,civil(local),unsigned(key.size()),out,seconds);
`, '}\n');
        break;
    case 'engine/session.cpp':
        edit('#include <utility>', '#include <utility>\n#include "hant.hpp"');
        edit('std::wstring traditional(', '', '// The decoder proposes');
        edit('traditional(choice.text)', 'hant::convert(choice.text)');
        edit('void Session::reset() {', `bool Session::replaceSpelling(std::string_view keys) {
    refreshModes();
    if (emoji() || !chinese() || p->view.scheme || keys.size()>format::maxInput ||
        keys.find_first_not_of("abcdefghijklmnopqrstuvwxyz'")!=keys.npos) return false;
    if (keys.empty()) p->clear();
    else {
        if (p->raw.empty()) p->user.refresh();
        p->lastDigit=false;
        p->raw=keys;
        p->update();
    }
    return true;
}
void Session::reset() {`);
        break;
    case 'include/qing/session.hpp':
        edit('#include <string>', '#include <string>\n#include <string_view>');
        edit('// Optional override for tests.', '// Pass an app-private profile path on Android.\n    ', 'bool open(');
        edit('    void reset();', '    bool replaceSpelling(std::string_view keys);\n    void reset();');
        break;
    case 'tests/engine.cpp':
        edit('#include <windows.h>\n#include <psapi.h>', '#include "hant.hpp"\nusing namespace qing;');
        edit('    std::string r(w.size()*4,0);', '    return std::filesystem::path(w).string();\n', '}\n');
        edit('SYSTEMTIME leap{2024,2,3,28,9,5,7,0}', 'CivilTime leap{2024,2,28,3,9,5,7}');
        edit('SYSTEMTIME jan{2026,1,4,1,0,0,3,0}', 'CivilTime jan{2026,1,1,4,0,0,3}');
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
        edit('int wmain(', 'int main() {\n    const char16_t* argv[]{u"probe",u"t9.lex",u"qing.lex"};\n', '    qing::T9 t;');
        break;
    }
    // Android wchar_t is 32 bits. Use explicit two-byte code units, including
    // wide literals, without changing Bionic or libc++ ABI. Skip narrow strings.
    source = source.replace(/\bstd::wstring(_view)?\b/g, 'std::u16string$1')
        .replace(/\bwchar_t\b/g, 'char16_t')
        .replace(/\/\/[^\n]*|\/\*[\s\S]*?\*\/|L?"(?:\\.|[^"\\\n])*"|L?'(?:\\.|[^'\\\n])*'/g,
            token => token.startsWith('L') ? 'u'+token.slice(1) : token);
    if (file==='engine/quick.hpp') {
        source = source.replaceAll('std::swprintf(text,48,u"', 'formatTime(text,48,L"')
                       .replace(/,days\[(.*?)\]\);/g, ',wint_t(days[$1]));');
    }
    emit(target, source);
}

compileHant();
for (const name of fs.readdirSync(path.join(root,'engine')))
    if (/\.(h|hpp|cpp|inc)$/.test(name)) port('engine/'+name);
port('include/qing/session.hpp');
port('build/trends.inc');
port('build/language.inc');
port('android/native/t9.hpp','engine/t9.hpp');
if (process.argv.includes('--tests')) {
    port('tests/engine.cpp','tests/engine.cpp');
    port('android/tests/t9.cpp','tests/t9.cpp');
}
