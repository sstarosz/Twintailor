// What a step of the cloth costs in instructions, counted by Valgrind: the same answer every time, however busy the machine
// is, and so the way to compare two versions of the solver where times cannot be trusted. Linux only.
//
//   node tests/benchmarks/stepCounts.mjs <twintailor_step_cost of main> out/cost --name main
//   node tests/benchmarks/stepCounts.mjs <twintailor_step_cost of the branch> out/cost --name mine --beside main
//   node tests/benchmarks/stepCounts.mjs <twintailor_step_cost> out/cost --name mine 9 "15 1"      samples, and one with 1 cm particles
//
// The second line compares with main. "8 cores" is what one core does alone and a seventh of what is shared out: all cores
// but one work on the cloth. It leaves out waiting: for memory, for each other and for the slowest. Of the first of these the
// last column tells something: how often what a step needs is not in a core's own memory, if one core did all of it, on the
// owner's processor (Core i7-9700K: 32 KB and 256 KB a core). What cores take from each other is not in it.

import { execFile, execFileSync } from 'node:child_process';
import { existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { availableParallelism, tmpdir } from 'node:os';
import { join } from 'node:path';
import { promisify } from 'node:util';

const moments = ['being sewn', 'worn'];
const threads = 7;  // of 8 cores
const caches = ['--cache-sim=yes', '--D1=32768,8,64', '--LL=262144,4,64'];
const dealing = 'twintailor::sim::spreadOverWorkers(';

const asked = process.argv.slice(2);
const option = (word) => {
    const at = asked.indexOf(word);
    return at < 0 ? undefined : asked.splice(at, 2)[1];
};
const name = option('--name') ?? 'now', beside = option('--beside');
const [program, folder] = asked.splice(0, 2);
if (!folder || asked.some((scene) => !/^\d+( [\d.]+)?$/.test(scene))) {
    console.error('node tests/benchmarks/stepCounts.mjs <twintailor_step_cost> <folder> [--name <name>] [--beside <name>] [<sample> or "<sample> <cm>" ...]');
    process.exit(1);
}
const scenes = (asked.length ? asked : ['0', '8', '11', '14', '15']).map((scene) => scene.split(' '));
const file = (of) => join(folder, `${of}.counts.json`);
if (beside && !existsSync(file(beside))) {
    console.error(`There are no counts of ${beside} in ${folder}.`);
    process.exit(1);
}

const argumentsOf = ([sample, cm], moment) => [folder, sample, ...(cm ? ['--particles', cm] : []), '--moment', moment, '--counted', '--cores', '8'];
const run = promisify(execFile);

// Instructions by function: of the function itself, or with all it calls.
const listed = (out, inclusive) =>
    execFileSync('callgrind_annotate', [`--inclusive=${inclusive ? 'yes' : 'no'}`, '--show=Ir', '--sort=Ir', '--auto=no', '--threshold=100', out], { encoding: 'utf8', maxBuffer: 1 << 28 })
        .split('\n')
        .map((line) => line.match(/^\s*([\d,]+)\s+\([^)]*\)\s+(?:[^:]*):([^\[]+)/))
        .filter(Boolean)
        .map(([, count, what]) => [what.trim(), Number(count.replaceAll(',', ''))]);

async function count(scene, moment) {
    const at = mkdtempSync(join(tmpdir(), 'step-counts-'));
    try {
        const out = join(at, 'callgrind.out');
        const { stdout, stderr } = await run('valgrind', ['--tool=callgrind', ...caches, `--callgrind-out-file=${out}`, '--toggle-collect=twintailor::sim::xpbd::Solver::step*', program, ...argumentsOf(scene, moment)], { maxBuffer: 1 << 26 });
        const [, title, steps] = stdout.match(/^(.*): (\d+) steps made/m);
        const all = Number(stderr.match(/Collected\s*:\s*(\d+)/)[1]);
        const missed = Number(stderr.match(/LLd misses:\s*([\d,]+)/)[1].replaceAll(',', ''));
        const shared = Math.max(...listed(out, true).filter(([what]) => what.includes(dealing)).map(([, count]) => count));
        const functions = {};
        for (const [what, count] of listed(out, false)) functions[what] = (functions[what] ?? 0) + count / steps;
        return [title, { all: all / steps, alone: (all - shared) / steps, shared: shared / steps, missed: missed / steps, functions }];
    } finally {
        rmSync(at, { recursive: true });
    }
}

// The moments are draped at full speed first, if the folder does not have them.
for (const scene of scenes) for (const moment of moments) execFileSync(program, argumentsOf(scene, moment), { stdio: ['ignore', 'ignore', 'inherit'] });
const work = scenes.flatMap((scene) => moments.map((moment) => [scene, moment]));
const found = [];
await Promise.all(Array.from({ length: availableParallelism() }, async () => {
    for (let next; (next = work.shift()); ) found.push(await count(...next));
}));
const counts = Object.fromEntries(found.sort(([a], [b]) => a.localeCompare(b, 'en', { numeric: true })));
writeFileSync(file(name), JSON.stringify(counts, null, 1));

const before = beside ? JSON.parse(readFileSync(file(beside), 'utf8')) : {};
const onCores = ({ alone, shared }) => alone + shared / threads;
const millions = (n) => (n / 1e6).toFixed(2).padStart(11);
const change = (now, then) => (then ? `${now >= then ? '+' : ''}${(100 * (now / then - 1)).toFixed(2)}%` : '').padStart(9);
console.log(`${'million instructions a step'.padEnd(46)}${['all of it', 'one alone', 'shared', '8 cores', 'missed'].map((head) => head.padStart(11) + (beside ? '   change' : '')).join('')}`);
for (const [title, now] of Object.entries(counts)) {
    const then = before[title];
    const cell = (of) => millions(of(now)) + (beside ? change(of(now), then && of(then)) : '');
    console.log(title.padEnd(46) + [(c) => c.all, (c) => c.alone, (c) => c.shared, onCores, (c) => c.missed].map(cell).join(''));
}
if (beside) {
    const moved = {};
    for (const [title, now] of Object.entries(counts)) {
        const then = before[title]?.functions;
        if (!then) continue;
        for (const what of new Set([...Object.keys(then), ...Object.keys(now.functions)])) moved[what] = (moved[what] ?? 0) + (now.functions[what] ?? 0) - (then[what] ?? 0);
    }
    const most = Object.entries(moved).filter(([, by]) => Math.abs(by) > 1e4).sort(([, a], [, b]) => Math.abs(b) - Math.abs(a)).slice(0, 12);
    console.log(most.length ? '\nWhere it changed most (million instructions a step, all of the above added up):' : '\nNo function does more or less than before.');
    for (const [what, by] of most) console.log(`${(by >= 0 ? '+' : '') + (by / 1e6).toFixed(2)}`.padStart(9) + `  ${what.replaceAll(/twintailor::|sim::|xpbd::|unsigned |std::/g, '').slice(0, 200)}`);
}
