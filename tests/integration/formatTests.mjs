// Types of several arguments go through clang-format in one piece (cmake/format.mjs).

import assert from 'node:assert/strict';
import { test } from 'node:test';

import { withTypes, withWords } from '../../cmake/format.mjs';

test('a type of several arguments is one word of its length, and comes back in its place', () => {
    const before = 'std::expected<void, std::string> save(const std::map<int, std::pair<int, int>>& m);';
    const { text, types } = withWords(before);
    assert.deepEqual(types, ['std::expected<void, std::string>', 'std::map<int, std::pair<int, int>>']);
    assert.equal(text.length, before.length);
    assert.ok(!text.includes('<'));
    assert.equal(withTypes(text, types), before);
});

test('a type that was broken at its comma becomes one line again', () => {
    const { text, types } = withWords('std::expected<void,\n              std::string> save();');
    assert.equal(withTypes(text, types), 'std::expected<void, std::string> save();');
});

test('comparisons, comments, strings and types of one argument are left alone', () => {
    for (const code of ['if (a < b && c > d) {', 'f(a < b, c > d);', '// a map<int, int> of them', 'f("pair<int, int>");', 'std::vector<int> v;'])
        assert.deepEqual(withWords(code), { text: code, types: [] });
});
