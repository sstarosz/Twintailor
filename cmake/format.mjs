// Lays out all C++ of the project with clang-format, by .clang-format:
//
//   node cmake/format.mjs            writes the files anew
//   node cmake/format.mjs --check    only names those that are laid out otherwise, and then ends with an error
//
// It is clang-format 22 that is asked: the program in CLANG_FORMAT, else the one on the path. It is not run by itself, because
// where each parameter of a function has its own line, clang-format also breaks `std::expected<void, std::string>` at
// its comma. Here such a type is handed to it as one word of the same length, and put back afterwards.

import { execFileSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const longest = 100;  // a longer type may be broken
const passes = 3;     // clang-format settles some comments beside code only when asked again

// The text with each type of several arguments as one word, and those types in their order.
export function withWords(text) {
    const types = [];
    let out = '', from = 0;
    for (const start of text.matchAll(/"(?:\\.|[^"\\\n])*"|\/\/[^\n]*|\/\*[^]*?\*\/|\b[A-Za-z_][\w:]*</g)) {
        if (start.index < from || !start[0].endsWith('<') || /^["/]/.test(start[0])) continue;
        let depth = 0, at = start.index + start[0].length - 1;
        for (; at < text.length; ++at) {
            if (text[at] === '<') ++depth;
            else if (text[at] === '>' && --depth === 0) break;
            else if (!/[\w:<>,\s*&()]/.test(text[at])) break;
        }
        if (text[at] !== '>') continue;
        const type = text.slice(start.index, at + 1).replace(/\s+/g, ' ').replace(/([<(]) | (?=[>)])/g, '$1');
        if (!type.includes(',') || type.length > longest) continue;
        types.push(type);
        out += text.slice(from, start.index) + 'Zq' + '_'.repeat(type.length - 3) + 'Z';
        from = at + 1;
    }
    return { text: out + text.slice(from), types };
}

export function withTypes(text, types) {
    let next = 0;
    const back = text.replace(/\bZq_*Z\b/g, () => types[next++]);
    if (next !== types.length) throw new Error('a type was lost');
    return back;
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
    const root = resolve(dirname(fileURLToPath(import.meta.url)), '..'), check = process.argv.includes('--check');
    const program = process.env.CLANG_FORMAT ?? 'clang-format';
    const version = execFileSync(program, ['--version'], { encoding: 'utf8' });
    if (!/version 22\./.test(version)) console.error(`This needs clang-format 22, and ${program} is: ${version}`), process.exit(2);
    const files = execFileSync('git', ['-C', root, 'ls-files', '*.h', '*.cpp'], { encoding: 'utf8' }).split('\n').filter(Boolean);
    const folder = mkdtempSync(join(tmpdir(), 'layout-'));
    const before = files.map((file) => readFileSync(join(root, file), 'utf8').replaceAll('\r\n', '\n')), masked = before.map(withWords);
    const copies = files.map((_, k) => join(folder, `${k}.cpp`));
    copies.forEach((copy, k) => writeFileSync(copy, masked[k].text));
    for (let pass = 0; pass < passes; ++pass)
        for (let k = 0; k < copies.length; k += 100)
            execFileSync(program, [`--style=file:${join(root, '.clang-format')}`, '-i', ...copies.slice(k, k + 100)]);
    const other = files.filter((file, k) => {
        const after = withTypes(readFileSync(copies[k], 'utf8'), masked[k].types);
        if (after !== before[k] && !check) writeFileSync(join(root, file), after);
        return after !== before[k];
    });
    rmSync(folder, { recursive: true });
    for (const file of other) console.log(file);
    console.log(`${other.length} of ${files.length} files ${check ? 'are laid out otherwise' : 'laid out anew'}.`);
    if (check && other.length) console.log('Run: node cmake/format.mjs'), process.exit(1);
}
