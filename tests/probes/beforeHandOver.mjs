// The check before a branch that changes the solver is handed over: what would be found late, on GitHub's Linux or on the
// owner's PC, found here first. It needs Docker, git and Node.js, and a machine that does nothing else meanwhile.
//
//   node tests/probes/beforeHandOver.mjs                         what is committed here, beside the main it is built on
//   node tests/probes/beforeHandOver.mjs --commit <c> --main <c>
//   node tests/probes/beforeHandOver.mjs --only time,uniform     of: time, garments, uniform, tests
//
// Both versions are built in a copy of GitHub's Linux (its packages are read from .github/workflows/linux.yml), and both are asked by
// the programs of this checkout's tests/probes. Everything is kept in out/hand-over, so a second run builds only what changed
// and does not play main's garments again. docs/cloth-sheet.md says how to read the answer.

import { execFileSync, spawn, spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { chownSync, copyFileSync, existsSync, mkdirSync, openSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const probes = dirname(fileURLToPath(import.meta.url)), root = resolve(probes, '../..');
const parts = ['time', 'garments', 'uniform', 'tests'];
const slower = 10, muchSlower = 25;  // % of a step: main beside itself stays under the first
const trousersShirtStockingsUniform = ['7', '9', '10', '15'];
const cores = '8 cores';  // the owner's PC

// By garment and moment: what the step takes on so many cores, and beside main, part by part.
function readCosts(said) {
    const costs = [];
    let column = -1;
    for (const line of said.split('\n')) {
        const title = line.match(/^(.+): \d+ sub-steps/), row = line.match(/^ {2}(\S.*?) {2,}(-?[\d.]+ .*)$/);
        if (title) costs.push({ title: title[1], parts: {} });
        else if (line.startsWith('  ms a step')) column = line.slice(11).replaceAll('change', '').split(/ {2,}/).filter(Boolean).indexOf(cores);
        else if (row && costs.length) {
            const [ms, change] = [...row[2].matchAll(/(-?[\d.]+)\s+([+-]\s*[\d.]+|)%?/g)].map((found) => [Number(found[1]), Number(found[2].replace(' ', ''))])[column] ?? [];
            if (ms !== undefined) costs.at(-1).parts[row[1]] = { ms, change, more: ms - ms / (1 + change / 100) };
        }
    }
    return costs;
}

// What stands out in the answer of twintailor_step_cost.
export function slowerSteps(said) {
    const costs = readCosts(said).filter(({ parts }) => Number.isFinite(parts['the whole step']?.change)), found = [];
    if (!costs.length) return [{ rank: 'WORSE', text: 'no time of a step beside main could be read' }];
    let most = 0;
    for (const { title, parts: by } of costs) {
        const whole = by['the whole step'], then = whole.ms - whole.more;
        if (title.includes('first step')) {
            if (whole.change > 100 && whole.more > 10) found.push({ rank: 'LOOK', text: `${title}: ${whole.ms.toFixed(0)} ms, main ${then.toFixed(0)} ms` });
            continue;
        }
        most = Math.max(most, whole.change);
        if (whole.change < slower) continue;
        const [part] = Object.entries(by).filter(([name]) => !/^(the whole|of it|pieces|times)/.test(name)).sort(([, a], [, b]) => b.more - a.more)[0];
        found.push({ rank: whole.change < muchSlower ? 'LOOK' : 'WORSE', text: `${title}: a step takes ${whole.change.toFixed(0)} % longer than on main (${whole.ms.toFixed(1)} ms, main ${then.toFixed(1)}), most of it in "${part}"` });
    }
    if (most < slower) found.push({ rank: 'fine', text: `a step takes at most ${most.toFixed(0)} % longer than on main` });
    return found;
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) checkBeforeHandOver(process.argv.slice(2));

function checkBeforeHandOver(asked) {
    if (process.platform !== 'linux') console.error('This check runs on Linux only.'), process.exit(2);
    const option = (word) => {
        const at = asked.indexOf(word);
        return at < 0 ? undefined : asked.splice(at, 2)[1];
    };
    const git = (...words) => execFileSync('git', ['-c', 'safe.directory=*', '-C', root, ...words], { encoding: 'utf8' }).trim();
    const commit = git('rev-parse', '--short=8', `${option('--commit') ?? 'HEAD'}^{commit}`);
    const main = git('rev-parse', '--short=8', option('--main') ?? git('merge-base', commit, 'origin/main'));
    const only = option('--only')?.split(',') ?? parts;
    const folder = resolve(option('--folder') ?? join(root, 'out/hand-over'));
    if (asked.length || !only.every((part) => parts.includes(part))) stop('The first lines of beforeHandOver.mjs say how to run it.');

    const began = Date.now();
    const findings = [];
    function say(text) { console.log(`${String(Math.floor((Date.now() - began) / 60000)).padStart(3)} min  ${text}`); }
    function find(rank, text) { findings.push({ rank, text }), say(`${rank.padEnd(5)}  ${text}`); }
    function stop(why) { console.error(why), process.exit(2); }
    const hashOf = (...texts) => texts.reduce((hash, text) => hash.update(text), createHash('sha256')).digest('hex').slice(0, 8);

    // ---- A copy of GitHub's Linux ----

    const workflow = readFileSync(join(root, '.github/workflows/linux.yml'), 'utf8');
    const ubuntu = workflow.match(/runs-on: ubuntu-(\S+)/)[1];
    const packages = workflow.match(/apt-get install .*--no-install-recommends (.+)/)[1].split(' ').filter((name) => !name.startsWith('qt'));
    // GitHub's runner has the packages Ubuntu builds for newer processors, and its GCC builds for those too.
    const dockerfile = `FROM ubuntu:${ubuntu}
COPY certificates.crt /certificates.crt
ENV DEBIAN_FRONTEND=noninteractive
RUN sed -i 's,http://,https://,' /etc/apt/sources.list.d/ubuntu.sources && printf 'APT::Architecture-Variants "amd64v3";\\nAcquire::https::CAInfo "/certificates.crt";\\nAPT::Update::Error-Mode "any";\\n' > /etc/apt/apt.conf.d/99-as-github
RUN apt-get update -q && apt-get dist-upgrade -y -q && apt-get install -y -q --no-install-recommends g++ cmake ninja-build git nodejs curl zip unzip tar pkg-config ccache ${packages.join(' ')}
RUN apt-get install -y -q --reinstall $(dpkg-query -W -f '\${Package}\\n')
RUN locale-gen de_DE.UTF-8 && g++ -Q --help=target | grep -q -- '-march=.*x86-64-v3'
`;
    const image = `twintailor-as-github:${hashOf(dockerfile)}`;
    const user = process.getuid() === 0 ? [1000, 1000] : [process.getuid(), process.getgid()];  // some tests need a user who is not root

    function makeImage() {
        if (spawnSync('docker', ['info'], { stdio: 'ignore' }).status !== 0) {
            if (process.getuid() !== 0) stop('Docker does not run.');
            const log = openSync(join(folder, 'dockerd.log'), 'w');
            spawn('dockerd', { detached: true, stdio: ['ignore', log, log] }).on('error', () => stop('Docker is not installed.')).unref();
            for (let k = 0; k < 30 && spawnSync('docker', ['info'], { stdio: 'ignore' }).status !== 0; ++k) spawnSync('sleep', ['1']);
        }
        if (spawnSync('docker', ['image', 'inspect', image], { stdio: 'ignore' }).status === 0) return;
        say(`A copy of GitHub's Ubuntu ${ubuntu} is made, once: about 4 minutes`);
        const context = join(folder, 'image');
        mkdirSync(context, { recursive: true });
        writeFileSync(join(context, 'Dockerfile'), dockerfile);
        copyFileSync(join(folder, 'certificates.crt'), join(context, 'certificates.crt'));
        const proxy = process.env.HTTPS_PROXY ? ['--build-arg', 'https_proxy', '--build-arg', 'http_proxy'] : [];
        const made = spawnSync('docker', ['build', '--network', 'host', ...proxy, '-t', image, context], { encoding: 'utf8', maxBuffer: 1 << 28, env: { ...process.env, https_proxy: process.env.HTTPS_PROXY, http_proxy: process.env.HTTPS_PROXY } });
        if (made.status !== 0) stop(made.stderr.slice(-3000));
    }

    // Runs it there, in the folder of one version, which is /src for both: the compile cache then serves both.
    function inLinux(version, command, log) {
        const environment = { HOME: '/kept/home', CCACHE_DIR: '/kept/ccache', VCPKG_ROOT: '/kept/vcpkg', SSL_CERT_FILE: '/kept/certificates.crt', CURL_CA_BUNDLE: '/kept/certificates.crt', GIT_SSL_CAINFO: '/kept/certificates.crt' };
        const given = ['HTTPS_PROXY', 'https_proxy', 'NO_PROXY', 'no_proxy'].filter((name) => process.env[name]);
        const ran = spawnSync('docker', ['run', '--rm', '--init', '--network', 'host', '--user', user.join(':'), '-v', `${join(folder, version)}:/src`, '-v', `${folder}:/kept`, '-w', '/src',
            ...Object.entries(environment).flatMap(([name, value]) => ['-e', `${name}=${value}`]), ...given.flatMap((name) => ['-e', name]), image, 'bash', '-c', command], { encoding: 'utf8', maxBuffer: 1 << 28 });
        const said = ran.stdout + ran.stderr;
        if (log) writeFileSync(join(folder, log), said);
        return { ok: ran.status === 0, said };
    }

    // ---- The two versions ----

    const built = 'out/build/x64-linux-gcc/tests';
    const quickCheck = `${built}/probes/Release/twintailor_quick_check`, stepCost = `${built}/benchmarks/Release/twintailor_step_cost`;

    function takeOut(version, which) {
        const at = join(folder, version);
        if (!existsSync(at)) execFileSync('git', ['-c', 'safe.directory=*', 'clone', '-q', '--no-checkout', root, at]);
        const there = (...words) => execFileSync('git', ['-c', 'safe.directory=*', '-c', 'advice.detachedHead=false', '-C', at, ...words], { stdio: ['ignore', 'ignore', 'inherit'] });
        there('fetch', '-q', root, git('rev-parse', which));
        there('checkout', '-q', '-f', '--detach', which);
        for (const file of readdirSync(probes)) {
            const to = join(at, 'tests/probes', file);
            if (!existsSync(to) || !readFileSync(to).equals(readFileSync(join(probes, file)))) copyFileSync(join(probes, file), to);
        }
        execFileSync('chown', ['-R', user.join(':'), at]);
    }

    function build(version, targets) {
        const made = inLinux(version, `{ [ -x /kept/vcpkg/vcpkg ] || /kept/vcpkg/bootstrap-vcpkg.sh -disableMetrics; } && cmake --preset x64-linux-gcc -DTWINTAILOR_BUILD_QT_APP=OFF -DCMAKE_CXX_COMPILER_LAUNCHER=ccache && cmake --build --preset x64-linux-gcc-release ${targets.length ? `--target ${targets.join(' ')}` : ''}`, `${version}.build.log`);
        if (made.ok) return;
        const wrong = made.said.split('\n').filter((line) => /error|FAILED/.test(line)).slice(0, 8).join('\n');
        find('WORSE', `${version === 'mine' ? commit : `main ${main}`} does not build with GCC on Linux: ${join(folder, `${version}.build.log`)}\n${wrong}`);
        finish();
    }

    // ---- What is asked ----

    const kept = `beside-${main}-${hashOf(...readdirSync(probes).filter((file) => /\.(cpp|h)$/.test(file)).sort().map((file) => readFileSync(join(probes, file))))}`;

    function askTime() {
        const cost = `/kept/${kept}`;
        for (const name of ['main', commit]) rmSync(join(folder, kept, `${name}.cost`), { force: true });
        // In turn, so that what disturbs the machine for a while disturbs both.
        for (let turn = 0; turn < 3; ++turn)
            for (const [version, name] of [['main', 'main'], ['mine', commit]]) {
                const ran = inLinux(version, `${stepCost} ${cost} ${trousersShirtStockingsUniform.join(' ')} --name ${name} --cores 8 --runs 2`);
                if (!ran.ok) return find('WORSE', `the steps of ${name} cannot be timed: ${ran.said.trim().split('\n').at(-1)}`);
            }
        const said = inLinux('mine', `${stepCost} ${cost} ${trousersShirtStockingsUniform.join(' ')} --name ${commit} --beside main --cores 8 --runs 0`, 'time.txt').said;
        for (const { rank, text } of slowerSteps(said)) find(rank, text);
    }

    function askGarments(scenes, what) {
        const isThere = (scenes.length ? scenes : ['9', '11', '12']).every((scene) => existsSync(join(folder, kept, `${scene}.main.looks`)));
        if (!isThere && !inLinux('main', `${quickCheck} /kept/${kept} ${scenes.join(' ')} --name main`).ok) return find('WORSE', `main's ${what} cannot be played`);
        const ran = inLinux('mine', `${quickCheck} /kept/${kept} ${scenes.join(' ')} --name ${commit} --beside main`, `${what}.txt`);
        if (!ran.ok) return find('WORSE', `the ${what} cannot be played: ${ran.said.trim().split('\n').at(-1)}`);
        let title = '', bad = 0;
        for (const line of ran.said.split('\n')) {
            const finding = line.match(/^ {2}(WORSE|LOOK ) (.*)/), picture = line.match(/\/kept\/(\S+\.png)/);
            if (finding) find(finding[1].trim(), `${title}: ${finding[2]}`), ++bad;
            else if (picture) pictures.push(join(folder, picture[1]));
            else if (/^\S/.test(line)) title = line;
        }
        if (!bad) find('fine', `the ${what}: nothing is worse than on main`);
    }

    // GitHub runs all tests. These are those a change of the solver can fail.
    const ofTheSolver = "-E '^(core|render|analyzer|release|autosave|crash reports|saving):'";
    function failed(version, which) {
        const file = `${version}.tests.xml`;
        rmSync(join(folder, file), { force: true });
        inLinux(version, `ctest --preset x64-linux-gcc-ci ${which} --output-junit /kept/${file}`, `${version}.tests.log`);
        if (!existsSync(join(folder, file))) return undefined;
        const cases = [...readFileSync(join(folder, file), 'utf8').matchAll(/<testcase name="([^"]*)"[^>]*status="(\w+)"/g)].map(([, name, status]) => ({ name: name.replace(/&(quot|lt|gt|apos|amp);/g, (_, of) => ({ quot: '"', lt: '<', gt: '>', apos: "'", amp: '&' })[of]), status }));
        return { all: cases.map(({ name }) => name), failed: cases.filter(({ status }) => status === 'fail').map(({ name }) => name) };
    }
    function askTests() {
        const first = failed('mine', ofTheSolver);
        if (!first?.all.length) return find('WORSE', `the tests did not run: ${join(folder, 'mine.tests.log')}`);
        if (!first.failed.length) return find('fine', `all ${first.all.length} tests of the solver pass as on GitHub's Linux`);
        copyFileSync(join(folder, 'mine.tests.log'), join(folder, 'mine.failed-tests.log'));
        say(`${first.failed.length} of ${first.all.length} tests fail. Those are run once more, and on main`);
        const those = `-R '^(${first.failed.map((name) => name.replace(/[\\^$.*+?()[\]{}|]/g, '\\$&').replaceAll("'", '.')).join('|')})$'`;
        const again = failed('mine', those);
        build('main', []);
        const there = failed('main', those);
        for (const name of first.failed) {
            const onMain = there?.failed.includes(name) ? 'fails on main too' : there?.all.includes(name) ? 'passes on main' : 'is not on main';
            const twice = again?.failed.includes(name);
            find(twice && onMain !== 'fails on main too' ? 'WORSE' : 'LOOK', `test "${name}" ${twice ? 'fails' : 'failed once and passed when run again'}; it ${onMain}`);
        }
    }

    // ---- One after another ----

    const pictures = [];
    function finish() {
        const count = (rank) => findings.filter((finding) => finding.rank === rank).length;
        const lines = [`Before the hand-over: ${commit} beside main ${main}`, ''];
        for (const rank of ['WORSE', 'LOOK', 'fine']) for (const finding of findings) if (finding.rank === rank) lines.push(`${rank.padEnd(5)}  ${finding.text}`);
        if (pictures.length) lines.push('', 'Look at each picture, main above and the branch below:', ...pictures);
        lines.push('', count('WORSE') ? `Do not hand it over yet: ${count('WORSE')} worse than main.` : count('LOOK') ? `Nothing is surely worse than main. ${count('LOOK')} to look at.` : 'Nothing is worse than main.');
        const left = parts.filter((part) => !only.includes(part));
        if (left.length) lines.push(`Not asked: ${left.join(', ')}.`);
        writeFileSync(join(folder, `${commit}.txt`), lines.join('\n') + '\n');
        console.log(`\n${lines.join('\n')}\n(${((Date.now() - began) / 60000).toFixed(0)} minutes; ${join(folder, `${commit}.txt`)})`);
        process.exit(count('WORSE') ? 1 : 0);
    }

    for (const each of ['ccache', 'home', kept]) {
        mkdirSync(join(folder, each), { recursive: true });
        chownSync(join(folder, each), ...user);
    }
    chownSync(folder, ...user);
    copyFileSync([process.env.SSL_CERT_FILE, '/etc/ssl/certs/ca-certificates.crt', '/etc/pki/tls/certs/ca-bundle.crt'].find((file) => file && existsSync(file)), join(folder, 'certificates.crt'));
    if (git('status', '--porcelain', '--untracked-files=no')) say('What is not committed is left out, except in tests/probes');
    makeImage();
    if (!existsSync(join(folder, 'vcpkg/scripts'))) {
        execFileSync('git', ['clone', '-q', 'https://github.com/microsoft/vcpkg.git', join(folder, 'vcpkg')], { stdio: 'inherit' });
        execFileSync('chown', ['-R', user.join(':'), join(folder, 'vcpkg')]);
    }
    say(`${commit} and main ${main} are built`);
    takeOut('mine', commit), takeOut('main', main);
    const programs = ['twintailor_quick_check', 'twintailor_step_cost'];
    build('main', programs), build('mine', only.includes('tests') ? [] : programs);
    const ask = { time: askTime, garments: () => askGarments([], 'garments'), uniform: () => askGarments(['15'], 'uniform'), tests: askTests };
    const about = { time: 'the time of a step, 3 minutes', garments: 'three garments, 2 minutes', uniform: 'the School uniform until it rests, 7 minutes, and 7 more for main the first time', tests: "the solver's tests, 11 to 17 minutes" };
    for (const part of parts) if (only.includes(part)) say(`Now ${about[part]}`), ask[part]();
    finish();
}
