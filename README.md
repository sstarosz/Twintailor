# How the cloth solver does on physics, over time

Each merge to `main` is rated on small set-ups with a known right answer. 100 is right; 50 is as far off as is hard to accept.
What is asked, and how it is scored: [the cloth's physics](https://github.com/sstarosz/Twintailor/blob/main/docs/cloth-physics.md).

![Score of each test at each merge; the numbers are in the table below](trend.svg)

▲ and ▼ are the points won and lost since the merge before, over the set-ups both have. The time of a step is not counted.

| Merged | Change | All | A fold, at a seam and at a crease | Cloth against cloth | Cloth sewn over other cloth | Friction on a slope | A seam that closes | Stretch | Stiffness | Cloth on a body | A piece with several seams | Where seams meet | A stretched band, as at a waist | Wrinkles | Fast cloth | Cloth at rest | Next milestone, not in All |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2026-12-23 | [`17fcca9`](https://github.com/sstarosz/Twintailor/commit/17fcca9113669d148967ca795cac93ddcc6a5ee3) The shirt samples' collar stand is curved and as long as the neckline ([#567](https://github.com/sstarosz/Twintailor/pull/567)) | 88 | 97 | 65 | 81 | 95 | 92 | 95 | 81 | 99 | 95 | 100 | 92 | 84 | 51 | 73 | 8 |
| 2026-12-23 | [`28ff588`](https://github.com/sstarosz/Twintailor/commit/28ff58890e879cbc2bf383d97e288796fb250148) Ask the physics rating harder questions ([#565](https://github.com/sstarosz/Twintailor/pull/565)) | 88 | 97 | 65 | 81 | 95 | 92 | 95 | 81 | 99 | 95 | 100 | 92 | 84 | 51 | 73 | 8 |
| 2026-12-22 | [`732e97a`](https://github.com/sstarosz/Twintailor/commit/732e97aba1e2d12f2c952d0b2288aa13affc2043) The rating asks about cloth sewn over other cloth, and speed never changes the result ([#557](https://github.com/sstarosz/Twintailor/pull/557)) | 91 | 97 | 62 | 93 | 95 | 92 | 95 | 81 | 99 | 95 | 100 | 92 |  |  |  | 8 |
| 2026-12-22 | [`32a7cf7`](https://github.com/sstarosz/Twintailor/commit/32a7cf7f457b477643c2d10daf2f041f0cb03310) Twintailor builds and runs on Linux, with GCC and Clang ([#556](https://github.com/sstarosz/Twintailor/pull/556)) | 91 | 97 | 62 |  | 95 | 92 | 95 | 81 | 99 | 95 | 100 | 92 |  |  |  | 8 |
| 2026-12-22 | [`94eb39e`](https://github.com/sstarosz/Twintailor/commit/94eb39e9c74634f49bca4bd29a39cd3092dd6fb3) A cloth keeps its sub-steps from first to last, so a sewn garment no longer drops ([#555](https://github.com/sstarosz/Twintailor/pull/555)) | 91 | 97 | 62 |  | 95 | 92 | 95 | 81 | 99 | 95 | 100 | 92 |  |  |  | 8 |
| 2026-12-22 | [`32debb4`](https://github.com/sstarosz/Twintailor/commit/32debb4a2d801c0ab2a4f9980dde4d0d4aacd026) A closed seam is one row of points, in the solver and in the exported file ([#553](https://github.com/sstarosz/Twintailor/pull/553)) | 91 | 97 | 62 |  | 95 | 92 | 95 | 81 | 99 | 95 | **100** ▲ 1 | 92 |  |  |  | 8 |
| 2026-12-22 | [`d64e6a3`](https://github.com/sstarosz/Twintailor/commit/d64e6a327d8d6eafac7714773949b5c78e13bced) The rating page draws cloth as thick as it is, and its sleeves fit closely ([#552](https://github.com/sstarosz/Twintailor/pull/552)) | 91 | 97 | 62 |  | 95 | 92 | 95 | 81 | 99 | 95 | 99 | 92 |  |  |  | 8 |
| 2026-12-22 | [`73608f9`](https://github.com/sstarosz/Twintailor/commit/73608f9c65ef83343ca51a13577883839eae8caa) No skin shows a second after Play, and seams stay shut once they meet ([#551](https://github.com/sstarosz/Twintailor/pull/551)) | 91 | 97 | 61 |  | 95 | 92 | 95 | 81 | 99 | 95 | 99 | 92 |  |  |  | 8 |
| 2026-12-22 | [`1b352ff`](https://github.com/sstarosz/Twintailor/commit/1b352ff360da616ff24b59e19a92a3b198565d2a) Layers of cloth lie nearer each other, and a School uniform sample ([#550](https://github.com/sstarosz/Twintailor/pull/550)) | 91 | **97** ▲ 1 | **61** ▲ 2 |  | 95 | 92 | 95 | 81 | 99 | **95** ▼ 1 | **99** ▼ 1 | 92 |  |  |  | 8 |
| 2026-12-22 | [`5a4111c`](https://github.com/sstarosz/Twintailor/commit/5a4111c739be32ef914bbb30755fe369a9b32cac) The physics rating has a camera, and a score apart for the next milestone ([#547](https://github.com/sstarosz/Twintailor/pull/547)) | 91 | 96 | 53 |  | 95 | 92 | 95 | 81 | 99 | 96 | 100 | 92 |  |  |  | 8 |
| 2026-12-22 | [`faf02f1`](https://github.com/sstarosz/Twintailor/commit/faf02f1447b09e95ae4f436aa605ce0f1d83f653) The rating's page on GitHub shows its answers at once ([#546](https://github.com/sstarosz/Twintailor/pull/546)) | 91 | 96 | 53 |  | 95 | 92 | 95 | 81 | 99 | 96 | 100 | 92 |  |  |  | 8 |
| 2026-12-22 | [`05b1e62`](https://github.com/sstarosz/Twintailor/commit/05b1e62e7ffa001efeed5f29cfc7e3e0d1ad3e23) The solver is rated on physics at each merge, and a change of it beside main ([#545](https://github.com/sstarosz/Twintailor/pull/545)) | 91 | 96 | 53 |  | 95 | 92 | 95 | 81 | 99 | 96 | 100 | 92 |  |  |  | 8 |

Written by `tests/probes/rating.mjs`; every answer is in [`runs`](runs).
