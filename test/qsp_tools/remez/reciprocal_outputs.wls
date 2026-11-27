(* Focused actual installed-output audit, not a performance campaign.
   wolframscript -file reciprocal_outputs.wls actual.jsonl report.json
   Primary formulas: Sunderhauf et al. arXiv:2507.15537 Theorem 1;
   Martyn et al. PRX Quantum 2, 040203 Appendix C; Low--Chuang Eq.70.
   Exact binary64 input decoding; independent 80/120-digit formula evaluation.
   Coefficient discrepancies and finite fitting/residual/gap observations are
   numerical diagnostics, never uniform-error or contractivity certificates. *)
ClearAll[hex, signedInteger, erfPolynomial, sourcePolynomial,
  chebyshevCoefficients, audit, y, z];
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
hex[_] := Throw["scalar must be a hexadecimal string"];
erfPolynomial[x_, k_, n_] := 2 k Exp[-k^2/2]/Sqrt[Pi] *
  (BesselI[0, k^2/2] x + Sum[(-1)^j BesselI[j, k^2/2] *
    (ChebyshevT[2 j + 1, x]/(2 j + 1) - ChebyshevT[2 j - 1, x]/(2 j - 1)),
    {j, 1, (n - 1)/2}]);
sourcePolynomial[row_] := Module[{d, a, r, n, t, w, b, h, k, inverse, window},
  d = row["degree"]; a = hex[row["gap"]]/hex[row["map_radius"]];
  If[row["method"] == "sunderhauf_reciprocal",
    n = (d + 1)/2; r = (1 - a)/(1 + a); t = (2 y^2 - 1 - a^2)/(1 - a^2);
    inverse = Cancel[(1 - (-1)^n (1 + a)^2/(2 a) r^n *
      (ChebyshevT[n, t] + r ChebyshevT[n - 1, t]))/y];
    hex[row["scale"]] inverse/hex[row["map_radius"]],
    w = row["window_degree"]; b = (d - w + 1)/2;
    h = 3 a/4; k = hex[row["smoothing"]];
    inverse = Sum[(-1)^(j + 1) Binomial[b, j] y^(2 j - 1), {j, 1, b}];
    window = 1 - (erfPolynomial[(y + h)/(1 + h), k (1 + h), w + 1] -
      erfPolynomial[(y - h)/(1 + h), k (1 + h), w + 1])/2;
    hex[row["scale"]] inverse window/hex[row["map_radius"]]]
];
chebyshevCoefficients[p_, n_] := With[{v = Expand[z^n (p /. y -> (z + 1/z)/2)]},
  Table[If[j == 0, 1, 2] Coefficient[v, z, n + j], {j, 0, n}]];
audit[row_] := Module[{required, d, w, a, radius, scale, actual, formula, low, high,
    discrepancy, stability, polynomial, points, errors, gapPoints, pair, structural},
  required = {"case", "executor", "method", "degree", "precision_digits", "map_center",
    "map_radius", "gap", "window_degree", "smoothing", "normalization", "strict_slack",
    "scale", "coefficients", "fitting_set"};
  If[!AssociationQ[row] || !AllTrue[required, KeyExistsQ[row, #] &],
    Throw["missing actual-output field"]];
  d = row["degree"]; w = row["window_degree"];
  If[!IntegerQ[d] || d < 1 || d > 511 || !OddQ[d] || !IntegerQ[w],
    Throw["invalid degree"]];
  If[!MemberQ[{"sunderhauf_reciprocal", "windowed_inverse"}, row["method"]] ||
    row["precision_digits"] =!= 53, Throw["unsupported producer"]];
  If[row["method"] == "windowed_inverse" && !(2 <= w < d && EvenQ[w]),
    Throw["invalid window degree"]];
  radius = hex[row["map_radius"]]; a = hex[row["gap"]]; scale = hex[row["scale"]];
  If[hex[row["map_center"]] != 0 || !(0 < a < radius) || !(scale > 0) ||
    scale != (1 - hex[row["strict_slack"]])/hex[row["normalization"]],
    Throw["invalid physical mapping or scale"]];
  pair = Map[hex, row["fitting_set"], {2}];
  If[pair =!= {{-radius, -a}, {a, radius}}, Throw["wrong physical fitting set"]];
  actual = hex /@ row["coefficients"];
  If[Length[actual] != d + 1, Throw["wrong coefficient count"]];
  formula = sourcePolynomial[row];
  low = chebyshevCoefficients[N[formula, 80], d];
  high = chebyshevCoefficients[N[formula, 120], d];
  stability = Total[Abs[N[low - high, 70]]];
  discrepancy = Total[Abs[N[actual - high, 80]]];
  polynomial = Sum[actual[[j + 1]] ChebyshevT[j, y], {j, 0, d}];
  points = DeleteDuplicates[Flatten[Subdivide[#[[1]], #[[2]], 32] & /@ pair]];
  errors = Abs[N[(polynomial /. y -> #/radius) - scale/#, 80]] & /@ points;
  gapPoints = Subdivide[-a, a, 32];
  structural = AllTrue[actual[[1 ;; ;; 2]], # == 0 &];
  <|"case" -> row["case"], "executor" -> row["executor"], "method" -> row["method"],
    "degree" -> d, "coefficient_l1_difference" -> ToString[InputForm[discrepancy]],
    "reference_precision_l1_difference" -> ToString[InputForm[stability]],
    "coefficient_diagnostic_pass" -> TrueQ[discrepancy < 10^-11],
    "reference_precision_pass" -> TrueQ[stability < 10^-60],
    "structural_parity_pass" -> TrueQ[structural], "fitting_samples" -> Length[points],
    "sampled_scaled_error" -> ToString[InputForm[Max[errors]]],
    "sampled_absolute_inverse_error" -> ToString[InputForm[Max[errors]/scale]],
    "sampled_residual_error" -> ToString[InputForm[Max[Abs[N[
      1 - # (polynomial /. y -> #/radius)/scale, 80]] & /@ points]]],
    "sampled_central_gap_magnitude" -> ToString[InputForm[Max[Abs[N[
      (polynomial /. y -> #/radius)/scale, 80]] & /@ gapPoints]]],
    "uniform_bound" -> Null|>
];

result = CheckAbort[Module[{normal = Unique["normalReturn"], caught},
  (* A tagged Catch does not intercept Throw[value]. The private marker
     distinguishes a normal exit status from every thrown value, including 0. *)
  caught = Catch[{normal, Catch[Check[Module[
    {args, rows, names, expected, identities, checks, agreement, passed, report},
  args = Rest[$ScriptCommandLine];
  If[Length[args] != 2, Throw["expected input JSONL and output JSON paths"]];
  rows = ImportString[#, "RawJSON"] & /@ ReadList[args[[1]], Record];
  names = {"explicit_half", "window_half", "explicit_narrow", "window_narrow",
    "explicit_physical", "window_physical", "explicit_large_radius",
    "explicit_small_radius"};
  If[!AllTrue[rows, AssociationQ[#] && KeyExistsQ[#, "case"] && KeyExistsQ[#, "executor"] &],
    Throw["malformed actual output"]];
  expected = Sort[Flatten[Table[n <> "/" <> e, {n, names}, {e, {"sequenced", "hpx"}}]]];
  identities = Sort[(#["case"] <> "/" <> #["executor"]) & /@ rows];
  If[identities =!= expected, Throw["missing, duplicate, or unexpected actual output"]];
  checks = audit /@ rows;
  agreement = AllTrue[GatherBy[rows, #["case"] &], SameQ @@ Lookup[#, "coefficients"] &];
  passed = agreement && And @@ (TrueQ[#["coefficient_diagnostic_pass"]] &&
    TrueQ[#["reference_precision_pass"]] && TrueQ[#["structural_parity_pass"]] & /@ checks);
  report = <|"runner_completed" -> True, "version" -> $Version,
    "reference_precisions" -> {80, 120},
    "row_count" -> Length[rows], "input_sha256" -> FileHash[args[[1]], "SHA256", "HexString"],
    "primary_sources" -> {"https://arxiv.org/abs/2507.15537",
      "https://doi.org/10.1103/PRXQuantum.2.040203", "https://arxiv.org/abs/1707.05391"},
    "classification" -> "Primary-formula coefficient and finite fitting/residual/gap observations; no uniform certificate",
    "executor_coefficients_identical" -> agreement, "passed" -> passed, "rows" -> checks|>;
  Export[args[[2]], report, "RawJSON"];
  Print["production reciprocal formula checks: ", Length[checks], "; passed: ", passed];
  If[TrueQ[passed], 0, 1]
  ], <|"error" -> "Wolfram evaluation message"|>], _,
    Function[{value, tag}, <|"error" -> "Uncaught tagged Throw",
      "throw_value" -> ToString[InputForm[value]],
      "throw_tag" -> ToString[InputForm[tag]]|>]]}];
  If[MatchQ[caught, {normal, _}], Last[caught],
    <|"error" -> "Uncaught untagged Throw",
      "throw_value" -> ToString[InputForm[caught]]|>]],
  <|"error" -> "Aborted evaluation"|>];
If[IntegerQ[result], Exit[result], Print[result]; Exit[2]];
