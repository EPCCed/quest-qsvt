# Task 2B3 — fresh-process RSS and profile sidecar mechanics

## Status and implementation commit

DONE. Commit `1fe5f03` adds the schema, process seam, runner, validators,
analyzer, immutable publication, and focused tests for fresh-process RSS and
separate profile-artifact evidence. This task changes benchmark and campaign
infrastructure only. It does not change a production solver, arithmetic path,
public or installed API, timing threshold, historical result, FFT backend, or
Caliper dependency.

## RED and review evidence

At the Task-2B2 base, the schema root admitted only timing rows, builds and runs
could not discriminate instrumentation or record kinds, the runner had no RSS
or profile operation, and neither the native nor frozen harnesses had a
one-shot no-work control. Focused tests first failed on those absent alternatives,
commands, validators, and child modes. The implementation then followed the
Task-2B3 fake-child/fake-tool TDD sequence before any host RSS observation was
used.

Independent review found and closed fail-open cases that ordinary happy-path
tests did not expose:

1. RSS commands could drift in role/case/scope/timing controls while preserving
   a superficially matching pair. Exact argv grammars and pair invariants now
   reject that drift.
2. post-child report reads and postflight build/tool/input changes could lose
   the only observation. The runner now publishes one typed immutable error
   sidecar retaining every safely captured channel and peak value.
3. profile publication had an oversized-artifact and destination-root gap.
   It now performs bounded, no-follow, regular-file, before/after `fstat`, hash,
   root, hard-link, rank, and immutable no-replace checks.
4. allow-partial RSS analysis could omit a singleton error record. Errors are
   now retained as exclusions; only complete matching successful pairs enter
   signed-delta analysis.
5. child evidence with multiple JSON documents, Unicode canonical hashing,
   direct analyzer manifest loading, unbounded CPU ranges, and relative harness
   paths each had a distinct ambiguity or resource problem. All now fail closed
   or normalize before a child is launched.
6. GNU Time process markers initially depended on complete RSS parsing. The
   runner and validator now independently bind byte-zero signal/nonzero markers
   and the unique final bounded exit trailer. A trailer is never trusted from a
   truncated captured prefix. Derived status is replayed during validation, so
   forged structured status cannot promote an error to a higher precedence.

The final independent re-review approved the code with no actionable finding.
Its forged truncated-prefix probe selected
`rss.time_report_truncated`, rejected a claimed exit status as
`rss.time_report_status_mismatch`, and preserved byte-zero signal evidence.

## Discriminated campaign contract

`ResultRow` remains timing-only. Schema `0.4.0` now has mutually exclusive
manifest, timing-row, RSS-observation, and profile-artifact alternatives:

- every build binds `instrumentation_kind` (`none` or `profiling`) and an
  external-stamp-backed allocator identity;
- every run binds a unique non-empty record-kind set and a canonical sanitized
  environment object;
- uninstrumented builds may produce timing and/or RSS, while profiling builds
  produce only profile artifacts;
- timing comparisons and completeness continue to enumerate timing-capable
  runs only;
- explicit RSS and profile plans select their own run/case/scope leaves and
  never infer a Cartesian product from the timing corpus;
- measurement tools bind adapter kind, invocation and resolved absolute paths,
  version output and hash, binary hash, and native unit.

The ordinary validator and both sidecar analyzers load the authoritative
manifest first. No analyzer can bypass run/build/plan discrimination by reading
raw JSON directly, and timing, RSS, and profile records cannot enter one
another's aggregation path.

## Fresh-process RSS boundary

The native and all three exact frozen adapters now expose one typed RSS child
mode. A child accepts neither warmup nor sample counts. It initializes the
same input, runtime, executor, affinity, and environment boundary for both
roles:

- `control` admits and prepares the input, initializes and tears down the
  executor, performs zero measured executions and zero validations, and emits
  nullable correctness evidence;
- `case` performs exactly one selected scope execution, then exactly one
  validation, and emits the resulting correctness evidence.

The runner launches one role per fresh subprocess and alternates adjacent
roles: even pairs are control/case and odd pairs case/control. Pair identity
binds build, run, backend, executor/workers, affinity, environment, allocator,
tool, case, scope, and exact input. Resume selects only the earliest incomplete
pair. Immutable publication is idempotent for identical canonical bytes and
rejects every conflicting rewrite.

On Linux the runner resolves and attests GNU `/usr/bin/time`, invokes it without
a shell as `time -v -o FILE -- HARNESS ...`, and uses a constructed allowlisted
environment with `LC_ALL=C`. Ambient loader/preload, allocator, OpenMP, HPX,
BLAS/thread, build, and toolchain variables cannot leak into the child unless
they are explicitly declared by the run contract. The harness reports the
affinity and observed executor team from inside the process.

Each sidecar embeds independently bounded report, stdout, and stderr channels
as base64, recording observed bytes, captured-prefix bytes, truncation, and a
prefix hash. Valid children are silent. GNU Time parsing requires a complete
newline-terminated NUL-free report, one command header, one anchored
`Maximum resident set size (kbytes)` field, checked positive KiB-to-byte
conversion within `uint64_t`, and one unique final exit trailer in `[0,255]`.

The frozen deterministic error order is:

1. wrapper signal;
2. anchored GNU Time command-terminated signal;
3. any observed nonzero wrapper or report exit;
4. channel capture/structure/unit/overflow/truncation or unexpected output;
5. missing or malformed child evidence;
6. build/run/input/affinity/worker identity mismatch;
7. correctness failure.

A later-invalid record retains a successfully parsed peak for diagnosis, but
the analyzer consumes only `status == "ok"`. It pairs matching controls and
cases, preserves signed case-minus-control deltas without clamping, and reports
typed exclusions. Task 10, not this task, requires at least three complete pairs
and defines regression envelopes.

## Profile artifact boundary

Profile sidecars are metadata over already-existing profiler artifacts; this
task does not discover or link Caliper. Publication requires a non-empty
regular file below the declared artifact root, opened without following
symlinks, with stable `fstat`, size, SHA-256, normalized relative/captured
absolute paths, no shared hard link, and exact profiler-configuration identity.

Non-MPI records require rank 0 of size 1. MPI groups require collision-free
rank-aware names and exactly ranks `[0,size)`, with no duplicate path or
sidecar. The six HPX counter deltas are present or individually named
unavailable; sequenced profiles require all six to be null. Publication uses a
same-directory temporary file, flush/fsync, atomic no-replace, and directory
fsync. There is deliberately no force mode and no fabricated empty profile.

## Verification

The final local verification at commit `1fe5f03` is:

- Python campaign discovery: 213 tests passed;
- Python bytecode compilation: passed;
- native C++ campaign/process suite: 437 assertions in 43 cases passed;
- focused CTest discovery: 45/45 tests passed with the system MPI runtime
  explicitly selected by `LD_LIBRARY_PATH=/usr/lib64/openmpi/lib`;
- standalone header compilation and `clang-format --dry-run --Werror`: passed;
- `git diff --check`: passed;
- independent review: approved with no remaining actionable finding.

Without that loader override the current Debug build reaches 44/45 because the
`describe_generator` binary still has a stale RUNPATH to a removed Homebrew
OpenMPI 5.0.9_1 installation and cannot find `libmpi.so.40`. The direct suite
and all Task-2B3 logic pass; the explicit system-MPI run records the actual
available runtime rather than presenting the stale local build-tree path as a
source regression.

A real native GNU Time 1.9 mechanics smoke used the exact Task-2B2 one-case
input and a single-worker, CPU-0 OpenMP run. The control reported 0/0
execution/validation and 13,692 KiB; the case reported 1/1, certified
correctness, 128 gamma values, and 14,276 KiB. Both exited zero, produced silent
child streams, and emitted canonical evidence. This is a diagnostic process-
boundary smoke, not publication-quality campaign evidence: it used the local
Debug/MPI runtime environment and placeholder stamp/provenance identities.

Fresh exact adapter materialization and post-format stamp identities:

| Implementation | Binary SHA-256 | Build-stamp SHA-256 | Install bundle SHA-256 |
|---|---|---|---|
| `main-0.2` | `a6c2bd84fa2f209ce73b2a63758fb9c8c3ccce243124ad84474dbe54b957bff5` | `874181d19587a56eb00e068d6e6ec8256c35198247b9597f57dbac4087f17a66` | `443319e1f092cf62e104f068e973adb8c4263301808e02ed48f847ae88190b27` |
| `serial-0.3` | `03b8fab8a409d0f4f23995fee196ca58e24508cd7e22bd6951c39c20bf244ab7` | `e409c5d251108442750c70a12c6741978690d1ef89a64709a6a2289e667487e9` | `60cde6b61870f4c6b01096f9010ba6f9fff808efc28e9244bd7ab8054a354948` |
| `openmp-0.4` | `a2c13abbd8910f1e2df31f6d5b9e0f79c5f70f64c5349b578ebb9d40810bd9a1` | `c12ca2d63dfed801324f922a02cfe43189073ebfc96ae30a5e43115ba24337b5` | `96dc204795d054a045dbeebf9e88a7d86d27090b9b977837991fd052e5adc1cd` |

The exact rebuild lives at `/tmp/qsp-task2b3-final-adapters.hmzEgM`. Every
stamp live-revalidated after the six child executions and binds dependency set
`ffe234bdc2a249471df551bdd9c68561c6187753453f4e92ba70dfe6802800b5`,
the unchanged generation-specific semantic build identity, and common
post-format adapter source bundle
`c05ae8f4639adc64bdcfe7ba792c1574fdad0907e928db5746e8b09ba54033f4`.
The new process header itself hashes to
`e2d6ddb7a0532a212968f2d25bf4c55e19aadafe8e42bf9bf26e31ecece0d54a`.
All descriptions report schema 0.4, C++ 202302, PocketFFT, instrumentation
`none`, and system allocator identity
`86b451d5c2a3d791713792da3960e528a565007597d61e2fedc964bebcd7dd75`;
only frozen 0.4 reports OpenMP compiled and used.

Each freshly stamped binary then ran one exact `inverse_only` control and case.
All six processes exited zero with zero-byte stdout/stderr and passed strict
child-evidence inspection against the common input inventory. Controls are
exactly 0/0 with null correctness/gamma; cases are exactly 1/1 with correctness
true and gamma count 128. Their canonical evidence hashes are respectively
`4a22d575a7f7e914007c0c4627c15882fc1af344540d33f248ff82c2798360b9` /
`75bbe1e4379d1eb7441a846560bfaa4f2e9267b217383ad01f2556254ef7f811`
(main),
`92afb3b974314d0c86c4078d7b69e1aad77a17349315be35fd64c12e2604f675` /
`e85932c92d931c9af5e1166ac975f037765d2baf26c79358100c9c2b98f50955`
(serial), and
`372f224bc30804c1a6a87b1d6ad020a490dece03116c50fec9abeeacf4615ded` /
`aa772e1a89ca0045a378cacae3ae74c8d8bc612d77983d5f1945979e90a621a0`
(OpenMP), in control/case order.

## Deferred work and residual risks

Caliper integration, HPX counter collection, final profile generation, three-
pair RSS campaigns, memory envelopes, and performance gates remain explicitly
deferred to Tasks 9 and 10. Task 2B4 next addresses only historical-reference
normalization and non-comparability.

Three nonblocking operational risks remain documented rather than hidden:
pathname attestations are not descriptor-stable against a same-user swap at
every instant (ordinary drift is caught by postflight re-attestation),
concurrent duplicate runners are not globally serialized (atomic no-clobber
still protects evidence), and custom allocator descriptors are hashed but do
not independently prove that a custom allocator was loaded. The frozen builds
use the system allocator.
