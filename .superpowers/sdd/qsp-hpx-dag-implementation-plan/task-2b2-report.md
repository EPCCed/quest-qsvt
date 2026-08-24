# Task 2B2 — exact frozen API adapters

## Status and implementation commits

DONE. The exact API-0.2,
API-0.3, and frozen API-0.4 adapters compile and link against their own
installed package generations, have live-revalidated schema-0.4 build stamps,
consume one complete immutable common-input bundle, and emit validated smoke
rows for every supported scope with the same non-null timed-input identity
where comparison is admitted. The committed work is:

- `cd1b211127e751612b7cbcb1a4c0479b14ccb10a` — canonical, immutable
  common-input generation and publication foundation;
- `89e002583491a85542b1c7e4511300d18e73eda9` — exact typed adapters,
  canonical exchange/input contracts, generator attestation, and campaign
  integration;
- `a23b1192a2bba063b689c7ec9df6eca4a7bddba8` — semantic validation of the
  actual generated CMake/Ninja build graph rather than only declared options;
- `304daf502f98e27d0d7eee4554378ffbfbf12675` — immutable reuse of the
  pre-installed vcpkg dependency manifest;
- `960eb6e4c982912790a1f8793f70f0f4620b85b7` — exact CMake SHA-256
  validation, installed dependency discovery, and GCC-16 C++23 portability in
  the independent convolution oracle;
- `dfed92019b2e37ce756ffa1ee6e135f0aac24cd2` — checked aggregate exchange
  sizes and strict setup/timed/post-state boundaries without adding an
  operation-sized copy to either timed transform.

This is test/campaign infrastructure only. It does not change a production QSP
solver, numerical cap, public API, installed package layout, historical result,
or `plan/result.gcc.xml`.

## RED and review findings

The original pre-implementation console transcript was not retained. The
structural RED is still reproducible at the clean Task-2B1 report base
`be98180`: `git ls-tree -r --name-only be98180 test/qsp_tools/benchmarks` has no
frozen-adapter, adapter-materializer, or input-generator-contract source, and
the base campaign fixture contains only `serial-0.3` and `openmp-0.4`, not the
required API-0.2 baseline. Therefore the required three-generation compile,
link, capability, and common-input contracts were absent rather than merely
disabled.

The implementation/review cycle then exposed four concrete materialization
REDs:

1. The first stamp validator accepted declared configure state without proving
   the actual object/archive/link edges. Real CMake output also contains safe
   optional omissions, phony archive aliases, Catch discovery outputs, quoted
   header definitions, and linker-script/runtime closures that the synthetic
   fixtures did not model. `a23b119` added semantic generated-graph tests and
   made those real structures either explicitly admitted or fail closed.
2. The first real frozen configure allowed vcpkg manifest installation against
   the primary Debug dependency root. It pruned 7,954 filesystem records
   representing 51 installed ports. This was an infrastructure incident, not a
   numerical or adapter result. `304daf5` requires exactly one
   `-DVCPKG_MANIFEST_INSTALL=OFF` argument in both project and adapter configure
   commands.
3. CMake's regular-expression engine does not implement the assumed
   `{64}` repetition syntax, so the first real adapter configure rejected a
   valid lowercase 64-digit build identity. `960eb6e` replaced that check with
   exact length plus lowercase-hex validation and tests 63, 64, 65, uppercase,
   and non-hex inputs through `cmake -P`.
4. The installed package exports `autodiff` below its install prefix and the
   adapter configure had not added that prefix to dependency discovery. After
   adding the exact `CMAKE_PREFIX_PATH`, GCC 16 then found a C++23 ambiguity in
   the API-neutral direct-convolution oracle's
   `vector<complex>(count, {})`. `960eb6e` supplies an explicit
   `scalar_type{}` without changing the recurrence or its arithmetic.

The closed wrong-generation negative also remains materialized. Configuring an
API-0.3 adapter with package version `0.3.0` against the API-0.2 install prefix
fails package discovery; its cache records `quest_qsvt_DIR-NOTFOUND`. No
generation fallback or source backport is used.

## Frozen source and artifact identities

All three checkouts were fresh, out of tree, clean before and after their
Release build/install/adapter smoke, and compiled as C++23 with GCC using the
exact flag pair `-O3 -DNDEBUG`, static libraries, IPO off, and no compiler
cache. Each stamp binds the exact configure/build graph, install manifest and
installed bytes, adapter source bundle, linked dependencies/runtime closure,
binary, and live `--describe-build` object.

| Implementation | Frozen commit / tree | Package / route | Build identity | Binary SHA-256 | Build-stamp SHA-256 |
|---|---|---|---|---|---|
| `main-0.2` | `a932e7e081ac3766cad19ad6f8f4b920c8fa7fcf` / `197677b853cb071da43dcfc2f2f4a48890f7cfd2` | `0.2.0`, PocketFFT, sequenced | `920d09bdce7027e4f7cde3fa80245961a4bf553bd45f46a3bfd2ea210cd62486` | `ac5e222f280618891dec10afcef57ed9ab974a37292391c9d18ab7cdca8a99d8` | `c13e19c489c26a3da7d2ee9ad1f2904df2caeebce2363bb661a4094cdebae59a` |
| `serial-0.3` | `37b5f974a77dceefb53f5c5f60cbc1fef13e21a3` / `c061a9cf7831b11745c6b362f87ec447550b408d` | `0.3.0`, PocketFFT, sequenced | `397ee177534952ae1522046e0397ef73a25fe13d610bc92e75472eedae8df32d` | `783fdcadaa358aee4b39d0e6c401e610b5abfa131e746209118ce97a167f8300` | `c56abe801f8848bc0308d3e9fd68eac9a6f16f5f8281f24f54494c96c3446a34` |
| `openmp-0.4` | `a073b3352f7d5f8ef4582f460485ca6e8cbf2f8e` / `589774186885fbb52253ae6c457d38e1f7859224` | `0.4.0`, PocketFFT, OpenMP | `0f026fb8ab31d20356ceb42751770343ad6153bf215e1393fd9a7c06f3625c3e` | `19ac9cedb712f7ab7586fd0b761b95dad7a59d68b68da634a3b21433e839c649` | `f8754d99cd23d8aadf2c52d2e0f3296d5be9516af44817a51f5e8b9ee47bc8ea` |

The install bundle SHA-256 values are respectively
`381df33022432a0f14c089488d870d84da7d065baab29a154a5ee77ca11d7778`,
`3017b31346433b7a10ca47645c25ebcbb94ee2cca75949ab4ddf5140f491aea0`,
and `f67fbcda092b3780f5bbb5ec02a39ba06869242f1f43af65246ab0249e29089d`.
The common adapter source bundle SHA-256 is
`0a8d67ac587eafce60fd99c6cbf651b111dcaccfa9a5468960db161b4cc6acea`.

Every build records the same closed dependency-set SHA-256,
`ffe234bdc2a249471df551bdd9c68561c6187753453f4e92ba70dfe6802800b5`.
After the manifest incident, reconfiguring the primary
`bazzite-gcc-debug` preset restored 51 ports. A fresh live inventory contains
15,239 records and reproduces that digest exactly. Revalidating all three
stamps after restoration rehashed their live source/install/build/binary inputs
successfully.

These fresh install bundle hashes intentionally supersede the earlier
`restored-960eb6e` artifacts. The installed file roster is unchanged in every
generation. In each generation, exactly six static archives changed byte hash;
`ar t` and hashes
of every extracted member prove identical member names and payload bytes,
while `ar tv` exposes different member timestamps. The semantic build IDs,
frozen source commits/trees, capability records, and dependency-set identity
remain unchanged. Because a stamp binds live bytes and absolute materialization
paths, relocation or the current `nlft_bench_exchange.hpp` change correctly
invalidates the earlier stamps rather than permitting their reuse.

## Closed capability and unavailable-evidence matrix

| Implementation | Supported scopes | Executor | Resource evidence | Task evidence | Guaranteed absent capability |
|---|---|---|---|---|---|
| `main-0.2` | `inverse_only`, `forward_only` | sequenced | none | none | immutable Weiss certificate/resource policy, all task-policy fields, `solver_response_linf`, and `full_pipeline` |
| `serial-0.3` | `inverse_only`, `forward_only`, `completion_inverse`, `validated_roundtrip` | sequenced | policy ID, admission, successful Weiss `logical_work`, work cap, workspace cap | none | all task-policy fields, `solver_response_linf`, and `full_pipeline` |
| `openmp-0.4` | first four scopes | OpenMP | same five Weiss fields as API 0.3 | coefficient cutoff 2,048; Weiss pointwise cutoff 16,384; residual-pair cutoff 65,536 | submitted task count, task-workspace evidence, `solver_response_linf`, and `full_pipeline` |

The API-0.2 adapter does not synthesize an immutable completion certificate it
cannot obtain. API 0.3 and frozen 0.4 use the explicit common benchmark policy,
including independent norm/factorization stage caps; this is not presented as
API 0.3's historical default. `logical_work` is only the successful Weiss
factorization report value. Every null field, including scope-inapplicable
correctness evidence and sequenced executor scheduler/worker fields, is named
exactly in the row's sorted `unavailable_evidence`; no absent value is
zero-filled. Typed `error_stage` and nullable generation-specific `error_code`
remain distinct.

The adapters are three compile-time shims over an API-neutral campaign,
schema, exchange, immutable-publication, measurement, and direct-oracle layer.
The neutral layer does not include current production model/IO/campaign types,
and there is no runtime callable erasure across the frozen boundary.

## Canonical input and generator evidence

The canonical full corpus is the materialized LFS object at
`/var/home/erich/Projects/QuEST-QSVT-SoftwareX/data/benchmarks/nlft/20260302T151100Z/corpus_full.json`.
Its live bytes and Git LFS pointer agree:

- 246,388,990 bytes;
- SHA-256 `806b1557498debe5d409b214609ad30a74a86d529ae36045a2b3c428b9546e6d`;
- schema `0.1.0`, profile `full`, seed 1337;
- 62 unique sorted cases: 51 random, five filter, five heat, and one inverse;
- ordered-case SHA-256
  `89aec80876085a3ac5d39be049142611b5e2ac018b9de44f003fc2bf857a5c4e`.

The paper repository is currently at
`245938a575deac7f232797efdade97ba442a366d` (tree
`42a6b36eee3bed7d73d05cb8910deb4c6faa3332`). This is the later LFS-migrated
history, not the absent historical `cd853f22...` snapshot; no claim equates the
two commits. The corpus bytes, rather than a regenerated NumPy/SciPy result,
are the input authority.

Adapter build smokes use a mechanically derived one-case corpus containing
only `industrial_filter_chebyshev_d127`. It preserves the original case bytes
and metadata while changing the ordered corpus inventory, so it is not
published under the full-corpus identity. Its exact evidence is 12,200 bytes,
SHA-256 `b9ecfdf0673988a620bbde9efc66189667e5c46e0fdfd3adf9db6c527807f977`,
and ordered-case SHA-256
`bac18c7dd20cb59aba0093a85a337be40f9d22eaaa7415d6961302616e4c831d`.
Each exact frozen executable completed its one-case `forward_only` dry-run
against this corpus after compile/link/stamp publication.

The independent generator was built from a fresh no-smudge clone and has this
live-revalidated identity:

| Field | Identity |
|---|---|
| implementation | `native-input-generator` |
| commit / tree | `dfed92019b2e37ce756ffa1ee6e135f0aac24cd2` / `7a0d7596c27ada710e5d9e21a0fa048ee874acc7` |
| source inventory | `ee018a8712daa28b2b6db4d5e56215fade4f6a594d9dd5c26b11bb337915e9c8` |
| build identity | `c2d94e56baed68b4936135e38fa7b5b6535e3949f1afb01ffbe4bdca085ab190` |
| dependency identity | `f882a593168bb2ae649538148266e524ac7372be70651f2d8bf3edec6101c59d` |
| binary | `4211da1e6922ddc32041fc8c86b82949ebc7f45b36b7f7ca80a4daae8f0ed2a0` |
| build stamp | `b3a6b5e50a866383f304348de0a7f6f547197135e74a197bfe49305466883f0e` |

Its live `--describe-generator` endpoint agrees with the stamp, including
C++23, the `nlft-input-bundle-1` schema, and the attested build/dependency
identities. Python's strict stamp loader rehashes the live source, dependency,
HPX, build-graph, binary, and description inputs and projects exactly the table
above.

### Complete smoke bundle and common timed-input identity

The generator CLI was derived programmatically from the validated stamp rather
than transcribed by hand. It materialized the complete five-scope bundle at
`/tmp/qsp-task2b2-inputs-dfed920/inputs` and then re-read every published
record. The immutable `bundle.json` SHA-256 is
`7fdcec37095a614da991d89c34b977ffed1d6509996562d186c417abc53afa12`.
It reports five ordered scope entries and exactly 11 non-inventory files; the
inventory and every live file record match. A negative command was derived
through the same launcher and changed only the generator commit to 40 zeroes.
It exited 2 with `generator identity mismatch` and created no output root,
proving that the successful route did not weaken identity admission.

| Scope | Exact serialized timed-input SHA-256 |
|---|---|
| `inverse_only` | `977f68cdc3911165518e42877a9b8ab7803357daaa776c935b40ec2b8080cf93` |
| `forward_only` | `17fdd29a42ff9ca71bdc355b4028a2b5e44b67557fa833d03697af46ff7b7a68` |
| `completion_inverse` | `4f43da0463a2acbe9b237ca076f035f5d7ff5d7d97d08ccc5d3232be266311fb` |
| `validated_roundtrip` | `6b27d8c86f22c51990826861bdf59b982378eb54fe242323e673db7fb9762276` |
| `full_pipeline` | `d25f861c43cc2e7886906a9e2997b64671376bb0c7ffbacf6c41a37cd8702d80` |

All three frozen adapters then consumed the same serialized `inverse_only`
record, completed one warmup and one sample, and emitted `status: ok`, 128
gamma values, finite completion/inverse errors, and the exact same non-null
`977f...` timed-input identity. The API-0.3 and frozen-0.4 rows both preserve
the common admitted Weiss policy, work 1,126,400, work cap 2^33, and workspace
cap 2^30; API 0.2 names those unavailable instead of fabricating them. The row
SHA-256 values are:

- API 0.2: `75ca425977c57c5605c8373126b1a319c84b8e2b8296b77e646a03da75dd211b`;
- API 0.3: `e9be310a669c059ceabc179432024970b87486e01e9d45c604993b3eee093908`;
- frozen API 0.4:
  `b297779ed2332f237768787091808063ed8eb829ff5c4bbf51c2ab44411c5047`.

Their single sample durations were 417,922 ns, 451,803 ns, and 460,723 ns
respectively. These are execution smokes, not a performance comparison or
regression conclusion.

The raw `forward_only` boundary is also proven live across all three APIs. Each
row reports `status: ok`, 128 gamma values, exactly
`forward_error_linf = 2.3834812439326243e-15`, and the same non-null `17fd...`
timed-input identity from the bundle. Their one-sample durations were 168,271
ns, 196,732 ns, and 204,852 ns respectively and are likewise smoke-only.

Both certified scopes supported by API 0.3 and frozen API 0.4 are live as well.
For `completion_inverse`, both rows consume `4f43...`; for
`validated_roundtrip`, both consume `6b27...`. All four rows report
`status: ok`, the same finite correctness evidence, and the exact common policy
with admission true, logical work 1,126,400, work cap 2^33, and workspace cap
2^30.
Together with the inverse and forward rows, this exercises every scope exposed
by every frozen adapter. `full_pipeline` remains candidate-only by contract.

The exact live row artifact SHA-256 values are:

| Scope | API 0.2 | API 0.3 | frozen API 0.4 |
|---|---|---|---|
| `inverse_only` | `75ca425977c57c5605c8373126b1a319c84b8e2b8296b77e646a03da75dd211b` | `e9be310a669c059ceabc179432024970b87486e01e9d45c604993b3eee093908` | `b297779ed2332f237768787091808063ed8eb829ff5c4bbf51c2ab44411c5047` |
| `forward_only` | `62f131fbfb3ebace3c7ab5ab844d596213c47117afd2ca41d4a3e9e69fa80e1f` | `2b6446279c42b4a73dc815c1cd6aed04d9289a3f77cc8e558a35f5108542b2f8` | `a9e1faf6e00e6861db279b82339dc9ea4732f5311daba7b3d16640348b36608a` |
| `completion_inverse` | unavailable | `ff1afe1795a0621cfc18a731368e9d17a323fd80272676ac632b72a3fba7add0` | `9be7b271a68a009e371665b5e0e4046f9b4631e792028c429d80937a691f655a` |
| `validated_roundtrip` | unavailable | `47bc05b4695e61e8a7f54f85d5ad2293e87bb0fb34cdfe09ba52db3d5b8609fa` | `87a44990e398c194aa1d2006ddd993274faa7a4b175b3a26bfe3c0777f3f8655` |

The exact live-smoke manifest SHA-256 is
`88591f3c901cbf242fd1abc5ed11fc9367310be2f573bcdbecfb8c3b45d66bb2`.
The schema-0.4 manifest validator admitted it, and the row validator admitted
all ten rows against their exact implementation/build/run/case identities.
Each row has one positive sample, an equal duration/median, zero MAD, exact
`unavailable_evidence`, 128 gamma values, and finite correctness evidence below
`1e-12`. This is validation of the smoke records, not publication of a
performance campaign.

## GREEN verification

From `test/qsp_tools/benchmarks`:

```sh
python3 -m unittest -v
python3 -m py_compile campaign_validation.py frozen_adapter_contract.py \
  input_generator_contract.py materialize_frozen_adapters.py \
  materialize_input_generator_stamp.py run_nlft_openmp_campaign.py
```

The full Python suite passed 151 tests. The focused exchange and measurement
boundary selections passed 70 assertions in seven cases and seven assertions
in two cases respectively. Compilation of the six campaign modules exited
zero.

The current C++ campaign executable:

```sh
env XDG_RUNTIME_DIR=/tmp \
  out/build/bazzite-gcc-debug/test/qsp_tools/unit_tests_nlft_bench_campaign \
  --order decl
```

passed 393 assertions in 39 test cases. This covers schema/exchange corruption,
input/output identity, typed scope shims, direct recurrence, setup/timed/post
boundaries, stable warmup/sample validation, resource drift, and immutable
publication. The three real Release adapter compile/link/description/stamp and
one-case dry-run smokes passed, as did the crossed API-0.3/API-0.2 package
negative. All three live frozen stamps and the generator stamp were revalidated
again after the dependency restoration. After explicitly building the
generator target, two generated description-endpoint CTest cases passed 2/2.
The regenerated current harness dry-run selected
`industrial_filter_chebyshev_d127 / inverse_only / controls`; the exact API-0.2
dry-run selected `industrial_filter_chebyshev_d127 / inverse_only / nlft`.
Changing only that frozen command's implementation ID to `serial-0.3` exited 2
with `frozen implementation or SHA-256 identity mismatch`.

## Deferred sidecars and work

The following are deliberately not implemented or claimed by Task 2B2:

- fresh-process RSS/control execution and GNU Time parsing (Task 2B3);
- Caliper/profile sidecar records, HPX counters, and MPI-rank metadata
  (Task 2B3 and Task 9);
- historical XML/JSON normalization comparison and explicit
  non-comparability regression (Task 2B4);
- PocketFFT/FFTW or serial/parallel performance ratios and gates (Task 10);
- HPX candidate executor campaigns and task counts (later DAG tasks).

No RSS, profile, historical, or performance field is synthesized in a timing
row. The full 62-case performance bundle/campaign remains Task 10 work; the
complete one-case/five-scope Task-2B2 admission bundle is not published under
the canonical full-corpus hash. Task 2B3 may begin after this report and the
implementation receive final independent approval.
