# Task 2B4 — historical-reference non-comparability

## Status and implementation commit

DONE. Commit `5140f3bc97ec566fa2ab38be9fe11a34606c14e2` makes the
legacy NLFT inputs readable as descriptive historical evidence while keeping
them structurally outside schema-0.4 timing rows and all modern comparison,
bootstrap, ratio, and gate paths.

This task changes benchmark-contract code and tests only. It does not change a
production solver, arithmetic path, resource default, installed or public API,
FFT backend, task runtime, or compiler option. In particular, it does not
rewrite either historical authority.

## RED evidence

The initial focused RED run established that the historical boundary was not
implemented:

- `parse_historical_trends` and `load_historical_references` were absent;
- source and normalized JSONL accepted duplicate or unknown keys;
- historical comparison classes were still admitted as ordinary run
  comparison classes;
- the analyzer reached missing timing-row keys instead of an explicit
  historical rejection.

After the first GREEN implementation, two independent reviews supplied
additional adversarial RED cases. They demonstrated that:

- a public analysis call reached `_per_case_rows` before the historical guard;
- forged non-gating eligibility and non-finite/non-positive ratios could reach
  aggregation or logarithmic bootstrap;
- XML and normalized JSONL were reopened after their bytes had been hashed;
- known Catch2 summary tags could be duplicated or contain unknown nested
  elements;
- the public XML parser accepted an incomplete benchmark authority;
- Python's JSON decoder admitted non-JSON `NaN` and `Infinity` constants in
  otherwise unchecked nested metadata;
- one coarse unavailable-evidence list omitted schema-0.4 paths and used
  non-schema aliases;
- early malformed-XML tests used an already-incomplete fixture, so some guards
  were not independently mutation-sensitive.

Each case failed before its corresponding implementation repair. The final
authority-based mutation test starts from the valid committed XML and changes
one root, sibling, benchmark name, required attribute, statistic, summary,
test case, or order-set property at a time.

## Historical boundary

Timing/run comparison classes are now a closed set separate from the two
historical artifact classes. Historical artifacts bind a live path, positive
byte count, SHA-256, source kind, and parser version. The JSON Schema and manual
validator have exact enum/key parity and reject a historical class in an
ordinary run comparison.

The public historical loader:

- verifies the expected bytes and SHA-256 before decoding;
- parses the exact byte payload that was attested, without reopening the path;
- rejects duplicate keys, unknown keys, non-JSON numeric constants, malformed
  source identities, crossed classifications, and incomplete
  language/case/pipeline matrices;
- requires exactly 248 unique legacy case/pipeline rows and 14 ordered trend
  rows;
- cross-checks normalized trend source identity and statistics against the
  attested XML authority;
- produces `historical_reference` records physically outside `Campaign.rows`;
- records literal, sorted, per-kind schema-0.4 unavailable-evidence paths.

Legacy duration, metric, tool-version, and source-provenance values remain
under a `descriptive` object. They are preserved for inspection but are not
promoted into schema-0.4 correctness, resource, executor, build, input, or
scope evidence.

The attested Catch2 entrypoint accepts only the frozen authority topology:
exact root/test/benchmark attributes, one test, one case summary, one of each
root summary, closed leaf elements, one mean/standard-deviation/outlier tuple
per benchmark, and the exact ordered 14-degree set. The internal normalizer
retains a smaller closed grammar for deterministic test and source
normalization, but it cannot be used as the public attested authority loader.

## Analyzer exclusion and descriptive rendering

The analyzer rejects historical records before per-case projection. Additional
guards reject historical classes at comparison construction and aggregation,
and reject forged eligible non-gating rows or invalid ratios before bootstrap.
Thus matching names, cases, or orders cannot turn a historical record into a
raw or certified comparison.

The separate trend renderer emits only source identity, source statistics,
order, sample count, and the explicit label
`historical descriptive trend only; not comparable`. Its schema has no ratio,
speedup, bootstrap, CI, gate, verdict, pass, fail, or regression field. A dry
run over the committed authority produced 14 ordered rows and deterministic
canonical report SHA-256
`c669044411629e18ee513e693e99f4cf9adfe7dcae9f1ce7772d7524a05711eb`.

## Verification

Final local verification at `5140f3b`:

- all benchmark Python discovery tests: 222/222 passed;
- Python bytecode compilation: passed;
- JSON Schema parsing and manual/schema parity tests: passed;
- dry-run historical trend load/render: 14 exact ordered records;
- deterministic report hash: `c6690444...711eb`;
- `git diff --check`: passed;
- two independent reviews: approved with no remaining actionable finding.

Both authorities were pinned before and after every reference test and remain
unchanged:

| Authority | Bytes | SHA-256 |
|---|---:|---|
| `plan/result.gcc.xml` | 7,517 | `51714dfc947b1c15839a5e0ac2122c89a51f06b03935a48fb74726d3bbfc440c` |
| `test/qsp_tools/benchmarks/references/nlft_historical_references.jsonl` | 234,145 | `e020f203bd7417f5ea04a280a598bd53f52b768c0ae285f76767ecea945cd3f4` |

The normalized authority still contains exactly 248
`case_pipeline/historical_non_comparable` rows and 14
`inverse_only_degree_trend/trend_only_non_comparable` rows, all source schema
0.1.0.

## Changed files and deferred work

The implementation commit changes only:

- `campaign_validation.py` and the matching JSON Schema;
- `analyze_nlft_openmp_campaign.py`;
- `normalize_nlft_references.py`;
- their four focused Python test modules.

Task 2B is now complete. FFTW, HPX, Caliper, production QSP arithmetic,
publication campaigns, memory envelopes, and performance gates remain owned by
later tasks.
