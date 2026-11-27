(* Focused production-output audit. Run locally with:
   wolframscript -file analytic_filter_outputs.wls actual.jsonl report.json
   Exact input decoding; independent primary formulas at 100-digit precision.
   The coefficient discrepancy and fitting samples are numerical observations,
   never uniform floating-point error or contractivity certificates. *)
ClearAll[hex, signedInteger, erfPolynomial, sourcePolynomial, chebyshevCoefficients,
  audit, y, z];
signedInteger[s_String] := If[StringStartsQ[s, "-"], -1, 1] *
  FromDigits[StringReplace[s, StartOfString ~~ ("+" | "-") -> ""]];
hex[s_String] := Module[{sign, body, pair, digits},
  If[!StringMatchQ[s, RegularExpression["-?0x[0-9a-f]+(\\.[0-9a-f]+)?p[+-]?[0-9]+"]],
    Throw["invalid hexadecimal scalar"]];
  sign = If[StringStartsQ[s, "-"], -1, 1];
  body = StringReplace[s, StartOfString ~~ "-" -> ""];
  pair = StringSplit[StringDrop[body, 2], "p"];
  digits = StringSplit[pair[[1]], "."];
  sign FromDigits[StringJoin[digits], 16] / 16^If[Length[digits] == 2,
    StringLength[digits[[2]]], 0] * 2^signedInteger[pair[[2]]]
];
erfPolynomial[x_, k_, n_] := 2 k Exp[-k^2/2]/Sqrt[Pi] *
  (BesselI[0, k^2/2] x + Sum[(-1)^j BesselI[j, k^2/2] *
    (ChebyshevT[2 j + 1, x]/(2 j + 1) - ChebyshevT[2 j - 1, x]/(2 j - 1)),
    {j, 1, (n - 1)/2}]);
sourcePolynomial[row_] := Module[{n, c, r, center, radius, x, k, a, gap},
  n = row["degree"]; c = hex[row["map_center"]]; r = hex[row["map_radius"]];
  center = hex[row["center"]]; radius = r + Abs[c - center];
  x = (c + r y - center)/radius;
  k = hex[row["smoothing"]]; a = hex[row["half_width"]]/radius;
  gap = hex[row["gap"]]/radius;
  hex[row["scale"]] Switch[row["method"],
    "erf_sign", erfPolynomial[x, k, n],
    "erf_window", (erfPolynomial[(x + a)/(1 + a), k (1 + a), n + 1] -
      erfPolynomial[(x - a)/(1 + a), k (1 + a), n + 1])/2,
    "rule_gaussian_sign", 4/Pi Sum[(-1)^((j - 1)/2) Exp[-j^2/(4 k^2)]
      ChebyshevT[j, x]/j, {j, 1, n, 2}],
    "rule_gaussian_window", 2 ArcSin[a]/Pi - 4/Pi Sum[Sin[j ArcCos[a]]
      Exp[-j^2/(4 k^2)] ChebyshevT[j, x]/j, {j, 2, n, 2}],
    "lin_tong_isolated", ChebyshevT[n/2, (2 x^2 - 1 - gap^2)/(1 - gap^2)] /
      ChebyshevT[n/2, -(1 + gap^2)/(1 - gap^2)],
    _, Throw["unknown method"]]
];
chebyshevCoefficients[p_, n_] := With[{v = Expand[z^n (p /. y -> (z + 1/z)/2)]},
  Table[If[j == 0, 1, 2] Coefficient[v, z, n + j], {j, 0, n}]];
audit[row_] := Module[{actual, reference, discrepancy, polynomial, points, c, r,
    center, width, scale, target, maximum, structural},
  actual = hex /@ row["coefficients"];
  If[Length[actual] != row["degree"] + 1, Throw["wrong coefficient count"]];
  reference = N[chebyshevCoefficients[sourcePolynomial[row], row["degree"]], 100];
  discrepancy = Total[Abs[N[actual - reference, 80]]];
  polynomial = Sum[actual[[j + 1]] ChebyshevT[j, y], {j, 0, row["degree"]}];
  c = hex[row["map_center"]]; r = hex[row["map_radius"]];
  center = hex[row["center"]]; width = hex[row["half_width"]]; scale = hex[row["scale"]];
  points = DeleteDuplicates[Flatten[Subdivide[hex[#[[1]]], hex[#[[2]]], 16] & /@ row["fitting_set"]]];
  target[t_] := Which[row["method"] == "lin_tong_isolated", If[t == center, 1, 0],
    StringContainsQ[row["method"], "window"], If[Abs[t - center] < width, 1, 0],
    True, If[t < center, -1, 1]];
  maximum = Max[Abs[N[(polynomial /. y -> (# - c)/r) - scale target[#], 80]] & /@ points];
  structural = If[c != center, True,
    If[StringContainsQ[row["method"], "sign"], And @@ Thread[actual[[1 ;; ;; 2]] == 0],
      And @@ Thread[actual[[2 ;; ;; 2]] == 0]]];
  <|"case" -> row["case"], "executor" -> row["executor"], "method" -> row["method"],
    "coefficient_l1_difference" -> ToString[InputForm[discrepancy]],
    "coefficient_diagnostic_pass" -> TrueQ[discrepancy < 10^-12],
    "structural_parity_pass" -> TrueQ[structural], "fitting_samples" -> Length[points],
    "sampled_scaled_fitting_error" -> ToString[InputForm[maximum]],
    "uniform_bound" -> Null|>
];

result = Catch[Check[Module[{args, rows, names, expected, identities, checks, agreement, passed, report},
  args = Rest[$ScriptCommandLine];
  If[Length[args] != 2, Throw["expected input JSONL and output JSON paths"]];
  rows = ImportString[#, "RawJSON"] & /@ ReadList[args[[1]], Record];
  names = {"erf_sign", "gaussian_sign", "erf_window", "gaussian_window", "isolated",
    "shifted_erf_window", "shifted_gaussian_window", "shifted_isolated", "narrow_isolated"};
  expected = Sort[Flatten[Table[n <> "/" <> e, {n, names}, {e, {"sequenced", "hpx"}}]]];
  identities = Sort[(#["case"] <> "/" <> #["executor"]) & /@ rows];
  If[identities =!= expected, Throw["missing, duplicate, or unexpected actual output"]];
  checks = audit /@ rows;
  agreement = And @@ (SameQ @@ (#["coefficients"] & /@ #) & /@ GatherBy[rows, #["case"] &]);
  passed = agreement && And @@ (TrueQ[#["coefficient_diagnostic_pass"]] &&
    TrueQ[#["structural_parity_pass"]] & /@ checks);
  report = <|"version" -> $Version, "precision" -> 100, "row_count" -> Length[rows],
    "input_sha256" -> FileHash[args[[1]], "SHA256", "HexString"],
    "executor_coefficients_identical" -> agreement, "passed" -> passed,
    "classification" -> "Independent primary-formula numerical coefficient and finite fitting observations; no uniform certificate",
    "rows" -> checks|>;
  Export[args[[2]], report, "RawJSON"];
  Print["production filter formula checks: ", Length[checks], "; passed: ", passed];
  If[TrueQ[passed], 0, 1]
], Throw["evaluation failure"]]];
If[IntegerQ[result], Exit[result], Print[result]; Exit[2]];
