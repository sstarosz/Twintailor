# Cloth solver examination • protocol 2

This is an opt-in comparison for solver development. Use the same probe and assets on both builds. A score summarizes the failure modes in this workload. It is not a percentage of physical realism. Scores from different profiles or protocol 1 are not interchangeable.

## Suggested development loop

1. Build the Release cloth probe with the test fixtures in this proposal. Take a full baseline on the agreed main revision. Archive its recording directory alongside the build ID.
2. While iterating, run the quick profile against that full baseline. It automatically selects the eight matching cases. Look at raw regressions, especially final crossings, before relying on the average.
3. Before merging solver changes, run the full profile. Review the family deltas, the result without each case, timing, fold curves and mesh sensitivity. Inspect affected OBJ files alongside the counts. Keep this optional and outside normal build or pass/fail CI.
4. For a solver comparison, keep geometry, patterns, materials, units, timestep, assets, compiler configuration and hardware fixed. If a fixture or the scoring rule changes, version the protocol and regenerate both sides. Retain the prior recording for history.

Use Python 3.11+ with only the standard library. From a configured checkout in the project developer shell, the following PowerShell commands illustrate the workflow. Choose a new output directory for each run. After changing solver code, rebuild the probe before recording the candidate.

```powershell
$tool = "tests/solver_rating"
$build = "out/build/x64-win-msvc2026"
$probe = "$build/tests/probes/Release/twintailor_cloth_probe.exe"
cmake --build $build --config Release --target twintailor_cloth_probe
python -B "$tool/benchmark.py" $probe out/exams/base --profile full

# After rebuilding the candidate
python -B "$tool/benchmark.py" $probe out/exams/dev --baseline out/exams/base/recording
python -B "$tool/benchmark.py" $probe out/exams/review --baseline out/exams/base/recording --profile full
python -B -m unittest discover -s $tool
```

Open index.html in the output directory. results.json contains all observations and scoring details. The recording holds CSV, logs, OBJ meshes and matrix.json with SHA-256 digests of the executable and evidence. To rescore already captured data, run the following command. Append --quick to restrict full captures to the quick subset.

```powershell
python -B "$tool/compare.py" Main=out/matrix/run-main Candidate=out/matrix/run-feature --out out/exams/replay
```

The runner refuses incomplete, corrupt or incompatible recordings. A crash, invalid pattern, nonfinite value or timeout needs investigation and earns no ranking. There is no quality cutoff. Starting summaries include counts and extents. They cannot prove topology, pattern or material identity. A successful simulation can still have open seams or cross during unsampled steps.

## Workload

Every run samples a 4 s drape at 60 Hz every 0.25 s. Each handling case then adds a manipulation sequence. Each family contributes one fifth of the rating, with equal weights for its cases. The three spacings are 1.5, 2 and 2.5 cm.

| Family | Quick | Full additions |
| --- | --- | --- |
| Garments | T-shirt and fitted shirt at 2 cm | Waistband and skirt, T-shirt at the other two spacings |
| Layers | T-shirt and trousers | Fitted shirt and trousers |
| Handling | One sleeve roll | Two rolls with release and two with retained pins |
| Pleats | Knife pleats at 1.5 cm | Box pleats and knife creases at 1.5 cm |
| Swatches | Poplin at 2 and 2.5 cm, silk at 2 cm | Poplin at 1.5 cm, wool suiting, denim and single jersey at 2 cm |

The full suite has 20 cases. It is a selected workload, not every combination. Fixed sample IDs are in matrix.py. Each case runs in a separate process. The initial garment arrangement can already intersect and is excluded from scoring.

## Scoring and interpretation

Per observation, a nonnegative defect x earns 100 / (1 + x / scale). Average the resulting credits from 2–4 s inclusive unless noted below. Rescale weights over applicable dimensions. The following scales and weights are proposed engineering choices.

- Cloth crossings use 40 weight units and a scale of two intersecting triangle pairs. Layered outfits split those 40 units equally between total crossings and crossings between panels of different wear orders. The latter is a proxy for inter-garment defects. It cannot detect intact garments worn in the wrong order.
- Body contact uses 20 units, averaging the credits for deepest penetration in mm (scale 1) and number of vertices inside (scale 2). Omit for swatches and strips.
- Stitched cases use 20 units for maximum gap in mm (scale 1) and 10 for percentage of the 16 post-start observations with state sewn.
- Residual motion uses 10 units. Average credits for the fastest vertex in cm/s (scale 5) at the four observations after 3 s. Stiff or over-damped cloth can score well here.
- Pleat cases add 40 units for the average of 100 × max(0, 1 − |ratio − 1|) across the three thirds and nine late samples. Ratio is total unsigned turn divided by total requested fold angle in a third. The report shows the history. This checks prescribed creases and cannot detect a reversed fold or certify spontaneous wrinkles.
- For each sleeve roll, grip the lowest point in each of four sectors, move it up 12 cm with an outward arc of 4 cm over 48 steps, hold 12 steps and release for 20. The pinned case retains each grip. Allow 120 final steps. Half of crossing credit uses the final reading, half uses all held and released readings. Multiply by mean tracking credit max(0, 1 − |lift − 12|/12). Body, gap and motion each average their normal window with the final observation.
- Count comparisons only make sense for corresponding meshes. Raw regressions appear even when a combined score improves. A continuous curve compresses large crossing counts. Watch the difference between 30 and 300 explicitly. Stretch and elapsed time are diagnostic. Mean step timing covers only the initial 4 s. Rerun on an idle machine for performance conclusions.

## Optional physical measurements

No measurements are required. The simulated swatches still give a mesh sensitivity check. Their engineering scores cover stability and crossings only. A different fabric coefficient is not automatically an improvement.

A physical swatch is an actual piece of fabric. If measurements become available, use the same material lot and a matching material preset. Record the setup, grain, environment and release method. This is a custom fixture, not a standardized laboratory test.

1. For the matching setup, centre a 600 mm diameter fabric disk horizontally 5 mm above a 240 mm diameter circular support and release without stretching. The simulated support is a pinned cloth disk. Record at 4 s.
2. From a scaled overhead silhouette, measure the union area A in square millimetres. Compute drape_pct = 100 × (A − π × 120²) / (π × (300² − 120²)). The simulation integrates projected triangle spans at 0.5 mm spacing without double-counting overlaps.
3. Measure the average vertical distance below the support plane in mm at evenly spaced marks around the fabric edge. The simulator averages rim vertices. The radial and height RMS values in results.json are standard deviations around that rim.
4. Copy swatches.csv and enter at least three independent releases per lot with unique trial IDs, one lot per fabric. Use the exact preset name from matrix.py. Supply the CSV via --lab to benchmark.py or compare.py. The report shows the mean, sample standard deviation and signed simulation errors in percentage points and mm. These comparisons remain separate from the engineering score.

The older eight-case tool remains documented in [protocol 1](PROTOCOL1.md). The current harness includes the sleeve workload originally developed on the feature branch. If that fixture lands independently, merge its changes once, keeping the rating CSV opt-in and checking probe equivalence before reusing a recording.

## History and solver performance

Use a persistent history file for each profile. Record the actual source revision of the probe you just built. The collector cannot infer a binary's source from the current checkout. For a build with local edits, append a snapshot ID such as +solver-9b73fdf9 to the base commit and archive those edits separately.

```powershell
$rev = git rev-parse HEAD
python -B "$tool/benchmark.py" $probe out/exams/baseline1 --profile full --revision $rev --machine dev01-release --history out/exams/full.json
# After changing commits and rebuilding
$rev = git rev-parse HEAD
python -B "$tool/benchmark.py" $probe out/exams/candidate1 --profile full --revision $rev --machine dev01-release --history out/exams/full.json --baseline out/exams/baseline1/recording
```

Open index.html, then Compare shapes, History or Performance. Keep the report folder together for offline use. The original recording directories are needed to regenerate or compare reports. To append existing measurements, use compare.py with --history and the same paths and labels used for rescoring. Use one writer at a time. History is ordered by UTC capture time, not Git ancestry. A repeat is a new observation, while importing identical evidence twice adds one entry. The history file includes full revision, executable digest, recording ID, machine, family and fixture scores. Older captures without source identity are unattributed. Use separate files for changed protocols, scoring rules, topology or starting configurations. Bump the series fingerprint version when changing score definitions.

### Reading the ratings

All three performance ratings are independent of engineering quality. Use one machine, compiler, power mode and thread configuration. Record several interleaved runs on an idle host before acting on small timing changes. Use the spread across repeats to judge noise. The first run can include cold caches. These are CPU wall times around the simulation step, excluding reporting and rendering. They cannot establish UI frame rate. Each case contributes equally to speed and pacing.

- Speed is 100 / (1 + median step ms / 16.667). A score of 50 uses the entire nominal 60 Hz frame. The raw percentage within that budget is shown separately.
- Pacing is 100 × median / nearest-rank p95. A uniformly slow solver can have good pacing. Inspect absolute p95 alongside the ratio.
- Scaling uses mean step time per triangle. For each of shirt and poplin, take 100 × min(1, coarse / medium, coarse / fine) using those normalized costs. Average the two results. Only the full profile contains both complete triples. This measures growth in cost, not correctness or absolute speed.
- Sleeve timing includes settling and manipulation. Handling p95 isolates the 80-step grab and release cycles. Older logs with only window averages have no timing rating.

### Comparing shapes

The optional --rating plus --obj probe records a little-endian uint32 step and XYZ float32 triples in centimetres per OBJ vertex at each sample. Captures include the arranged pose, 15-step intervals through step 240, each held and released sleeve position, and final settling. The viewer plays samples at equal display intervals. Use the time readout for simulated time. It shares a camera, world coordinates, zoom and sample index. Pick either build, drag to orbit, show triangle edges or enable the 0–50 mm displacement map. The shape table ranks cases by final RMS relative to the first build. Peak is the largest vertex displacement. RMS weights vertices equally. No rigid alignment is applied. These measurements locate differences and do not assign realism points.

The comparison checks matching triangle indices and matching initial float32 poses where available. Preserve vertex ordering and fixtures across builds. Older OBJ-only recordings allow just the final comparison and assume corresponding vertices from the same mesher. Re-record if correspondence is uncertain. Only the cloth is shown. The viewer cannot establish continuous collision freedom between samples.

## Repeated trials and quality versus performance

Use trials.py for decisions involving speed. Give it the actual Release probe binaries for each revision. The first build is the baseline. This workflow measures all builds again, even if a single earlier recording exists. Keep binary paths distinct and unchanged. Use the same probe instrumentation, settings, hardware and compiler. Leave the machine idle.

```powershell
$tool = "tests/solver_rating"
$base = "out/base/tests/probes/Release/twintailor_cloth_probe.exe"
$next = "out/next/tests/probes/Release/twintailor_cloth_probe.exe"
python -B "$tool/trials.py" --out out/exams/trial1 --profile quick --repeats 6 --warmup --machine dev01-release --history out/exams/quick-history.json --build Main $baseCommit $base --build Candidate $nextCommit $next
```

Set $baseCommit and $nextCommit to the exact source identifiers recorded when each executable was built. Use one --build triple for repeatability of a single version. Use --profile full for mesh scaling and all twenty cases. Three through 31 measured rounds are supported. Six is the default. Choose a multiple of the number of builds for equal exposure to each order position. Set the count before starting. Avoid stopping once a favorable result appears.

The runner creates a new directory and records plan.json, including the seed, order, binary hashes and declared revisions. Each block shuffles the builds and rotates their positions over successive rounds. A round runs every build serially on all fixtures. Each fixture starts a new process. --warmup adds one unscored round numbered zero. It can prime filesystem caches but cannot retain process state. All recorded rounds are kept, including outliers. Interrupted or incompatible sets cannot generate a complete rating. --collect-only captures without reporting.

Open index.html to explore the chart. The horizontal axis switches between speed rating, median ms and p95 ms. Higher quality and speed ratings are better. Lower times are better. Overall times are averages of per-case statistics, not percentiles of pooled steps. Each round links to its full report and interactive meshes. summary.json contains all observations and intervals. history.json stores individual runs unless a shared --history path is supplied. Use the following command to regenerate without running a simulation.

```powershell
python -B "$tool/trials.py" --out out/exams/trial1 --replay --history out/exams/quick-history.json
```

### Statistical interpretation

For each metric, take one observation per complete measured round. The 95% interval is mean ± t(0.975, n−1) × sample standard deviation / sqrt(n). The paired table applies that formula to each candidate minus the baseline inside each round. Inspect this interval directly to assess the direction of a difference. Overlap between the separate chart whiskers does not answer that question. A paired interval including zero leaves the direction uncertain. A practically small change may still be unimportant.

The estimates assume independent rounds and roughly normal observations or paired differences. Clock drift, sustained background work and thermal throttling can undermine those assumptions. Small experiments are exploratory. Each interval covers one metric, without a multiple-testing adjustment. Mean intervals are intersected with the known metric bounds. Original limits are stored in summary.json as raw_low and raw_high. Paired differences retain both signs. Identical results are marked explicitly. Repetition measures variation on this fixed suite, not uncertainty over different garments or physical ground truth.

## Controlled performance mode

Use this opt-in mode to compare speed on Windows with one processor group (at most 64 logical CPUs). It uses the Python standard library. Rebuild twintailor_cloth_probe from the same benchmark sources for each solver. Ordinary trials and replay of completed sessions still work without Windows counters.

```powershell
$tool = "tests/solver_rating"
python -B "$tool/trials.py" --performance --out out/exams/perf1 --profile quick --repeats 6 --machine dev01-release --history out/exams/perf-history.json --build Main $baseCommit $base --build Candidate $nextCommit $next
```

Use the binary paths and revision identifiers described under repeated trials. Each fixture starts a new process. Inside it, the probe advances a disposable cloth for 60 steps with the same mesh, placement, pins, excluded panels, fabric and body. It destroys that cloth and initializes the measurement from the original pose. The discarded steps do not enter the solver timings, mesh captures or scores. This exercises the initial drape, not the subsequent sleeve grabs. Override with --warmup-steps 1 through 240. The separate --warmup flag still adds an entire unscored round if requested.

The monitor samples system CPU counters for half a second before each process, then about twice a second until it exits. Background load is system busy time minus the probe process's kernel and user CPU time, divided by total logical CPU time. The readings include other applications, system work and the Python harness. No application names or window contents are recorded. The monitor covers the whole process including warm-up, checks and output. Step timings still cover only simulation steps. The collector does not change affinity, process priority or power settings.

### Reading the timing warning

Open index.html and expand the CPU and repeat stability section. The following initial thresholds are engineering choices. A single flag marks the timing session unreliable.

- Background CPU exceeds 20% for at least 20% of valid sampled time in any fixture. The preflight value is displayed separately.
- Counter coverage falls below 95% of observed time, the preflight sample is absent, or a gap exceeds 1.5 seconds.
- The sample standard deviation divided by the mean exceeds 15% for repeated median step times. Check each build and fixture, plus each build's average across fixtures.
- Absolute drift exceeds 20% for those same series. Drift compares the last half's mean with the first half's mean, leaving the middle observation out for odd counts.

The thresholds flag timing evidence only. They do not grade cloth behavior. A noisy session retains every round and interval in its local report and history.json. It skips the optional shared history. Keep a separate history for each profile and warm-up length. Replaying a session reads its saved settings automatically.

```powershell
python -B "$tool/trials.py" --out out/exams/perf1 --replay
```

Each round's matrix.json includes the raw CPU samples and warm-up durations. The top-level summary.json contains the timing status, flags, thresholds and per-case summaries. Missing or inconsistent warm-up markers invalidate the experiment. No flags means only that these checks found no problem. Aggregate CPU usage can miss single-core contention, GPU load, clock changes, thermal throttling and OS scheduling effects. Repeat a questionable comparison on an idle machine before making a speed claim.
