(* Independent algebra and high-precision oracles; no project timing claim. *)
VerificationTest[
  Block[{$ContextPath = {"System`"}, $Context = "BarycentricExactOracle`"},
    Module[{result = Get[FileNameJoin[{DirectoryName[$TestFileName],
                                      "barycentric-checks.wl"}]]},
      {result["checkCount"], result["passedCount"], result["allPassed"]}]],
  {69, 69, True}, TestID -> "exact-leveling-conversion-and-failure-witnesses"]

VerificationTest[
  Module[{x, c = (1 + Cos[1])/2, h = (Cos[1] - 1)/2},
    FullSimplify[Cos[{-1, 0, 1}] - c - h {1, -1, 1}] == {0, 0, 0} &&
    FullSimplify[-Sin[x] < 0, Assumptions -> 0 < x <= 1] &&
    Abs[N[15 c/32, 70] -
      0.36100835293784524626584451736944764149976025483232552211017904423`65] < 10^-60],
  True, TestID -> "cosine-degree-one-minimax-and-stored-scaling"]

VerificationTest[
  Module[{x, a, c, e},
    a = x /. FindRoot[Sin[x] + Sin[1] - (x + 1) Cos[x] == 0,
                     {x, 1/2}, WorkingPrecision -> 70];
    c = Cos[a]; e = c - Sin[1];
    0 < a < 1 && e > 0 &&
    Abs[Sin[a] - a c - e] < 10^-60 &&
    Abs[c - 0.88060405438812856099111530564484889104368968798859869978231195854`65] < 10^-60],
  True, TestID -> "sine-degree-one-equioscillation-numerical-oracle"]

VerificationTest[
  Module[{nodes = {-1, 0, 10^-200, 2*10^-200, 1}, weights},
    weights = Table[1/(Times @@ (nodes[[i]] - Delete[nodes, i])),
                    {i, Length[nodes]}];
    Length[DeleteDuplicates[N[nodes, MachinePrecision]]] == 5 &&
    Min[Abs[weights]]/Max[Abs[weights]] < 2^-1074],
  True, TestID -> "distinct-representable-nodes-still-underflow-scaled-weights"]

VerificationTest[
  And @@ Table[Module[{c, d, x},
    c = Table[(k + 1)/7, {k, 0, n}]; d = ConstantArray[0, n];
    Do[d[[k + 1]] = If[k + 2 < n, d[[k + 3]], 0] + 2 (k + 1) c[[k + 2]],
       {k, n - 1, 0, -1}];
    If[n > 0, d[[1]] /= 2];
    Expand[Sum[d[[k + 1]] ChebyshevT[k, x], {k, 0, n - 1}] -
      D[Sum[c[[k + 1]] ChebyshevT[k, x], {k, 0, n}], x]] == 0],
    {n, 0, 6}],
  True, TestID -> "stored-chebyshev-derivative-agrees-with-exact-differentiation"]

VerificationTest[
  Block[{$ContextPath = {"System`"}, $Context = "BarycentricOutputOracle`"},
    Module[{result = Get[FileNameJoin[{DirectoryName[$TestFileName],
                                      "barycentric-output-oracles.wl"}]]},
      {Length[result["cases"]], result["all_passed"], result["uniform_certificate"]}]],
  {8, True, False}, TestID -> "eight-independent-high-precision-output-oracles"]

VerificationTest[
 Module[{audit, row, packet, oracle, good, bad},
  audit = Get[FileNameJoin[{DirectoryName[$TestFileName], "barycentric-actual-output-audit.wl"}]];
  row = <|"identity" -> "synthetic-only", "method" -> "barycentric_remez",
    "request_sha256" -> "test-only", "artifact_sha256" -> "test-only",
    "output_scale_native" -> "0x1p-1",
    "stored_coefficients" -> {"0x1.8p-2", "-0x1p-3", "0x0p+0"},
    "request_exact_binary64" -> <|"target" -> "synthetic", "degree" -> 2,
      "output_scale" -> <|"exact_numerator" -> "1", "exact_denominator" -> "2"|>|>|>;
  packet = <|"source_commit" -> "test-only", "campaign_sha256" -> "test-only", "records" -> {row}|>;
  oracle = <|"cases" -> {<|"target" -> "synthetic", "requested_degree" -> 2,
    "raw_chebyshev_coefficients" -> {"0.75", "-0.25", "0"},
    "off_reference_points" -> {"-1/2", "1/2"}, "raw_off_reference_values" -> {"0.875", "0.625"}|>}|>;
  good = audit[packet, oracle];
  packet["records"] = {Join[row, <|"stored_coefficients" -> {"0x1.8p-2", "-0x1p-2", "0x0p+0"}|>]};
  bad = audit[packet, oracle];
  {good["all_observed_passed"], bad["all_observed_passed"]}],
 {True, False}, TestID -> "actual-output-auditor-accepts-known-polynomial-and-rejects-change"]
