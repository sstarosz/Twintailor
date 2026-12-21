# Solver rating · protocol 1

Use this offline tool to compare changes to the current XPBD solver. The rating is continuous. A high score means the selected failure modes were less visible on this workload. It cannot certify fit, material accuracy, collision freedom or interactivity. The weights and scales below are engineering choices. Freeze them for comparisons, and version any change.

## Run

Use Python 3.11+ with only the standard library. Run from the isolated worktree. The collector launches a headless Release cloth probe, never the GUI. A matching probe needs the sleeve1 fixture with ROLL and UP output, plus the same samples and avatar assets. The frozen harness is in the isolated build snapshots. A plain older main probe lacks sleeve1. Build the matching harness against the solver being tested in a separate checkout.

```powershell
$tool = "tests/solver_rating"
$probe = "out/rating/feature/build/tests/probes/Release/twintailor_cloth_probe.exe"
python -B "$tool/collect.py" $probe out/rating/candidate
python -B "$tool/rate.py" Main=out/rating/run-main Candidate=out/rating/candidate --out out/rating/compare
python -B "$tool/test_rate.py"
```

Choose a fresh collection directory each time. Use --repeat Candidate=out/rating/second after collecting the same binary twice. Run directories contain executable SHA-256, CSV time histories, end meshes and probe logs. The report writes index.html and results.json. Use any number of label=directory arguments, baseline first. The tool rejects incomplete data, broken simulations, mismatched sample times, inconsistent labels, mesh counts or initial summaries. These are recording-integrity checks. A broken trial is unscored and must be investigated. Matching summaries cannot prove identical topology, fabric or assets. Keep these fixed.

## Workload and scores

Each of eight fixtures has equal weight. Six are built-in sample numbers 1, 2, 6, 7, 9 and 12. The others are a round drape test and one rolled sleeve. Particle distance is 2 cm. Observe 4 s at 60 Hz with a sample every 0.25 s. The sleeve also has four 12 cm hand movements, release samples and 120 final settling steps. The extra stage ends at 11.333 s. Clear PULLS, NOLED, XT, CARRY and KEPT in the child process. The initial arrangement is logged separately because it can already intersect.

Use 100 / (1 + error / scale) per sample. Zero error earns 100, a scale-sized error earns 50. Average the credits, not the errors. The default late window is 2–4 s inclusive. The following weights are normalized over applicable dimensions for each fixture.

| Dimension | Weight | Measurement |
| --- | ---: | --- |
| Cloth crossings | 40 | Late count, scale 2 crossings. Sleeve uses half final and half mean over eight hold/release readings. Multiply by mean hand tracking credit max(0, 1 − abs(lift − 12)/12) in cm. |
| Body penetration | 20 | Late mean of two credits, maximum depth inside the avatar (1 mm scale) and vertex count inside (2 scale). Positive clearance incurs no penalty. Omit for plate drape. |
| Seam gap | 20 | Late maximum stitch separation per observation, 1 mm scale. Omit on seamless cloth. |
| Closure | 10 | Percentage of 16 observations marked sewn during 0.25–4 s, omitted on seamless cloth. |
| Residual motion | 10 | Fastest vertex in the four observations after 3 s through 4 s, 5 cm/s scale. |

For the sleeve, body, gap and motion each average their normal window with the final post-roll reading. The report shows the final crossing sum alongside averaged scores. This sum is sensitive to mesh size and the worst case. The score discounts large counts and weights cases equally, so the two can move in opposite directions. Inspect both. In particular a frozen or over-damped solver can score well on settling. The probe observes discrete poses and can miss transient defects. Stretch, lowest and highest point, hand response and step times are diagnostics. Timing covers the initial 4 s only. Builds and other activity ran concurrently, so rerun alone for performance conclusions.

## Physical references

The drape diagnostic follows the [projected-area coefficient](https://www.sciencedirect.com/topics/engineering/drape-coefficient). Project the simulated cloth triangles onto the horizontal plane. Merge overlapping spans at 0.5 mm scanline spacing. Subtract the nominal support area and divide by the nominal free flat area. This custom 60 cm diameter specimen and 24 cm support differ from conventional test geometry. Compare like for like. With a matching measured swatch, add --drape-pct NUMBER to rate.py for absolute percentage-point differences. No target is invented. A higher coefficient alone does not mean greater realism.

For material validation, also measure bending by direction using [ASTM D1388](https://store.astm.org/standards/d1388) and compare simulated and recorded motion under matched excitation as in [Benchmarking the Sim-to-Real Gap in Cloth Manipulation](https://arxiv.org/abs/2310.09543). Neither laboratory test is included in this engineering score.

## Recorded snapshots

Local main is 2716eb57. The working feature snapshot is fix/cloth-through-cloth at 72161f61 plus the four unstaged files copied into a private source archive. Its Solver.cpp SHA-256 is FE95B1654A3F6AD0F0CF85E028DAE04F9078DC3755B4866E05347B0AB4D13A69. The hand, contact exclusions around sharp folds and seams, and propagation through layers are changing in this branch. See decision 0116 for the committed seam and plane changes. The feature snapshot is time-specific.

The through-b4 GUI SHA-256 is 32162E05594079376FDA6B5C2683188467280CC8B744929337BF517B179228A8. It matches the local Release GUI. B4 reconstruction uses 72161f61 plus out/through-trial.patch (SHA-256 A7567C3BD4D05A11198B65F3A6D1880EF9CA1F8E9AC1AEEDE821378ABAA22672). The patch matches the saved build time. Touching.cpp, Touching.h and the LF version of Solver.h match the PDB checksums. Solver.cpp does not match under LF or CRLF normalization, so the reconstruction is provisional. No GUI was driven. All three use the same normalized ClothProbe.cpp blob 40000e2b and Release CMake target twintailor_cloth_probe, TWINTAILOR_WINDOW=OFF with MSVC 19.51. The comparison uses the current probe as an overlay on local main. Only the private copies under out/rating were built.

With eight cases run twice on each build the individual scores repeated exactly. Main scored 77.24, B4 reconstruction 74.76, feature snapshot 80.30. The feature advantage reverses to −2.89 points without the fitted shirt. Investigate the T-shirt and waistband before calling it a general improvement. Use the fixed recordings to rate future runs and keep a separate holdout set of user garments.
