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
