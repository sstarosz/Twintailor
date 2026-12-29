// What GitHub says of the cloth's physics (.github/workflows/rating.yml): a change beside main, and main over time.
// It reads the run.json that twintailor_cloth_physics writes, and needs Node.js alone.
//
//   node rating.mjs page [main/run.json] mine/run.json > page.html
//   node rating.mjs compare main/run.json mine/run.json [link to the page] [main/sizes.json or none, mine/sizes.json] > comment.md
//   node rating.mjs answers sizes/run.json > sizes.json
//   node rating.mjs keep mine/run.json ratings --commit 8968bd1... --date 2026-12-22T09:33:39Z --title "Cloth has its weight (#542)"
//
// `answers` keeps the answers alone, of a run of the set-ups that end by chance at many sizes (--chance --sizes): `compare`
// takes two of them, and judges those set-ups by their averages.
// `page` makes the page the program makes, a fifth of the size: the answers first, and after them the film of each
// set-up, packed, those that became worse before the others. `keep` puts the run's answers, without its film, into the folder as runs/<date>-<commit>.json, and makes README.md
// and trend.svg anew from all that are there: when the score changes, the whole history is scored by the new one.

import {mkdirSync, readFileSync, readdirSync, writeFileSync} from "node:fs";
import {join} from "node:path";
import {fileURLToPath} from "node:url";
import {gzipSync} from "node:zlib";

// The page's own rules for a score and for what is worse.
const page = readFileSync(new URL("physics.html", import.meta.url), "utf8");
const rules = page.match(/<script id="score">([\s\S]*?)<\/script>/)[1];
const {mean, ends, noticed, investigated, twin, later, groups, groupOf, titleOf, overall, byChance, lower, nothingLower} =
    new Function(rules + "; return {mean, ends, noticed, investigated, twin, later, groups, groupOf, titleOf, overall, byChance, lower, nothingLower};")();

const read = file => JSON.parse(readFileSync(file, "utf8"));
const setUps = n => n === 1 ? "1 set-up" : `${n} set-ups`;
// How many set-ups these are: one at two sizes of particles is one.
const apiece = cases => new Set(cases.map(c => `${c.test} ${c.name}`)).size;
const change = by => by > 0 ? `▲ ${by}` : by < 0 ? `▼ ${-by}` : "=";
const number = (value, unit) => value === -999 ? (unit === "s" ? "never" : "the cloth is lost") : (Math.abs(value) >= 100 || !unit ? value.toFixed(0) : value.toFixed(unit === "s" ? 2 : 1)) + (unit ? ` ${unit}` : "");
// Text of a commit or a branch is shown as it is, and makes no table, link or mention of its own.
const plain = text => text.replace(/[\\`*_[\]<>|@&~]/g, c => `&#${c.charCodeAt(0)};`).replace(/\s+/g, " ");

// What has a score: all set-ups of now, each group of them, and those for the next milestone, which are in no other.
const all = "all", next = "next", scored = [all, ...groups.map(([id]) => id), next];
const titled = part => part === all ? "All set-ups" : part === next ? "Next milestone, not in All" : titleOf(part);
const within = (part, c) => part === next ? later(c) : !later(c) && (part === all || groupOf(c) === part);

// The average of a part: of the set-ups that `other` has too, so that a new one moves no average.
function score(run, part, other = run) {
    const cases = run.cases.filter(c => within(part, c) && twin(other, c));
    return cases.length ? Math.round(part === all ? overall(cases) : mean(cases.map(ends))) : null;
}

// The answers of a set-up that became better (way 1) or worse (way -1), each beside the earlier one.
const moved = (was, c, way) => c.asked.map((a, q) => ({a, before: twin(was, c)?.asked[q]}))
    .filter(({a, before}) => before && !a.onTheWay && (a.points - before.points) * way >= noticed);

// The averages of the set-ups that end by chance over the sizes both runs have, by test and name. `clear` is -1 or 1 where
// the average fell or rose by 10 points or more, and by more than twice the error that is left in it.
function averages(was, now) {
    const pairs = now.cases.flatMap(c => twin(was, c) ? [{c, before: ends(twin(was, c)), after: ends(c)}] : []);
    return new Map([...Map.groupBy(pairs, ({c}) => `${c.test} ${c.name}`)].filter(([, some]) => some.length > 3).map(([key, some]) => {
        const by = some.map(({before, after}) => after - before), middle = mean(by);
        const error = Math.sqrt(mean(by.map(d => (d - middle) ** 2)) / (by.length - 1));
        const clear = Math.abs(middle) >= investigated && Math.abs(middle) > 2 * error ? Math.sign(middle) : 0;
        return [key, {c: some[0].c, before: mean(some.map(p => p.before)), after: mean(some.map(p => p.after)), sizes: some.length, clear}];
    }));
}

export function pageOf(runs) {
    const films = [], was = runs[0], now = runs.at(-1);
    const heads = runs.map((run, r) => ({...run, cases: run.cases.map(({test, group, title, label, next, name, particles, properties, added, says, ms, asked, fabrics, ...film}, i) => {
        const id = `film-${r}-${i}`, mine = twin(now, {test, name, particles});
        films.push({id, first: mine && !later(mine) && moved(was, mine, -1).length > 0, packed: gzipSync(JSON.stringify(film)).toString("base64")});
        return {test, group, title, label, next, name, particles, properties, added, says, ms, asked, fabrics, film: id};
    })}));
    films.sort((x, y) => y.first - x.first);
    const answers = heads.map(h => JSON.stringify(h).replaceAll("<", "\\u003c")).join(",");
    return page.replace("/*RUNS*/", () => answers)
        .replace(/<\/html>\s*$/, () => films.map(f => `<script type="text/plain" id="${f.id}">${f.packed}</script>\n`).join("") + "</html>\n");
}

// The set-ups one run has and the other has not, a line for each name with its score at each size of particles.
// More than ten lines are folded away, so that they do not push out what became worse.
function listed(cases, heading) {
    const byName = Map.groupBy(cases, c => `${titleOf(groupOf(c))}: ${c.name}${later(c) ? " (next milestone)" : ""}`);
    const table = [`| ${heading} | Score |`, "| --- | --- |",
        ...[...byName].map(([name, sizes]) => `| ${name} | ${sizes.map(c => `${c.particles} cm: ${ends(c).toFixed(0)}`).join(", ")} |`)];
    return byName.size > 10 ? ["", `<details><summary>${heading}: ${setUps(byName.size)}</summary>`, "", ...table, "", "</details>"] : ["", ...table];
}

// What a run says beside an earlier one, as the page's Summary does, without the time.
export function compare(was, now, link, wasSizes, nowSizes) {
    const lost = c => moved(was, c, -1);
    const fell = c => ends(twin(was, c)) - ends(c);
    const cases = now.cases.filter(c => !later(c));
    const many = wasSizes && nowSizes ? averages(wasSizes, nowSizes) : new Map(), clear = [...many.values()].filter(m => m.clear);
    const averaged = c => many.get(`${c.test} ${c.name}`);
    const worse = cases.filter(c => lost(c).length).sort((x, y) => fell(y) - fell(x));
    const bad = worse.filter(c => !averaged(c) && lower(was, c)), fallen = clear.filter(m => m.clear < 0), toFind = bad.length + fallen.length;
    const better = cases.filter(c => moved(was, c, 1).length).length;
    const [verdict, why] =
        toFind ? [`❗ Investigate ${setUps(toFind)}`, `The score of how it ends fell by ${investigated} points or more.`]
        : worse.length ? [`👀 Have a look at ${setUps(worse.length)}`, nothingLower]
        : ["✅ Safe", "No set-up ends worse than before."];
    const added = now.cases.filter(c => !twin(was, c)), gone = was.cases.filter(c => !twin(now, c));
    const counts = [added.length && `${setUps(apiece(added))} added`, gone.length && `${setUps(apiece(gone))} taken away`].filter(Boolean);
    const text = [`### Cloth physics: ${[verdict, ...counts].join(", ")}`, "", `${why} ${setUps(better)} ended better in an answer or more.`, ""];
    if (counts.length) text.push(`**${counts.join(", ")}**, listed below. They count in no score of the first table${added.length && gone.length ? "; a renamed set-up is in both lists" : ""}.`, "");
    if (link) text.push(`**[Open the comparison](${link})**: each set-up plays beside main's.`, "");
    text.push(`| Group | ${plain(was.name)} | ${plain(now.name)} | Change |`, "| --- | ---: | ---: | ---: |");
    for (const part of [...scored.slice(1, -1), all, next]) {
        const before = score(was, part, now), after = score(now, part, was);
        if (before === null || after === null) continue;
        const cells = [titled(part), before, after, change(after - before)];
        text.push(`| ${cells.map(c => part === all ? `**${c}**` : c).join(" | ")} |`);
    }
    const shown = [...bad, ...worse.filter(c => !bad.includes(c))].slice(0, 10);
    if (shown.length) text.push("", "| Open these first | Score | What became worse |", "| --- | ---: | --- |");
    for (const c of shown)
        text.push(`| ${titleOf(groupOf(c))}: ${c.name}, ${c.particles} cm${byChance(c) && !averaged(c) ? ` 🎲 (${byChance(c)[2]} to ${byChance(c)[3]})` : averaged(c) ? " 🎲" : ""} | ${ends(twin(was, c)).toFixed(0)} → ${ends(c).toFixed(0)} | ` +
            lost(c).map(({a, before}) => `${a.what}: ${number(before.got, a.unit)} → ${number(a.got, a.unit)} (right: ${number(a.right, a.unit)})`).join("<br>") + " |");
    if (many.size) {
        text.push("", `🎲 **${setUps(many.size)}** end by chance at one size of particles, so they are judged by their average over ${Math.max(...[...many.values()].map(m => m.sizes))} sizes near 2 cm. ${clear.length ? "Clearly changed:" : "None is clearly better or worse."}`);
        if (clear.length) text.push("", "| Ends by chance | Average | Change |", "| --- | ---: | ---: |",
            ...clear.map(m => `| ${titleOf(groupOf(m.c))}: ${m.c.name} | ${m.before.toFixed(0)} → ${m.after.toFixed(0)} | ${change(Math.round(m.after - m.before))} |`));
    } else if (shown.some(byChance)) text.push("", "🎲 ends by chance at one size of particles: in brackets its points at 16 sizes near 2 cm. A change within them says nothing by itself.");
    if (nowSizes && !wasSizes) text.push("", "🎲 The averages of the set-ups that end by chance are not compared: main was not rated at 16 sizes yet.");
    if (worse.length > shown.length) text.push("", `${worse.length - shown.length} more are in the comparison.`);
    if (added.length) text.push(...listed(added, "Added"));
    if (gone.length) text.push(...listed(gone, "Taken away"));
    text.push("", "This informs and blocks nothing. The time of a step is not rated on GitHub: its computers differ.", "");
    return text.join("\n");
}

// The history as a page GitHub shows, newest first. `runs` are in the order of their dates.
export function history(runs, repository) {
    const newest = [...runs.entries()].reverse().slice(0, 100);
    const cell = (at, part) => {
        const now = score(runs[at], part), was = runs[at - 1];
        if (now === null) return "";
        const by = was && twinned(runs[at], was, part) ? score(runs[at], part, was) - score(was, part, runs[at]) : 0;
        return by ? `**${now}** ${change(by)}` : `${now}`;
    };
    const row = ([at, run]) => {
        const title = plain(run.title).replace(/\(#(\d+)\)/g, `([#$1](${repository}/pull/$1))`);
        return `| ${run.date.slice(0, 10)} | [\`${run.commit.slice(0, 7)}\`](${repository}/commit/${run.commit}) ${title} | ${scored.map(part => cell(at, part)).join(" | ")} |`;
    };
    return [
        "# How the cloth solver does on physics, over time", "",
        "Each merge to `main` is rated on small set-ups with a known right answer. 100 is right; 50 is as far off as is hard to accept. In All every group weighs the same (Score 3.0).",
        `What is asked, and how it is scored: [the cloth's physics](${repository}/blob/main/docs/cloth-physics.md).`, "",
        "![Score of each group at each merge; the numbers are in the table below](trend.svg)", "",
        "▲ and ▼ are the points won and lost since the merge before, over the set-ups both have. The time of a step is not counted.", "",
        `| Merged | Change | ${scored.map(part => part === all ? "All" : titled(part)).join(" | ")} |`, `| --- | --- |${" ---: |".repeat(scored.length)}`,
        ...newest.map(row), "",
        "Written by `tests/rating/rating.mjs`; every answer is in [`runs`](runs).", ""].join("\n");
}
const twinned = (run, other, part) => run.cases.some(c => within(part, c) && twin(other, c));

// One small chart a test, all to one scale. It carries its own ground, so it reads the same on GitHub's light and dark pages.
export function trend(runs) {
    const shown = runs.slice(-60), wide = 300, high = 150, columns = 3, left = 34, right = 40, top = 34, bottom = 16;
    const charts = scored.map((part, i) => {
        const x0 = 16 + i % columns * wide, y0 = 12 + Math.floor(i / columns) * high;
        const x = n => x0 + left + (shown.length > 1 ? n / (shown.length - 1) : 1) * (wide - left - right - 16), y = v => y0 + top + (1 - v / 100) * (high - top - bottom - 10);
        const points = shown.map((run, n) => [n, score(run, part)]).filter(([, v]) => v !== null);
        const grid = [0, 50, 100].map(v => `<line x1="${x0 + left}" x2="${x0 + wide - right - 16}" y1="${y(v)}" y2="${y(v)}" stroke="#e1e0d9"/><text x="${x0 + left - 8}" y="${y(v) + 4}" text-anchor="end" fill="#898781" font-size="11">${v}</text>`).join("");
        const head = `<text x="${x0}" y="${y0 + 16}" fill="#0b0b0b" font-size="13" font-weight="600">${titled(part)}</text>`;
        if (!points.length) return head + grid;
        const [last, value] = points.at(-1);
        return head + grid + `<path d="M${points.map(([n, v]) => `${x(n).toFixed(1)} ${y(v).toFixed(1)}`).join("L")}" fill="none" stroke="#257de0" stroke-width="2" stroke-linejoin="round"/>` +
            `<circle cx="${x(last)}" cy="${y(value)}" r="4" fill="#257de0" stroke="#fcfcfb" stroke-width="2"/><text x="${x(last) + 9}" y="${y(value) + 5}" fill="#0b0b0b" font-size="14" font-weight="600">${value}</text>`;
    });
    const w = 16 + columns * wide, h = 38 + Math.ceil(charts.length / columns) * high;
    const span = shown.length ? `${shown[0].date.slice(0, 10)} to ${shown.at(-1).date.slice(0, 10)}, ${shown.length === 1 ? "1 merge" : `${shown.length} merges`}, oldest at the left` : "";
    return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${w} ${h}" width="${w}" height="${h}" font-family="system-ui, sans-serif"><rect width="${w}" height="${h}" rx="8" fill="#fcfcfb"/>${charts.join("")}<text x="16" y="${h - 12}" fill="#52514e" font-size="12">Score, 0 to 100. ${span}</text></svg>\n`;
}

const answersOf = ({name, cases}) => ({name, cases: cases.map(({test, group, title, label, next, name, particles, asked}) => ({test, group, title, label, next, name, particles, asked}))});

// Puts a run into the folder and makes its page anew. A commit that is rated again takes the place of its first rating.
export function keep(run, folder, {commit, date, title}, repository) {
    const {cases} = answersOf(run);
    mkdirSync(join(folder, "runs"), {recursive: true});
    const when = new Date(date).toISOString();
    writeFileSync(join(folder, "runs", `${when.slice(0, 19).replaceAll(":", "")}-${commit.slice(0, 7)}.json`), JSON.stringify({commit, date: when, title, cases}) + "\n");
    const runs = readdirSync(join(folder, "runs")).sort().map(file => read(join(folder, "runs", file)));
    writeFileSync(join(folder, "README.md"), history(runs, repository));
    writeFileSync(join(folder, "trend.svg"), trend(runs));
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
    const [what, one, other, ...rest] = process.argv.slice(2);
    const named = name => rest[rest.indexOf(name) + 1];
    if (what === "page" && one) process.stdout.write(pageOf([one, other].filter(Boolean).map(read)));
    else if (what === "compare" && other) process.stdout.write(compare(read(one), read(other), rest[0], ...rest.slice(1, 3).map(file => file === "none" ? undefined : read(file))));
    else if (what === "answers" && one) process.stdout.write(JSON.stringify(answersOf(read(one))));
    else if (what === "keep" && ["--commit", "--date", "--title"].every(n => rest.includes(n)))
        keep(read(one), other, {commit: named("--commit"), date: named("--date"), title: named("--title")}, `https://github.com/${process.env.GITHUB_REPOSITORY ?? "sstarosz/Twintailor"}`);
    else {
        console.error("Say page [earlier run.json] <run.json>, compare <earlier run.json> <run.json> [link] [earlier sizes.json or none] [sizes.json], answers <run.json>, or keep <run.json> <folder> --commit <sha> --date <when> --title <text>.");
        process.exit(2);
    }
}
