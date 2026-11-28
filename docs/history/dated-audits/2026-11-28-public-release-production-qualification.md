# Public-release production qualification — 2026-11-28

**The recorded native, package and documentation gates passed.** The final
core and QuEST production suites, installed consumers/data, shared-Caliper
workflow, independent package audit, focused method evidence, maintainer checks
and source-review chain are accepted. Report-only validation and commit binding
are tracked separately through the finalization receipt referenced below.

This report covers the production scope accepted on 27 November: installed
approximation strategies, explicit HPX execution, mathematical correctness,
failure/resource contracts, public APIs and their package/CLI/documentation
boundaries. The source under qualification is
`e2e1a01c5543bc827538814890d85c270dc352b6`, tree
`4c567f470b4f24b1b444ced26cacd69155d51ef7`.

For the supported API migration, see
[Migrating to numerical synthesis defaults](../../guides/qsp_synthesis.md#migrating-to-numerical-synthesis-defaults).

Coverage is Linux CPU with GNU/libstdc++, the pinned Nix environment and
sequenced or caller-owned local HPX execution. GPU/CUDA, macOS/Darwin, Windows,
MPI/multinode, HPC-cluster, alternative compiler/standard-library, fresh devenv,
sanitizer and alternative FFT runtime routes are unverified. Numerical and
finite symbolic evidence does not establish a uniform approximation-error
proof or a performance bound. No speedup or preferred-method claim is made.

Performance/PCH/comparison campaigns (`quest-qsvt-ewh.20`, `.33`, `.39`) remain
deferred under `quest-qsvt-c6q`, together with campaign-only follow-ups including
`c6q.3`. They do not block the production release and are not completed work.
Publication, tags and remote pushes are separate from this local qualification.

## Qualification coverage

The four rows below cover both backends and all three required presets. This
implements `.34` acceptance criterion 1 and the historical specification's
both-backend requirement without adding a six-row Cartesian matrix. Full rows
build ordinary ALL and run the entire configured campaign-OFF production CTest
inventory. Documentation/QuEST covers headers/examples/docs; its installed
consumer, data and CLI coverage belongs to the full release/QuEST row.

| Configuration | Required boundary | Recorded outcome |
| --- | --- | --- |
| `system-debug` / core | ALL, public headers, source documentation contracts, production CTest and installed consumers/data | Accepted ROOT85379 at `e2e1a01`: ALL, headers/contracts and 1,123/1,123 unfiltered CTests pass, with no failures/errors/skips/disabled tests. Current Catch evidence: 1,045 cases, 497,961 assertions. Three installed consumer projects/eleven executables and data pass. |
| `system-release` / QuEST CPU | ALL, executor/IO/CLI tests, public headers, consumers/data; shared-Caliper profiling ON | Accepted ROOT4409 at `e2e1a01`, **RelWithDebInfo**: ALL, headers/contracts and 1,566/1,566 unfiltered CTests pass, with no failures/errors/skips/disabled tests. Current Catch evidence: 1,451 cases, 849,522 assertions. Three installed consumer projects/ten executables and data pass; profiling ON. |
| `system-docs` / core | Warning-fatal Doxygen, Markdown/rendered contracts, headers, exact compiled examples, consumers/data | Accepted ROOT55818 at `d07a5af`: 7/7 CTests, no skips; three installed consumer projects/eleven executables plus data; figures and source/lock/whitespace checks pass. |
| `system-docs` / QuEST CPU | Public headers, exact compiled examples, warning-fatal Doxygen and documentation contracts/CTest | Accepted ROOT68544 at `b5842ff`: seven exact compiled examples, public headers, Doxygen/contracts and 4/4 documentation CTests; no skips, all exits zero, clean source/locks and drained scope. |

Independent audits in `review45/final-native-verification/{core,quest}.json`
match every configured CTest name to its execution and every current Catch
output to its executable/test identity. Both native rows retain all 100 pipeline
and 16 ordinary production NLFT cases; the seven campaign fixtures are absent.
The core audit excludes 1,052 archived historical XML files, preserving the
original failure separately. Current assertion counts are per-row observations,
not an additive coverage metric. Root/command/guard exits are zero; both scopes
are drained and absent. Full release/core and debug/QuEST remain explicitly
unqualified and are not additional required repetitions of the adopted coverage.

| Separate gate | Recorded evidence |
| --- | --- |
| Final documentation, figures and campaign-ON boundary | ROOT16819 at `e2e1a01`: documentation checks, warning-fatal Doxygen, 4/4 documentation CTests without skips, full pinned figure `--check`, source/locks/whitespace and guard exits all pass. Fresh campaign-ON configuration includes all four NLFT sources once and preserves all eight source/helper hashes. This is configuration proof; no campaign executed. |
| Public-interface probe and QSP oracle | Each target exits 0 at `d07a5af` within ROOT53738. Overall invocation exit remains 1 because its catalog check failed on formatter-only indentation. |
| Inverse catalog validator | ROOT42557 at `b5842ff`: three focused subprocess tests, actual catalog check, registered tooling CTest and docs pass. Platform `/usr/bin/clang-format` 23.1.5 normalizes both catalogs while retaining numeric/identifier/file-set drift checks. `.43` is closed. |
| Large NLFT maintainer check | ROOT98624 at `d07a5af`: one case, 84 assertions, exit 0. This is separate from full native-row acceptance. |
| Installed shared-Caliper runtime | Accepted ROOT20309 at `e2e1a01`: four staged CLI help commands and the existing embedded-profile verifier exit 0. The nonempty profile and executable/ELF/loader records are archived; imported and runtime shared-Caliper 2.15.0 resolve to the same library. Copy/capture exits are zero; the scope is drained/absent with zero memory-event deltas. |
| Installed package audit (`.38`) | Accepted with no actionable findings: `review38/final-acceptance.json` and `.md` verify all eleven package/entry/lock inputs, installed-stage imports and archives, HPX 2.0/jemalloc 5.4 link/loader identity, external stdexec `04de75de` implicit headers and `STDEXEC_NO_CUDA_STD_ATOMIC`. Both installed graph consumers reject private Caliper targets and do not link Caliper. Configuration-only Darwin/GPU evidence is not runtime coverage. |
| Report addition and closure | For report-only documentation validation, independent review, report-commit binding and final cleanup, consult `review34/finalization-receipt.json`. The native qualification applies to `e2e1a01`; issue closures are separately controlled. |

The C++ compiler emitted warnings. A read-only audit of 55 selected unique
lifetime/null/bounds warning strings from a **partial** `e2e1a01` build-log sample
found no confirmed actionable production defect: three likely optimizer diagnostics, 23 paths supported by
source guards, 26 unconfirmed dependency/optimizer diagnostics and three
test-only callers. The sample contains four `-Wmaybe-uninitialized` and 51
`-Wnull-dereference` strings, with no distinct bounds-warning string. It is not
a complete warning inventory, a proof that warnings are false, or a
warning-clean C++ result. No reproducer, sanitizer run, source edit or warning
suppression was performed. `review-final-warnings/{diagnostics.json,audit.md,audit.json}`
preserves the source evidence and limits; warning-fatal Doxygen is a separate
passing gate.

## Retained production evidence

Paths in this table are relative to
`out/release-evidence/recovery-2026-11-27/production/`. Assertion counts describe
their named Catch runs, not CTest test counts or an additive coverage metric.
The referenced acceptance records retain original failures and corrected runs.

| Boundary | Completed retained evidence | Applicability and limit |
| --- | --- | --- |
| HPX bulk, chunking and selective senders (`.17`) | At `45b7377`: 17,697 assertions across graph, runtime, Weiss and Weiss-task binaries; zero failures/errors/skips; public headers, installed consumer/data and documentation checks, plus local pinned figures. `review17/refresh-45b7377/final-acceptance.json`. | Five implementation headers are byte-identical at the candidate. Policies remain explicit; individual dispatch remains the default. Tests cover numerical order, error precedence, floating environment, drainage and resource accounting; they establish no speedup. |
| FFT Chebyshev interpolation (`.29`) | 383 focused assertions under both executors, 23,283 transform assertions, 1,352 Remez assertions, eight actual arrays checked at 80/120 digits, installed consumers and docs. `review29/refresh-d4bce40/final-acceptance.json`. | Method header and actual-output worksheet from `c13f541` are unchanged. Sampled fitting observations remain numerical; domain-map corrections are separately covered by `.41`. |
| Analytic sign, window and isolated filters (`.40`) | At `a5d0c18`: 290 assertions and 18 actual-output rows checked at 100 digits, including malformed/perturbed controls; final consumer/docs acceptance at `8b0e412`. `review40/acceptance-integrated-e30bfaa.md`. | Method header unchanged. Five static strategies are installed through `quest_qsvt::qsp_utils`; ideal formula properties do not automatically certify rounded stored coefficients. |
| Explicit reciprocal methods (`.27`) | At `baccc42`: 716 assertions, 16 actual-output records checked at 80/120 digits, three rejected negative inputs, headers, consumer/data, docs and figures. `review27/refresh-baccc42/final-verification.json`. | Method header unchanged. Fitting set, physical map, normalization and global contractivity admission remain distinct. |
| Constrained methods (`.30`) | At `f17d6a0`: 877 assertions and twelve actual outputs checked at 80/120 digits, three exact projection identities, a finite bounded-sign dual witness and four rejected negative inputs. Final docs/consumer correction at `1ea1e17`. `review30/final-acceptance-1ea1e17/acceptance.md`. | Method header and output worksheet unchanged. Finite constraints and sampled residuals are not continuum or strict-disc certificates. |
| Barycentric Remez (`.31`, `.42`) | At `ff98a8d`: 400 assertions, four actual rows at 80/120 digits and three negative controls; final `.31` consumer/docs acceptance at `6005c82`. `.42` adds 63 mapping and 112 retention assertions, zero failures/errors/skips, both executors and custom-constructor controls. Its final Mathematica audit passes and rejects both altered-identity/coefficient controls. `review31/refresh-6005c82/completion-receipt.json`; `review42/completion-receipt.json`. | The method header changed in `.42`; the new native and finite actual-output audit cover the mapping fix. Narrow unsupported maps reject before target evaluation; the regular control succeeds. No uniform-error proof is claimed. |
| Jacobi–Anger and Hamiltonian degree selection (`.28`) | At `280dc4d`: 731 assertions, two coefficient/action records and ten tail records. Corrected worksheet at `c8d97cc` passes four formula checks and direct independent matrix-exponential comparisons for physical times −0.5 and +0.5, without global-phase alignment; four negative controls reject. `review28/refresh-c8d97cc/final-verification.json`. | Method header unchanged. The earlier failed worksheet is preserved; only the corrected `c8d97cc` worksheet matches the candidate. These representative numerical checks are not a uniform proof or performance result. |
| Common composition, retention, retries and scalar mapping (`.32`, `.41`, `.42`) | `.32`: 143 focused assertions under both executors plus the complete affected installed graph consumer/data and docs. `.41`: 154 domain-map assertions and installed FFT-consumer execution. `.42`: the 175 focused assertions above. `review32/refresh-84576ac/completion-receipt.json`; `review41/final-acceptance-ac205aa.json`. | `.42` changes the common approximation adapter to retain requested completed nonconverged built-in Remez candidates while preserving custom-constructor dispatch. Search/synthesis entry headers are unchanged from `.32`; final combined suites and installed consumers pass in the accepted native rows. |

Closed earlier implementation tickets `.1`–`.16`, `.21`–`.24`, `.35` and `.36`
cover circuit ownership, finite numerical boundaries, admitted targets, scoped
synthesis evidence, bounded degree/retry requests, graph publication and NLFT
lease release. Their closure records remain provenance; they do not substitute
for the final broad core/QuEST rows. In particular, `.35` retains deterministic
readiness checks with one, two and four scheduled workers, and `.36` retains
five focused cases plus 167 affected CTests and an applicable post-integration
correctness smoke. Historical campaign correctness smoke is not a completed
performance campaign.

Primary-paper references and the claims they support remain in the active
manual, especially `docs/theory/polynomial_approximation_and_synthesis.md` and
`docs/development/{analytic_filter,reciprocal,constrained_minimax,hamiltonian}_comparison.md`,
as referenced by `docs/guides/qsp_synthesis.md`.
The retained actual-output Wolfram inputs record precision, source identity,
assumptions and negative controls. Exact identities, finite witnesses,
high-precision numerical observations and certified bounds are distinct.
No additional mathematical theorem is asserted by this coverage report.

## Environment and execution limits

The documentation and final native rows use the ordinary pinned Nix shell.
Both native audits record GNU 16.2.0 and libstdc++: core Debug uses `-g`, and
QuEST RelWithDebInfo uses `-O2 -g -DNDEBUG`. C++23 and the strict interval
rounding command are verified. The staged runtime capture records actual
loader identities; package availability alone is not execution evidence.

| Area | Recorded configuration |
| --- | --- |
| Language and tools | C++23; GNU C/C++ 16.2.0 and libstdc++; GNU linker 2.46; CMake 4.4.4; Ninja 1.13.2. Both lockfiles pin nixpkgs `4fe25e12eb9f4c744966dd3de5a05246cf098601`. |
| Execution dependencies | HPX 2.0.0, external stdexec `04de75de`, jemalloc 5.4.0; QuEST 4.3.0 and shared Caliper 2.15.0. Core disables QuEST discovery and profiling. OpenMP uses GCC libgomp and `-fopenmp`, independently of HPX. |
| Numerical/development dependencies | Boost 1.90.0, Eigen 5.0.1, fmt 12.2.0, spdlog 1.17.0, range-v3 0.12.0, autodiff 1.1.2, h5pp 1.11.3, HDF5 1.14.6, Glaze 9.0.0, CLI11 2.7.2, Catch2 3.16.0. Selected FFT backend: POCKETFFT (`2023-09-25` package); available FFTW 3.3.11 is not selected. |
| Documentation/mathematics | Doxygen 1.17.0, Mermaid CLI 11.16.0, Graphviz 14.1.4; retained actual-output Mathematica audits report Wolfram 15.0.1 on Linux x86-64, with per-audit kernel/precision receipts. |
| Local host | Linux `7.3.5-ogc3.1.fc45.x86_64`; AMD Ryzen 9 7950X, 16 cores/32 logical CPUs, one NUMA node. |
| VM guest | Linux `7.0.0-44-generic`; KVM, eight exposed Intel Xeon (Cascadelake) vCPUs, two virtual sockets/two NUMA nodes, approximately 110 GiB RAM. Guest identity does not identify the physical host. |
| Build/test configuration | Cache/launchers, PCH, unity, IPO, benchmarks, campaigns and MPI discovery/tests OFF; installation, intervals and IO fixtures ON for final full rows. Compiler optimization/debug/rounding semantics preserved; GNU driver garbage-collection tuning enabled. |
| Resource controls | Local compilation and nested consumers serial, memory high/max/swap 14/16/1 GiB. Final VM rows: three global/template jobs and two nested consumer jobs, 64/80/2 GiB. CTest serial; disk TMPDIR, 3 GiB host-headroom guard, shared serialization and one owned heavy job per host. Earlier attempts retain their recorded profiles. |

HPX runtime sizes are suite-specific: the installed graph consumer and graph
bulk-policy case request two workers; `.42` mapping/retention cases request one,
using local-priority-fifo. Retained readiness checks also cover one/two/four
scheduled workers. Build parallelism does not establish HPX worker count.
Both standalone consumer caches have an empty `CMAKE_BUILD_TYPE`; their
imported project archives are Debug and RelWithDebInfo respectively. Consumers
do not inherit the producer build type. Resource controls and observed
memory records are not general memory bounds or performance measurements.
`review34/environment-snapshot.json` and the final native audits preserve exact
tool/package paths. Core memory-event deltas are zero. QuEST records 1,239
soft `memory.high` events, with zero max/OOM/kill events and no swap; the job
completed within its guarded policy. These observations are not a warning-clean
or memory-bound claim.

The staged profile SHA256 is
`a32eb4010a6f923d3dc303d0992765d5210984826449edb4f4dded8ebceae67d`.
Imported and runtime `libcaliper.so.2.15.0` share SHA256
`c82a78a7bd0a3dfae0c9df46726a6e404fffcd59fb9b187d6f74b63524f8c70a`;
`qualification34-staged-runtime-e2e1a01-vm/staged-runtime/caliper-identity.json`
records the exact Nix path and dependency resolution; adjacent SHA256 records
bind the staged executables. The ELF RUNPATHs retain an unused source-worktree
`outputs/out/lib` search entry, while observed dependency files resolve in the
Nix store. Recorded Nix stdenv/wrapper code suggests an environment-injected
self-output RPATH, but the actual `NIX_LDFLAGS` was not captured, so that origin
is an inference. This evidence does not establish clean or fully relocatable
ELF search paths.

## Source and review provenance

All evidence paths below are relative to
`out/release-evidence/recovery-2026-11-27/production/`. Short commit names in
coverage tables refer to the exact identities below or the cited method
receipts. Each candidate/merge pair has an identical Git tree.

| Change | Exact candidate → integration | Exact tree | Evidence boundary |
| --- | --- | --- | --- |
| Final numerical fixes `.42` | `d07a5afa5038e6505ea933eb5f90fbb6fda39e4c` → `f65f130b40a5c2ddc909c1fc6781c17785d4ff8a` | `3fbbfc5d08982f040c39a08d860c3a492aedd7fc` | Native, finite actual-output mathematics, docs/core, headers and consumers accepted; `review42/completion-receipt.json`. |
| Platform catalog formatter `.43` | `b5842ff8a5d2b920087ad488ff27aa429efa246b` → `629e3fc6752111421788032628526ebf9cc80cec` | `baba7d09088879f56d79fa6ccded8482ec57843f` | Catalog checker/regression/CTest/manual only; accepted. Superseded dedicated-version candidate `21e3bcc` is not accepted evidence. |
| Pipeline test groups `.44` | `b8e49922171383cbb89aa96c9e3a802404a812bf` → `876599c2fb406a2443f2e642cfb8f5435a1a2f07` | `6d7ddd19c6b206fb33e3e34e639c6e434edaa8d6` | CMake/manual only; unchanged 58 C++ sources, 13 headers and 100 pipeline names. Debug and RelWithDebInfo groups link and all 100 pipeline tests pass in both final rows. ROOT69446 docs and four documentation CTests also pass. |
| Campaign boundary `.45` | `7656c50bff9ab96efce0df8b19aa888db4aa63f1` → `e2e1a01c5543bc827538814890d85c270dc352b6` | `4c567f470b4f24b1b444ced26cacd69155d51ef7` | CMake/manual only; unchanged benchmark fixture behind existing `quest_qsvt_ENABLE_CAMPAIGN_TESTS`. ON configuration/docs and both full OFF native rows pass. The deferred diagnostic expectation remains unfixed. |

Production source, dependencies, locks and compiler/debug/rounding settings are
unchanged after `.42`; subsequent changes have their own reviewed scopes.
`.45` removes exactly seven ordinary benchmark fixtures from campaign-OFF
registration, preserving sixteen ordinary production NLFT cases, four hidden
benchmark cases and one hidden production case with their existing semantics.
The benchmark diagnostic mismatch remains unfixed under deferred `c6q.3`.

The independent parallel full-branch review covered
`19d3c40639fbad4dc7b2e476d9c15a5faa4d7faa` through
`84576acca5c11be5722322bbb21ec7190bf7a30a` (integrated with the same tree as
`228ce7385738d4caec66f2a6476af98c9ece6de3`). It found two distinct P2 issues:
barycentric physical mapping and completed nonconverged `CertifiedRemez`
retention. `.42` fixes both and the intermediate custom-constructor dispatch
regression. Its final Standards/Spec review has zero actionable findings and
its 63 mapping plus 112 retention assertions, mathematics and documentation/
consumer gates pass. Each later `.43`–`.45` delta also has an independent
zero-finding review. The broad diff, 41 production blobs and complete
candidate/merge chain are independently verified in
`review34/review-applicability-e2e1a01.json`; no production delta is uncovered.
This records a full review followed by reviewed fixes and follow-ups, not a new
whole-branch review at `e2e1a01`.

Completed method-worker cleanup is recorded in
`cleanup-audit/completed-workers-cleanup-f65f130.json`, preserving branches,
unique evidence and deferred work. Final active-worker cleanup is recorded
separately from the tested source and this report addition.

## Preserved failures and reproduction

Failures and interrupted runs remain part of the record. None is promoted to
a passing full row by later focused acceptance.

| Source/run | Recorded outcome | Disposition |
| --- | --- | --- |
| `d07a5af`, full Debug/core ROOT91113 | Exit 1: monolithic pipeline test link exceeded `R_X86_64_32` `.debug_str` relocation range; no CTest. | Preserved archive; `.44` changes only test grouping and target documentation. |
| `629e3fc`, QuEST ROOT10104 | Orderly stop 143 before the known grouping issue. | Not accepted; archived with drained scope and zero memory events. |
| `876599c`, initial grouping retries ROOT34173/15537 | Exit 1 before compilation: evidence checker rejected expected executable/source-identity metadata. | Both archives retained. Corrected evidence comparison permits output/target/Git identity metadata while retaining exact semantic compile flags; no production/compiler change. |
| `876599c`, Debug/core ROOT61866 | Exit 8: 1,129/1,130 CTests pass, no skips. All 100 pipeline tests and consumers/data pass. | Sole failure: `unittests.nlft.Solver benchmark validates the exact source before timing`; altered source is rejected with `control_response_mismatch` instead of expected `control_source_mismatch`. Preserved and deferred as `c6q.3`; `.45` does not repair it. |
| `876599c`, QuEST ROOT93956 | Orderly stop 143 before `.45`; no acceptance. | Archive retained with its original stopped outcome; the later accepted run is separate. |
| `d07a5af`, local release/core ROOT22997 and docs/QuEST ROOT91873 | Both stop 143 under sustained memory reclaim. | Drained scopes, zero max/OOM/kill events, nonzero high-event counts retained. Neither is a correctness pass. |
| `d07a5af`, maintainer ROOT53738 | Probe/oracle targets pass; invocation exit 1 from catalog formatter-only mismatch. | Original failure preserved; separate `.43` acceptance supplies corrected catalog proof. |

Initial rows used fresh `out/build/<preset>/final-<backend>-<source>` directories.
The accepted docs/QuEST continuation reused its interrupted directory with
unchanged compiler/options and the scoped `.43` delta. The accepted native
production rows reused their documented, archived prior build directories via
ordinary CMake, without object substitution. They are not new-directory builds.
Archives are captured before checkout reuse and retain source/commands/compiler,
raw results, process exits and guard/drainage records. `.44`/`.45` native
predecessor failures have zero memory-event deltas and absent, drained scopes.

Key archive identities (SHA256):

| Artifact | SHA256 |
| --- | --- |
| `qualification34-system-debug-core-production45-vm-evidence.tar.gz` | `a73cbbdc00c0208fae62c1acd8facb43e8458c4006e082d6263c100d1588ff4a` |
| `qualification34-system-release-quest-production45-vm-evidence.tar.gz` | `5432c39c2767213d89b97a8672d14f33d3f9b47644a6881a5e0ad047e913352a` |
| `qualification34-staged-runtime-e2e1a01-vm-evidence.tar.gz` | `52236cd8404bd405c072a2b70bd5e900b11631c0cf4ac699b5c9827ddb26f0a6` |
| `qualification34-system-debug-core-test-groups-v2-vm-evidence.tar.gz` | `ed922e455b04c71c41f9fc290c71cff3f48f3a7cfaa91a9cab16a0b1a73f7510` |
| `qualification34-system-release-quest-test-groups-v2-vm-evidence.tar.gz` | `02c9c0f830a80e1203e5e1c2797215e0de8c1579016eef20195b7f62fa137bb3` |
| `qualification45-docs-evidence.tar.gz` | `f25efc2ab4dbcd5f1b5fdeabc17a3d0e57d531f3a8a08ceb595ba62d8f41a43f` |
| `qualification34-support.tar.gz` | `eb23ca4d5f40b767f883c705a59b0289cc775d4bafb0fdcad8c005db8039a410` |

`review34/evidence-index.json` binds the remaining archives and compact
acceptance records. `review34/source-applicability.json` preserves direct blob
comparisons against `d07a5af`; the reviewed integration chain establishes later
applicability. Selected file equality does not prove all transitive inputs;
the accepted final broad rows qualify the composed source. Reproduction support contains
exact guard/capture scripts and the source/hash manifest; relocated tools must
match their recorded hashes. Existing primary-paper/mathematics evidence and
original failed worksheets remain attached to their method receipts.

The November 27 draft and sidecars remain unchanged in
`review34/2026-11-27-snapshot/`. The qualified native source is the `e2e1a01`
commit/tree named above, **before** this report addition. For validation/review of
the report itself and its commit identity, consult
`review34/finalization-receipt.json`, which binds the report addition separately
from its qualified source. This report
does not claim that its containing commit was natively tested.
