# Correctness and evidence

QuEST-QSVT distinguishes mathematical claims, invariants of its data
representations, the safe handling of native resources, and observed numerical
behaviour. A review or verification report should state which of these
supports each claim it makes.

## Kinds of evidence

The strongest evidence available depends on the question:

1. a public type or factory makes an invalid state impossible to represent or
   return;
2. a directed-rounding proof certifies a finite matrix, vector, projector or
   bound in the captured floating-point environment;
3. a transform guarantee derives the normalization, layout, approximation and
   route error from validated properties of the source;
4. unit tests exercise the documented behaviour, including the rejection of
   invalid input;
5. reference results from external tools are compared with the library's
   action;
6. integration and command-line tests exercise complete workflows; and
7. a timing or memory measurement describes behaviour on one configured
   machine.

Later kinds do not replace earlier ones. A comparison on a dense grid cannot
prove unitarity at a point that was not sampled; a factory's proof does not
make a poor polynomial approximation accurate; and a passing test says nothing
about configurations in which it was not run.

## Where properties are established

| Component | Checked at construction | Principal tests |
|---|---|---|
| External matrices, states and JSON | Structural checks in the readers | IO tests and parser tests of the drivers. |
| Payload values | Factories, exact canonical content, directed numerical checks | Factory, signed-zero, finite-value and identity tests. |
| Circuit expressions | Typed gate and operand values | Expression tests. |
| Frozen circuits | Two-pass freezing, register checks, immutable storage | Freeze, traversal, recording and sharing tests. |
| QSP synthesis | Mandatory contractivity admission and Weiss stopping; optional certificates of limited scope, which for generalized controls end at the recovered reflections | Admission, analysis and acceptance tests; directed bounds, dense-grid action and external reference results. |
| Projected encodings | Factories for the oracle, isometries and layouts, and the source guarantee | Encoding and transform tests. |
| Standard and generalized transforms | Checks of phases or controls, parity, route, projection and normalization | Transform action, route, guarantee and error-analysis tests. |
| QuEST preparation | Lowering, validation and resource limits, all completed before any native resource is published, with unitarity proofs bound to it | Lowering and execution tests against recordings and dense references. |
| Repeated execution | Checks of the environment, register and instructions before any modification | Executor action and repeated-execution tests, and the MPI test. |
| Command-line workflows | Mutually exclusive options and the drivers' rules | Driver tests, command-line tests and end-to-end runs on committed inputs. |

## Numerical rules

Numerical factories reject non-finite values before any hashing,
canonicalization or creation of native resources. Signed zeros are normalized
before content or parameters are compared. Matrices and vectors are equal only
if their dimensions and the exact bits of their canonical values agree, and
coordinate projectors only if their dimensions and sorted basis indices agree;
private digests narrow the search, but every match is confirmed by an exact
comparison.

Code relying on directed rounding is compiled with explicit floating-point
options. Preparation records a fingerprint of the floating-point environment
and the exact value of QuEST's validation tolerance, and each unitarity proof
is bound to that environment, its instruction, the identity of the application
and the value selected. Every later execution checks the environment and the
tolerance again before modifying the register.

These guarantees are narrower than general reproducibility: identical phase
values are not promised across compilers, external tools or mathematically
equivalent conventions. When a result depends on the convention, compare the
documented response at representative points and state the tolerance.

Within one build, the QSP task graph gives a stronger guarantee. A request
carries its concrete target type into a single HPX graph, on the caller's
executor, for the optional Remez approximation, certified disc-norm admission,
Weiss completion, the inverse NLFT and numerical lowering; reconstruction
diagnostics and response certificates have their own outcomes and resource
limits. The result is published only when all submitted work, observation and
release of resources has finished. Every parallel stage writes to fixed indexed
slots, joins, selects the failure with the lowest index and commits in the
documented sequential order, and numerical callbacks return errors rather than
logging or throwing across the executor. Each interval task sets and restores
the rounding mode it needs, and the caller's floating-point environment is
restored on return. The pipeline tests check that the sequenced and scheduled
executors give the same outcomes, and the driver tests compare the numerical
results obtained with one and with two workers. Failures to start or stop the
HPX runtime are reported as infrastructure errors, never as numerical ones.

Observation does not affect the computation. `NoopObserver` and
`CaliperObserver` are distinct compile-time variants of the graph, chosen when
the command line is parsed; Caliper's callbacks preserve the floating-point
environment and cannot change how the Remez callable is dispatched.

The scope of a QSP result must not be widened silently. Numerical success is
not a certificate of the response error. A failure of optional analysis leaves
the completed numerical result intact, and `require_certified` checks the
available bounds without repeating synthesis or analysis. Callers must also
inspect `execution_failure` before treating a finished result as a clean
execution. Retained data keeps its original scope after a later failure, and
retention never enables additional analysis; the rules are set out in the
[synthesis guide](../guides/qsp_synthesis.md).

The mandatory projection bound for phases, and the optional direct certificate
of the exported phases, begin after the conversion to Chebyshev form. The
reflection certificate of the control route ends before the `atan` and `arg`
lowering and the construction of the matrices, so the action of generalized
controls is tested rather than certified.

## Reviewing a transform

Review a transform in the following order:

1. the source matrix and its normalization \f$\alpha\f$;
2. the left and right logical layouts, and any Hermitian dilation;
3. the phase convention or the sequence of generalized controls;
4. the degree, parity and domain of contractivity of the polynomial;
5. the route: standard, direct Hermitian, Hermitianized or multiplication;
6. the input, bridge and output projections of the route; and
7. the composition of the source, polynomial, synthesis and execution errors,
   without silently renormalizing the absolute success probability.

Route metadata is not part of the unitary circuit. The generalized executor
stages one combined prepared circuit around the logical projections and
records absolute probabilities, and conditioning is a separate operation. A
description that treats a projector as an ordinary unitary gate has
misunderstood the architecture.

For `solve`, distinguish the normalized logical solution state from the
physical solution vector, whose reconstruction accounts for the scales of the
source, the right-hand side, the reciprocal polynomial, the postselection and
the cropping. Comparing only normalized states can hide an incorrect norm.

## Resources and ownership

Frozen and prepared storage are accounted separately and use different notions
of identity. `CircuitStorageStats` counts the explicitly modelled storage
banks, the logical gate and scalar occurrences, and the capacity of unique
retained payloads. Preparation numbers distinct contents in order of first
appearance, plans native caches and structured scratch storage, and reports
separately modelled native and host categories.

Neither model includes process memory, allocator metadata, control blocks,
unmodelled container capacity or the simulator's own allocations, and their sum
must not be described as resident memory. The certified disc norm likewise
counts its explicit coefficient, interval, arc, heap and staging storage. The
disc norm is an adaptive subgraph of the QSP graph with deterministic points at
which its frontier is committed. Norm admission and Weiss factorization each
receive their full configured grid, workspace and work limits; these are limits
per stage, not a budget for the whole pipeline. `weiss::Options::max_work`
defaults to \f$2^{33}\f$ logical arithmetic operations, and counts neither
bytes, nor memory, nor elapsed time, nor HPX tasks. HPX futures, task
descriptors, executor queues and scheduler storage are private overheads of the
backend. Preallocated indexed result and error slots are counted where a stage
retains them, and running the same work concurrently does not count it twice.

The order in which QuEST objects are owned is part of correctness:

```text
initialize environment
  construct immutable circuit or transform
  prepare move-only native owner
    create and initialize Qureg
    execute one or more times
    destroy Qureg
  destroy prepared owner
finalize environment
```

Preparation either completes or has no effect: on failure, every native
resource created so far is released exactly once and no partially prepared
object is returned. Before modifying the state, execution must reject an
invalid environment, register width, scalar representation or instruction
operand, and any distributed operation that is not feasible.

## Choosing tests

Run the tests that cover the components changed:

- circuits: `unit_tests_circuit_core` and a `core-debug` build;
- QSP: the polynomial, NLFT, Weiss, approximation, solver and pipeline
  programs, which include the external reference results;
- encodings and transforms: `unit_tests_encoding`,
  `unit_tests_qsvt_transforms` and the QuEST action tests of the route;
- QuEST: `unit_tests_quest_executor`, the transform and Hadamard tests, and
  the MPI test where the simulator supports it;
- IO and drivers: the IO tests, the driver tests and the command-line tests;
- documentation: a `quest-qsvt-docs` build without warnings, with any edited
  figure re-rendered.

The test programs and optional configurations are listed in
[Testing](../reference/testing.md).

## Test infrastructure

Filesystem fixtures use `test::support::TempDirectory` from
`test/support/test_helpers.hpp`: `create()` makes a fresh directory below the
system's temporary directory, `child()` forms the path of a file inside it, and
the destructor removes it. Tests that need internal QSVT headers link the
`qsvt_test_support` target.

## Reporting results

A report that work is complete should state:

- the compiler, preset and architectural options;
- that the changed targets built;
- the test command and the number of tests run;
- whether numerical comparisons used the committed reference results or a
  regeneration;
- any check that could not be run, and why; and
- the result of `git diff --check` and, when committing, the final state of
  the working tree.

Choose verbs precisely. "Compiled" does not mean "executed"; "CTest passed"
does not include hidden maintainer cases; "the reference results passed" does
not mean that the external tools were run; and "the storage model is complete"
does not mean that all process memory was measured.

## Review checklist

Before accepting a change, ask whether:

- the public interface still makes invalid states difficult or impossible to
  produce;
- every numerical claim rests on a factory, a directed bound, a guarantee or a
  stated empirical tolerance;
- the phase convention, parity, normalization, layouts and postselection are
  named rather than implied;
- failures occur before the state is modified or native resources are
  published;
- QuEST objects are destroyed before the environment is finalised;
- the boundary between the backend-neutral and the QuEST-enabled targets is
  preserved;
- timing and storage claims are confined to their stated model and machine;
  and
- the report distinguishes checks that passed, were skipped and were
  unavailable.
