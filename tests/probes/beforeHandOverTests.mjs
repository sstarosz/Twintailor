import assert from 'node:assert/strict';
import test from 'node:test';
import { slowerSteps } from './beforeHandOver.mjs';

const answer = (title, search, whole, change) => `
${title}: 30 sub-steps, 647 pairs of near cloth; the cloth goes ANOTHER way than before
  ms a step                measured  change  4 cores  change  8 cores  change
  Search cloth near cloth      5.00   +0.0%     4.00   +0.0%${search}
  Bends and folds              1.00   -1.0%     1.00   -1.0%     1.00   -1.0%
  the whole step              15.24   +4.0%    10.55  +14.2%${whole.padStart(9)} ${change.padStart(6)}%
    of it on one core alone     6.06  +13.2%     4.92  +23.9%     4.95  +99.0%
`;

test('a step that takes a quarter longer on 8 cores is worse, and the part that does it is named', () => {
    const [found, ...others] = slowerSteps(answer('9. T-shirt, worn', '     3.00 +100.0%', '10.00', '+25.0'));
    assert.deepEqual(others, []);
    assert.equal(found.rank, 'WORSE');
    assert.equal(found.text, '9. T-shirt, worn: a step takes 25 % longer than on main (10.0 ms, main 8.0), most of it in "Search cloth near cloth"');
});

test('a step a tenth longer is one to look at, and a smaller loss is told as a number', () => {
    assert.equal(slowerSteps(answer('9. T-shirt, worn', '     3.00  +10.0%', '7.62', '+14.7'))[0].rank, 'LOOK');
    assert.deepEqual(slowerSteps(answer('9. T-shirt, worn', '     3.00  +10.0%', '7.00', '+7.0')), [{ rank: 'fine', text: 'a step takes at most 7 % longer than on main' }]);
});

test('the first step counts only where it takes twice as long, and an answer that cannot be read is not taken for a good one', () => {
    const others = answer('9. T-shirt, worn', '     3.00   +0.0%', '7.00', '-7.0');
    assert.deepEqual(slowerSteps(answer('9. T-shirt, first step after Play', '     3.00   +0.0%', '90.00', '+30.0') + others).map(({ rank }) => rank), ['fine']);
    assert.deepEqual(slowerSteps(answer('9. T-shirt, first step after Play', '     3.00   +0.0%', '46.00', '+361.0') + others).map(({ text }) => text)[0], '9. T-shirt, first step after Play: 46 ms, main 10 ms');
    assert.equal(slowerSteps('The program was changed and says something else.')[0].rank, 'WORSE');
});
