# SDD ledger — plan: docs/superpowers/plans/2026-07-16-deterministic-typed-dag.md

Tasks 1-14: complete (prior reviewed checkpoints through `2a87d50`; see git history).
Task 15: complete (commits `b4e5a62`..`c7253c1`, review clean).
Task 16: complete (commits `0112b86`..`1d7e4be`, review clean).

Task 17: complete. Implementation is at `cb8e0ad`, first review hardening is at
`091cc78`, and the Definition 2 admission/evidence plus degree-positive
non-coordinate reflection follow-up is at `baf4790`. Two independent final
audits are clean, the root-owned full preset passed 702/702, and the oracle and
documentation targets passed.
Direct Hermitian construction is governed by Suenderhauf Definition 2,
equations (B3), (C1), and (C5)-(C8). The typed route must remain independent of
the quarantined legacy IR; legacy is disposable differential evidence and is
removed in Task 23.

The Ni-to-Suenderhauf control-order audit supersedes the legacy traversal and
the forward-order portion of the first math report: Ni equation (13) stores
the algebraic product `G0 D G1 ... D Gn K`, so column-state physical execution
must be `K; Gn; W; G(n-1); ...; W; G0`, with every `W` applied as open-controlled
`U` followed by `R_Pi`. Forward traversal is a legacy defect masked by the old
real-monomial fixtures.

Task 18: complete. Hermitianized GQSVT implementation is at `8f6b8c3`; the
independent-review corrections are at `db59b48`. The scoped re-review is clean.
The accepted route follows Suenderhauf (B16)-(B19), (C19)-(C20), and
(C24)-(C25), including response-open control of every barred-walk leaf, C20
`J_bar` metadata, C24 odd `J_R -> J_L`, and pointer-identical C25 even `J_R`.
Source normalization, block error, optional full-oracle error, observed
evidence, and provenance are preserved without inventing generalized
polynomial premises. The final affected verification passed 2,370 transform,
103 encoding, and 1,971 circuit-core assertions, 15 focused CTest cases, and
all seven IR-isolation fixtures. Task 19 is next.

Task 19: minor (resolved in checkpoint): the implementation report's
pre-commit scope sentence was updated after the reviewed commit landed.
Task 19: complete (commits `93e2742`..`f87a7f6`, review clean). The typed
multiplication route follows Suenderhauf's defining product identity with the
left projector at the bridge, preserves Ni physical control order, and keeps
odd continuation plus input/output projection explicit. The final gate passed
3,081 transform and 79,111 executor assertions, 30 focused multiplication or
postselection CTest cases, the standalone public-header test, and all seven
IR-isolation fixtures. Both first-review findings were directly closed by a
second-distinct-projector rollback transaction and clustered/near-unit
multi-singular even/odd dense-and-SVD fixtures.

Task 20: fix round 1/5 (6 addressed, 0 open; commits `8e637eb`..`0c2de1e`).
Task 20: complete (commits `80b7a70`..`0c2de1e`, review clean). Typed error
analysis now separates certified premises and budgets from empirical evidence,
uses exact route query counts and theorem-gated standard robustness bounds, and
keeps generalized propagation explicitly uncertified. QuEST diagnostics
prevalidate before native preparation, use independent dense and randomized
canaries, and prove balanced prepared-map/Qureg reuse and cleanup under injected
failures. Fresh controller verification passed 3,459 typed-transform and 3,144
legacy assertions, all seven IR-isolation checks, and the changed-file format
and diff gates.

Task 21: complete (commits `74dee26`..`08ab4dc`, review clean after two fix
rounds). Typed Hadamard workflows admit only `UnitaryCircuit`, `QSVTTransform`,
or `GQSVTTransform`; prepare coherent and quadrature programs once; execute the
complete staged generalized route; and retain the absolute/conditional
probability ledger without reconstructing gates. Review corrections restored
the exact MatVec ledger, moved statevector/readout work behind checked prepared
execution, proved the seven-step branch transaction with injected failures,
removed the dead legacy Hadamard facade, and replaced its README-linked guide
with compile-checked typed documentation. Fresh controller verification passed
227 Hadamard, 55 driver, 3,820 transform, and 79,111 executor assertions, all
26 scoped Hadamard/driver/removed-API CTests, all seven IR-isolation checks, the
documentation and public-header targets, and the changed-file format/diff gates.

Task 22: complete (commits `080c66a`..`db9dec3`, fresh review clean after one
fix round). Both deterministic drivers now build, prepare, and execute only the
typed QSVT/GQSVT contracts, retain py-qsp Wx and paper-native GQSP ordering,
keep solve output subnormalised until explicit conditioning, and report the
persistent, prepared, native, scratch, and state-vector memory categories
separately. The review correction preserves complete QuEST preparation and
execution causes beneath the backend-neutral stage context through both driver
boundaries, and atomically isolates every temporary HDF5 artifact across
parallel processes. Final verification passed the full 796-test preset, 3,857
transform, 763 QSVT-driver, and 141 Hadamard-driver assertions, the standalone
executor public-header probe, 700 parallel driver/CLI stress executions, and
200 repetitions of the two former lock-contention cases. Controller reruns of
the affected targets and the 70-test parallel slice were green; formatting,
IR-boundary, status, and diff checks were clean. Task 23 is next.

Task 23: complete. The final `refactor(circuit): retire the legacy deterministic
IR` checkpoint removes the quarantined mutable family, makes the typed immutable
DAG the sole production circuit representation, finalizes the QuEST-optional
target/package boundary, and adds installed core and executor consumers. Exact
Boolean-cube compilation reduces the real degree-8105 Hermitianized route from
approximately 4.17 million coordinate calls to 16,210; streamed freeze summaries
remove the degree-shaped live-allocation population and reduce the matched
candidate RSS by 75.05%. The final Release median is 26.42 s versus 162.67 s on
historical `develop`. The cavity fixture's measured kappa is 3440.64301112, so
the forced kappa-1500 run is explicitly performance-only and makes no inverse
certificate claim. Independent core, executor, freeze, package, and whole-diff
reviews are clean. The strict projector-factory boundary is compile-probed
against downstream test-seam impersonation. Fresh acceptance passed the
779-test QuEST-on preset, both oracle validators, documentation, public headers,
source scans, narrow benchmarks, core-only install and both consumers, and the
QuEST 4.3 installed executor consumer. The deterministic typed-DAG milestone is
complete; the channel and stochastic-QSVT layer remains intentionally deferred.
