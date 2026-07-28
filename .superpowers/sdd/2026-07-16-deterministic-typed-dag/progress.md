# SDD ledger — plan: docs/superpowers/plans/2026-07-16-deterministic-typed-dag.md

Tasks 1-14: complete (prior reviewed checkpoints through `2a87d50`; see git history).
Task 15: complete (commits `b4e5a62`..`c7253c1`, review clean).
Task 16: complete (commits `0112b86`..`1d7e4be`, review clean).

Task 17: complete. Implementation is at `cb8e0ad`, first review hardening is at
`091cc78`, and the Definition 2 admission/evidence plus degree-positive
non-coordinate reflection follow-up is at `baf4790`. Two independent final
audits are clean, the root-owned full preset passed 702/702, and the oracle and
documentation targets passed. Task 18 has not started.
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
