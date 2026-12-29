// Tests of rating.mjs, run by CTest where Node.js is found.

import {strict as assert} from "node:assert";
import {mkdtempSync, readFileSync, readdirSync, rmSync} from "node:fs";
import {tmpdir} from "node:os";
import {join} from "node:path";
import {test} from "node:test";
import {gunzipSync} from "node:zlib";
import {compare, keep, pageOf} from "./rating.mjs";

const {slab, rimOf, openRim} = new Function(readFileSync(new URL("physics.html", import.meta.url), "utf8")
    .match(/<script id="slab">([\s\S]*?)<\/script>/)[1] + "; return {slab, rimOf, openRim};")();
const {entryOf} = new Function(readFileSync(new URL("physics.html", import.meta.url), "utf8")
    .match(/<script id="entries">([\s\S]*?)<\/script>/)[1] + "; return {entryOf};")();

const answer = (points, more = {}) => ({what: "angle", right: 90, got: points, unit: "degrees", points, onTheWay: false, ...more});
const run = (name, ...cases) => ({name, cases: cases.map((asked, i) => ({test: "fold", group: "folds", name: `set-up ${i}`, particles: 2, ms: 1, frames: [[1, 2, 3]], asked}))});

test("the same run twice is safe", () => {
    assert.match(compare(run("main", [answer(80)]), run("mine", [answer(80)])), /Safe[\s\S]*\| Keeps a fold \| 80 \| 80 \| = \|/);
});
test("a set-up that ends 10 points lower is to be investigated, and is named with what became worse", () => {
    const said = compare(run("main", [answer(80)], [answer(90)]), run("mine", [answer(60)], [answer(90)]), "https://page");
    assert.match(said, /Investigate 1 set-up\n/);
    assert.match(said, /set-up 0, 2 cm \| 80 → 60 \| angle: 80\.0 degrees → 60\.0 degrees \(right: 90\.0 degrees\)/);
    assert.match(said, /\(https:\/\/page\)/);
    assert.doesNotMatch(said, /set-up 1,/);
});
test("a set-up that ends by chance at one size says so beside its fall", () => {
    const belt = points => ({name: "main", cases: [{test: "layers", group: "layers", name: "a sheet folded over itself by a hand at 25 cm/s", particles: 2, ms: 1, asked: [answer(points)]}]});
    assert.match(compare(belt(80), belt(35)), /at 25 cm\/s, 2 cm 🎲 \(\d+ to \d+\) \| 80 → 35[\s\S]*says nothing by itself/);
    assert.match(compare(belt(80), belt(35)), /Have a look at 1 set-up\n/);
    assert.match(compare(belt(80), belt(10)), /Investigate 1 set-up\n/);
    assert.doesNotMatch(compare(run("main", [answer(80)]), run("mine", [answer(60)])), /🎲/);
});
test("set-ups that end by chance are judged by their average over many sizes", () => {
    const at = points => ({name: "main", cases: points.map((p, i) => ({test: "layers", group: "layers", name: "a sheet folded over itself by a hand at 25 cm/s", particles: 1.9 + i / 50, ms: 1, asked: [answer(p)]}))});
    const one = points => ({name: "main", cases: [{...at([points]).cases[0], particles: 2}]});
    const before = at([20, 80, 30, 70, 50, 40, 60, 50]);
    assert.match(compare(one(80), one(10), "", before, at([80, 20, 70, 30, 40, 50, 50, 60])), /Have a look at 1 set-up\n[\s\S]*None is clearly better or worse/);
    assert.match(compare(one(50), one(50), "", before, at([5, 50, 10, 45, 25, 15, 35, 25])), /Investigate 1 set-up\n[\s\S]*\| 50 → 26 \| ▼ 24 \|/);
});
test("main without a run at many sizes is said, as nothing is averaged then", () => {
    const one = run("main", [answer(80)]);
    assert.match(compare(one, one, "", undefined, one), /averages[^\n]*are not compared: main was not rated at 16 sizes yet/);
    assert.doesNotMatch(compare(one, one, "", one, one), /not compared/);
});
test("a check that is passed does not hide a wrong answer, and one that is failed counts", () => {
    const still = points => answer(points, {what: "speed of the fastest particle at the end", right: 0});
    assert.match(compare(run("main", [answer(20), still(100)]), run("mine", [answer(100), still(25)])), /\| Keeps a fold \| 20 \| 50 \| ▲ 30 \|/);
});
test("every group weighs the same in the score of all set-ups", () => {
    const made = run("main", [answer(100)], [answer(100)], [answer(100)], [answer(40)]);
    made.cases[3].group = "wrinkles";
    assert.match(compare(made, made), /\*\*All set-ups\*\* \| \*\*70\*\*/);
});
test("a set-up whose cloth is lost says so in words", () => {
    assert.match(compare(run("main", [answer(80)]), run("mine", [answer(0, {got: -999})])), /angle: 80\.0 degrees → the cloth is lost \(right: 90\.0 degrees\)/);
});
test("a set-up that ends a little lower is worth a look", () => {
    assert.match(compare(run("main", [answer(80)]), run("mine", [answer(74)])), /Have a look at 1 set-up\n/);
});
test("what happens on the way does not count", () => {
    assert.match(compare(run("main", [answer(80), answer(90, {onTheWay: true})]), run("mine", [answer(80), answer(5, {onTheWay: true})])), /Safe/);
});
test("a set-up that main does not have moves no average", () => {
    assert.match(compare(run("main", [answer(80)]), run("mine", [answer(80)], [answer(10)])), /Safe[\s\S]*\*\*All set-ups\*\* \| \*\*80\*\* \| \*\*80\*\*/);
});
test("set-ups that main does not have are counted and named, with their score at each size of particles", () => {
    const mine = run("mine", [answer(80)], [answer(10)], [answer(60)]);
    Object.assign(mine.cases[2], {name: "set-up 1", particles: 1});
    const said = compare(run("main", [answer(80)]), mine);
    assert.match(said, /Safe, 1 set-up added\n/);
    assert.match(said, /\| Added \| Score \|\n\| --- \| --- \|\n\| Keeps a fold: set-up 1 \| 2 cm: 10, 1 cm: 60 \|\n/);
    assert.doesNotMatch(said, /taken away|renamed|<details>/i);
});
test("set-ups that only main has are named as taken away", () => {
    const said = compare(run("main", [answer(80)], [answer(70)]), run("mine", [answer(80)]));
    assert.match(said, /Safe, 1 set-up taken away\n/);
    assert.match(said, /\| Taken away \| Score \|\n\| --- \| --- \|\n\| [^|]*: set-up 1 \| 2 cm: 70 \|/);
    assert.doesNotMatch(said, /added/i);
});
test("a comment on the same set-ups says nothing of added ones", () => {
    assert.doesNotMatch(compare(run("main", [answer(80)]), run("mine", [answer(80)])), /added|taken away/i);
});
test("more than ten added names are folded away", () => {
    const many = Array.from({length: 12}, () => [answer(80)]);
    assert.match(compare(run("main", many[0]), run("mine", ...many)), /<details><summary>Added: 11 set-ups<\/summary>\n\n\| Added/);
});
test("a set-up for the next milestone has a score of its own, and moves neither the verdict nor another score", () => {
    const withArm = (name, points) => {
        const made = run(name, [answer(80)], [answer(points)]);
        made.cases.forEach(c => Object.assign(c, {test: "body", group: "body"}));
        made.cases[1].name = "a sheet on an arm that rises in 1.5 s";
        return made;
    };
    const said = compare(withArm("main", 60), withArm("mine", 10));
    assert.match(said, /Safe/);
    assert.match(said, /\| Lies on a body \| 80 \| 80 \| = \|/);
    assert.match(said, /\*\*All set-ups\*\* \| \*\*80\*\* \| \*\*80\*\*/);
    assert.match(said, /\| Next milestone, not in All \| 60 \| 10 \| ▼ 50 \|/);
});
test("the page has the answers before the films, and first the films of what became worse", () => {
    const made = pageOf([run("main", [answer(80)], [answer(90)]), run("mine", [answer(80)], [answer(20)])]);
    const films = [...made.matchAll(/<script type="text\/plain" id="([^"]*)">([^<]*)</g)];
    assert.deepEqual(films.map(f => f[1]), ["film-0-1", "film-1-1", "film-0-0", "film-1-0"]);
    assert.ok(made.indexOf('"film":"film-1-1"') < films[0].index);
    assert.deepEqual(JSON.parse(gunzipSync(Buffer.from(films[0][2], "base64"))), {frames: [[1, 2, 3]]});
    assert.doesNotMatch(made.slice(0, films[0].index), /\/\*RUNS\*\/|"frames"/);
});
test("a set-up is in the group it names, and a group the page does not know is shown by its id", () => {
    const named = (group, name) => ({test: "any", group, name, particles: 2, ms: 1, frames: [[1, 2, 3]], asked: [answer(80)]}), of = cases => ({name: "main", cases});
    const some = [named("slides", "straight post, a band"), named("slides", "17 degrees"), named("layers", "three sheets hung between two arms"), named("body", "a sheet hung over a ball"), named("repairs", "two sleeves"), named("brand new", "a thing")];
    const said = compare(of(some), of(some));
    for (const [group] of [["Sticks and slides"], ["Layers stay apart"], ["Lies on a body"], ["Repairs"]]) assert.match(said, new RegExp(`\\| ${group} \\| 80 \\| 80 \\| = \\|`));
    assert.match(compare(of(some), of([...some, named("brand new", "another")])), /\| brand new: another \| 2 cm: 80 \|/);
});
test("the page has the day a set-up was added and what it says and tests with the answers, to sort by before a film is open", () => {
    const mine = run("mine", [answer(80)]);
    Object.assign(mine.cases[0], {added: "2026-12-22", says: "It should stop.", properties: ["friction"]});
    const made = pageOf([mine]), film = made.indexOf('<script type="text/plain"');
    assert.match(made.slice(0, film), /"added":"2026-12-22","says":"It should stop\."/);
    assert.match(made.slice(0, film), /"properties":\["friction"\]/);
    assert.doesNotMatch(made.slice(film), /"added"|"says"|"properties"/);
});

test("set-ups that ask one question are one entry of the page, told apart by what differs, and any other is an entry of its own", () => {
    const entry = (test, name) => (({title, label}) => [title, label])(entryOf({test, name}));
    assert.deepEqual(entry("body", "a hung sheet that starts 3 cm deep in a ball"), ["Starts deep in a body", "ball, 3 cm"]);
    assert.deepEqual(entry("body", "a trouser leg of two halves that starts 8 cm deep in a thigh"), ["Starts deep in a body", "thigh, 8 cm"]);
    assert.deepEqual(entry("brand new", "a thing nobody thought of"), ["A thing nobody thought of", ""]);
});
test("flat cloth is drawn with its faces half a thickness off on both sides, and a rim along its outline alone", () => {
    const square = [0, 5, 0, 0, 5, 1, 1, 5, 1, 1, 5, 0], triangles = [0, 1, 2, 0, 2, 3], half = [0.15, 0.15, 0.15, 0.15];
    const {over, under} = slab(square, triangles, half), heights = face => [1, 4, 7, 10].map(i => +face[i].toFixed(6));
    assert.deepEqual(heights(over), [5.15, 5.15, 5.15, 5.15]);
    assert.deepEqual(heights(under), [4.85, 4.85, 4.85, 4.85]);
    assert.deepEqual(rimOf(triangles).map(([a, b, t]) => `${a}-${b} of ${t}`).sort(), ["0-1 of 0", "1-2 of 0", "2-3 of 1", "3-0 of 1"]);
});
test("two pieces joined by a shut seam are drawn as one cloth: one face across the seam and no rim along it", () => {
    // A floor piece and a wall piece, each with points of its own, at the same places along x = 1.
    const points = [0, 0, 0, 1, 0, 0, 1, 0, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 1, 1, 1, 1, 0, 1];
    const triangles = [0, 2, 1, 0, 3, 2, 4, 6, 5, 4, 7, 6], half = new Array(8).fill(0.1);
    const {over, same} = slab(points, triangles, half), at = v => [0, 1, 2].map(d => +over[3 * v + d].toFixed(6));
    assert.deepEqual([...same], [0, 1, 2, 3, 1, 5, 6, 2]);
    assert.deepEqual(at(4), at(1));
    assert.deepEqual(at(7), at(2));
    assert.deepEqual(openRim(rimOf(triangles), same).length, 6);
});
test("two pieces sewn at an edge and lying flat on each other have one face round that edge", () => {
    // As a pillowcase at its side: the lower piece faces down and the upper one up, joined along x = 1.
    const points = [0, 0, 0, 1, 0, 0, 1, 0, 1, 0, 0, 1, 0, 0.02, 0, 1, 0, 0, 1, 0, 1, 0, 0.02, 1];
    const triangles = [0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6], half = new Array(8).fill(0.1);
    const {over, under} = slab(points, triangles, half), at = (face, v) => [0, 1, 2].map(d => +face[3 * v + d].toFixed(6));
    assert.deepEqual(at(over, 5), at(over, 1));
    assert.deepEqual(at(under, 5), at(under, 1));
    assert.ok(at(over, 1)[0] > 1.15 && Math.abs(at(over, 1)[1] - 0.01) < 0.02, "the outer face goes round the outside of the edge, as far off as at a sharp fold");
});
test("cloth folded square is as thick beside the fold as elsewhere", () => {
    // Two squares that share the side from 0 to 1: one lies in x, the other stands in y.
    const points = [0, 0, 0, 0, 0, 1, 1, 0, 1, 1, 0, 0, 0, 1, 1, 0, 1, 0], triangles = [0, 1, 2, 0, 2, 3, 1, 0, 5, 1, 5, 4];
    const {over} = slab(points, triangles, Array(6).fill(0.1));
    assert.ok(Math.abs(Math.abs(over[0]) - 0.1) < 1e-6 && Math.abs(Math.abs(over[1]) - 0.1) < 1e-6, `${over.slice(0, 3)}`);
});
test("each merge is kept without its film, once, and the page has the newest first with what it won", () => {
    const folder = mkdtempSync(join(tmpdir(), "rating-"));
    try {
        const add = (points, commit, date, title) => keep(run("main", [answer(points)]), folder, {commit, date, title}, "https://github.com/o/r");
        add(70, "b".repeat(40), "2026-12-22T10:00:00+01:00", "Second | <b>@you</b> (#12)");
        add(50, "a".repeat(40), "2026-12-21T10:00:00Z", "First");
        add(70, "b".repeat(40), "2026-12-22T10:00:00+01:00", "Second | <b>@you</b> (#12)");
        const files = readdirSync(join(folder, "runs"));
        assert.deepEqual(files, ["2026-12-21T100000-aaaaaaa.json", "2026-12-22T090000-bbbbbbb.json"]);
        assert.doesNotMatch(readFileSync(join(folder, "runs", files[0]), "utf8"), /frames/);
        const rows = readFileSync(join(folder, "README.md"), "utf8").split("\n").filter(line => /^\| 2026/.test(line));
        assert.match(rows[0], /^\| 2026-12-22 .*Second &#124; &#60;b&#62;&#64;you.*\[#12\]\(https:\/\/github\.com\/o\/r\/pull\/12\)\) \| \*\*70\*\* ▲ 20 \|/);
        assert.match(rows[1], /First \| 50 \|/);
        assert.match(readFileSync(join(folder, "trend.svg"), "utf8"), /2 merges/);
    } finally {
        rmSync(folder, {recursive: true});
    }
});
