(* Four actual installed-API outputs. Independent high-precision equations;
   no barycentric weights, numerical exchange or DCT used for the reference.
   wolframscript -file THIS INPUT.json OUTPUT.json EXPECTED_COMMIT *)
ClearAll[need, hex, reference, audit];
need[c_, message_] := If[!TrueQ[c], Throw[Failure["InvalidEvidence", <|"message" -> message|>]]];
hex[s_String] := Module[{u = ToLowerCase[s], sign = 1, parts, digits, exponent},
  need[StringLength[u] <= 48 && StringMatchQ[u,
    RegularExpression["-?0x[0-9a-f]+(\\.[0-9a-f]+)?p[+-]?[0-9]+"]], "invalid hex"];
  If[StringStartsQ[u, "-"], sign = -1; u = StringDrop[u, 1]];
  parts = StringSplit[StringDrop[u, 2], "p"]; exponent = ToExpression[parts[[2]]];
  need[-1074 <= exponent <= 1024, "invalid exponent"];
  digits = StringSplit[parts[[1]], "."];
  sign FromDigits[StringJoin[digits], 16] 2^exponent/
    16^If[Length[digits] == 2, StringLength[digits[[2]]], 0]];
hex[_] := need[False, "missing hexadecimal scalar"];
reference[target_, degree_, wp_] := Module[
  {x, modes, cs, amplitude, roots, next, points, f, p, equations, variables,
   seeds, solution, residual, coefficients},
  modes = Range[If[target == "cosine", 0, 1], degree, 2];
  cs = Table[Unique["c$"], {Length[modes]}]; amplitude = Unique["amplitude$"];
  roots = Table[Unique["root$"],
    {If[target == "cosine", Last[modes]/2, (Last[modes] + 1)/2]}];
  next = Last[modes] + 2;
  points = If[target == "cosine", Join[{0}, roots, {1}], Join[roots, {1}]];
  f = If[target == "cosine", Cos[x], Sin[x]];
  p = Total[MapThread[#1 ChebyshevT[#2, x] &, {cs, modes}]];
  equations = Join[Table[((f - p) /. x -> points[[j]]) == (-1)^(j - 1) amplitude,
    {j, Length[points]}], Table[(D[f - p, x] /. x -> r) == 0, {r, roots}]];
  variables = Join[cs, {amplitude}, roots];
  seeds = Join[Table[If[k == 0, BesselJ[0, 1], 2 (-1)^Floor[k/2] BesselJ[k, 1]],
    {k, modes}], {2 BesselJ[next, 1]}, Reverse[Table[Cos[j Pi/next], {j, Length[roots]}]]];
  solution = FindRoot[Evaluate[equations], Evaluate[Transpose[{variables, N[seeds, wp]}]],
    WorkingPrecision -> wp, AccuracyGoal -> wp - 25, PrecisionGoal -> wp - 25, MaxIterations -> 100];
  residual = Max[Abs[(Subtract @@@ (List @@@ equations)) /. solution]];
  need[residual < 10^(-wp + 30), "reference equation residual"];
  need[roots == {} || (0 < Min[roots /. solution] && Max[roots /. solution] < 1),
    "reference roots out of domain"];
  coefficients = Table[If[MemberQ[modes, k], cs[[First[FirstPosition[modes, k]]]] /. solution, 0],
    {k, 0, degree}];
  (15/32) coefficients];
audit[row_] := Module[{target, degree, stored, r80, r120,
  coefficientError, precisionError, evaluationError},
  need[AssociationQ[row] && And @@ (KeyExistsQ[row, #] & /@
    {"target", "degree", "method", "map_center", "map_scale", "output_scale", "coefficients"}),
    "missing row fields"];
  target = row["target"]; degree = row["degree"];
  need[row["method"] === "barycentric_remez" && MemberQ[{"sine", "cosine"}, target] &&
    MemberQ[{1, 4}, degree], "unexpected case"];
  need[hex[row["map_center"]] == 4 && hex[row["map_scale"]] == 2 &&
    hex[row["output_scale"]] == 15/32, "changed interpretation"];
  need[ListQ[row["coefficients"]], "invalid coefficient array"];
  stored = hex /@ row["coefficients"];
  need[Length[stored] == degree + 1, "incomplete coefficient array"];
  r80 = reference[target, degree, 80]; r120 = reference[target, degree, 120];
  coefficientError = Total[Abs[N[stored, 120] - r120]];
  precisionError = Total[Abs[r80 - r120]];
  evaluationError = Max[Table[Abs[Total[Table[
    (N[stored[[k + 1]], 120] - r120[[k + 1]]) ChebyshevT[k, x], {k, 0, degree}]]],
    {x, N[{-9/10, -3/7, -1/3, 0, 1/7, 2/3, 9/10}, 120]}]];
  need[coefficientError < 10^-9 && precisionError < 10^-50 && evaluationError < 10^-9,
    "independent comparison failed"];
  <|"target" -> target, "degree" -> degree, "coefficient_l1_distance" ->
    ToString[coefficientError, InputForm], "reference_precision_distance" ->
    ToString[precisionError, InputForm], "off_reference_distance" ->
    ToString[evaluationError, InputForm], "passed" -> True|>];
If[Length[$ScriptCommandLine] != 4, Exit[2]];
result = CheckAbort[Module[{normal = Unique["normalReturn"], caught},
  (* Preserve plain Throw handling and distinguish normal completion from
     any tagged or untagged thrown value. *)
  caught = Catch[{normal, Check[Catch[TimeConstrained[MemoryConstrained[Module[{input, rows},
  input = Import[$ScriptCommandLine[[2]], "RawJSON"];
  need[AssociationQ[input] && input["source_commit"] === $ScriptCommandLine[[4]],
    "source identity mismatch"];
  need[input["classification"] === "actual installed API coefficients; numerical observations",
    "changed evidence scope"];
  rows = input["records"];
  need[ListQ[rows] && Length[rows] == 4, "incomplete record set"];
  need[Sort[({#["target"], #["degree"]} &) /@ rows] ===
    Sort[Tuples[{{"sine", "cosine"}, {1, 4}}]], "duplicate or missing case"];
  <|"source_commit" -> input["source_commit"], "input_sha256" ->
    FileHash[$ScriptCommandLine[[2]], "SHA256", "HexString"], "version" -> $Version,
    "classification" -> "numerical equioscillation and stored-coefficient comparisons",
    "uniform_proof" -> False, "records" -> (audit /@ rows), "normal_completion" -> True|>],
    1024^3, Failure["MemoryLimit", <||>]], 60, Failure["TimeLimit", <||>]],
    _, Function[{value, tag}, Failure["WolframTaggedThrow", <|
      "value" -> ToString[value, InputForm], "tag" -> ToString[tag, InputForm]|>]]],
    Failure["WolframMessage", <||>]]}];
  If[MatchQ[caught, {normal, _}], Last[caught],
    Failure["WolframUntaggedThrow", <|"value" -> ToString[caught, InputForm]|>]]],
  Failure["WolframAbort", <||>]];
If[FailureQ[result], Print[result]; Exit[1]];
If[!AssociationQ[result] || !TrueQ[result["normal_completion"]] ||
  Length[result["records"]] != 4, Exit[1]];
If[Check[Export[$ScriptCommandLine[[3]], result, "RawJSON"], $Failed] === $Failed, Exit[1]];
Print["Four actual barycentric outputs passed independent numerical checks."];
Exit[0];
