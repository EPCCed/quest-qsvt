(* Focused independent checks of twelve actual installed-API outputs.
   Invoke: wolframscript -file THIS INPUT.json OUTPUT.json EXPECTED_COMMIT.
   References are from constrained-reference.wlt and constrained-family-reference.wlt.
   Checks are numerical comparisons, not continuum certificates or performance evidence. *)
ClearAll[need, hex, reference, audit, signShape, projectionChecks];
need[condition_, message_] := If[!TrueQ[condition],
  Throw[Failure["InvalidEvidence", <|"message" -> message|>]]];
hex[s_String] := Module[{u = ToLowerCase[s], sign = 1, parts, digits, exponent},
  need[StringLength[u] <= 48 && StringMatchQ[u,
    RegularExpression["-?0x[0-9a-f]+(\\.[0-9a-f]+)?p[+-]?[0-9]+"]], "invalid hex"];
  If[StringStartsQ[u, "-"], sign = -1; u = StringDrop[u, 1]];
  parts = StringSplit[StringDrop[u, 2], "p"];
  exponent = ToExpression[parts[[2]]];
  need[-1074 <= exponent <= 1024, "invalid exponent"];
  digits = StringSplit[parts[[1]], "."];
  sign FromDigits[StringJoin[digits], 16] 2^exponent/
    16^If[Length[digits] == 2, StringLength[digits[[2]]], 0]];
hex[_] := (need[False, "missing hexadecimal scalar"]);
signShape[y_] := 7 y/4 - y^3;
reference[id_] := Switch[id,
  "inverse", {0, 3/4},
  "soft_peak", {3/32, 0, -3/8},
  "physical_singleton", {3/8},
  "cosine_constant", {3 (1 + Cos[1])/8},
  "colliding_singletons", {1/4},
  "bounded_sign", With[{a = 1/(2 signShape[Cos[29 Pi/128]])}, {0, a, 0, -a/4}],
  _, need[False, "unknown case"]];
projectionChecks[] := Module[{normals, q, rhs = {0, 0, -1}, projected, exact,
    third, y = Cos[29 Pi/128], a, weights},
  normals = Transpose[{{-1, -1, -1}, {-999/1000, ChebyshevT[3, -999/1000], -1}}];
  q = Transpose[Orthogonalize[Append[Transpose[normals], rhs]]];
  need[FullSimplify[Transpose[q].q] === IdentityMatrix[3], "nonorthogonal reference basis"];
  projected = FullSimplify[q.DiagonalMatrix[{0, 0, 1}].Transpose[q].rhs];
  exact = FullSimplify[rhs - normals.LinearSolve[Transpose[normals].normals, Transpose[normals].rhs]];
  need[projected === exact && FullSimplify[Transpose[normals].projected] === {0, 0},
    "orthogonal projection identity failed"];
  third = {-998/1000, ChebyshevT[3, -998/1000], -1};
  need[MatrixRank[Append[Transpose[normals], third]] == 3 &&
    q.DiagonalMatrix[{0, 0, 0}].Transpose[q].rhs === {0, 0, 0},
    "full active rank must have zero nullspace direction"];
  (* Endpoint equioscillation gives b=-a/4. A grid-bound active row fixes a;
     these positive dual weights independently verify the finite optimum. *)
  need[N[signShape[y] - Max[Table[signShape[Cos[j Pi/128]], {j, 0, 128}]], 120] == 0,
    "changed active global grid node"];
  a = 1/(2 signShape[y]);
  weights = {2 - 3 y/(2 signShape[y]), -1 + 3 y/(2 signShape[y])};
  need[And @@ Thread[N[weights, 120] > 0] &&
    FullSimplify[weights.{1/2, 1} == 3 y/(4 signShape[y])] &&
    FullSimplify[weights.{-1, 1} == 3 ChebyshevT[3, y]/(4 signShape[y])],
    "bounded-sign dual witness failed"];
  <|"exact_projection_checks" -> 3, "bounded_sign_positive_dual_witness" -> True|>];
audit[row_] := Module[{id, method, degree, stored, ref, r80, r120,
    coefficientError, precisionDistance, responseDistance, expectedFit,
    expectedError, expectedSamples},
  need[AssociationQ[row], "invalid row"];
  need[And @@ (KeyExistsQ[row, #] & /@ {"case", "method", "degree", "precision_digits",
    "map_center", "map_scale", "output_scale", "normalization", "strict_slack", "global_bound", "sampled_fitting_error",
    "fitting_samples", "fitting_set", "coefficients"}), "missing row fields"];
  id = row["case"]; method = row["method"]; degree = row["degree"];
  need[MemberQ[{"constrained_lp", "constrained_exchange"}, method] &&
    MemberQ[{"inverse", "soft_peak", "physical_singleton", "cosine_constant", "colliding_singletons", "bounded_sign"}, id], "unexpected case"];
  need[row["precision_digits"] === 53 && IntegerQ[degree], "changed native precision"];
  need[hex[row["global_bound"]] == If[id == "bounded_sign", 1/2, 3/4] &&
    hex[row["normalization"]] == 1 &&
    hex[row["strict_slack"]] == Which[id == "colliding_singletons", 0,
      MemberQ[{"inverse", "bounded_sign"}, id], 1/2, True, 1/4] &&
    hex[row["output_scale"]] == Which[id == "colliding_singletons", 1,
      MemberQ[{"inverse", "bounded_sign"}, id], 1/2, True, 3/4] &&
    hex[row["map_center"]] == If[MemberQ[{"physical_singleton", "colliding_singletons"}, id], -1/2, 0] &&
    hex[row["map_scale"]] == If[MemberQ[{"physical_singleton", "colliding_singletons"}, id], 1/2, 1], "changed interpretation"];
  expectedFit = Switch[id,
    "inverse", {{-1, -1/2}, {1/2, 1}},
    "soft_peak", {{-1, -1/2}, {0, 0}, {1/2, 1}},
    "physical_singleton", {{-1, hex["-0x1.999999999999ap-3"]},
      {hex["-0x1.999999999999ap-4"], hex["-0x1.999999999999ap-4"]}},
    "cosine_constant", {{-1, 1}}];
  If[id == "colliding_singletons", expectedFit = {{-2^-56, -2^-56}, {0, 0}}];
  If[id == "bounded_sign", expectedFit = {{-1, -1/2}, {1/2, 1}}];
  need[Map[hex, row["fitting_set"], {2}] === expectedFit, "changed physical fitting set"];
  ref = reference[id]; stored = hex /@ row["coefficients"];
  need[Length[stored] == degree + 1 && Length[stored] == Length[ref], "incomplete coefficients"];
  r80 = N[ref, 80]; r120 = N[ref, 120];
  coefficientError = Total[Abs[N[stored, 120] - r120]];
  precisionDistance = Total[Abs[r80 - r120]];
  responseDistance = Max[Table[Abs[Sum[(N[stored[[k + 1]], 120] - r120[[k + 1]])
    ChebyshevT[k, x], {k, 0, degree}]], {x, N[Subdivide[-1, 1, 256], 120]}]];
  expectedError = Switch[id, "inverse", 5/8, "soft_peak", 9/32,
    "physical_singleton", 3/8, "cosine_constant", 3 (1 - Cos[1])/8,
    "colliding_singletons", 1/4, "bounded_sign", 1/2 - 3 ref[[2]]/4];
  expectedSamples = Switch[id, "inverse", 258, "soft_peak", 259,
    "physical_singleton", 130, "cosine_constant", 129,
    "colliding_singletons", 2, "bounded_sign", 258];
  need[row["fitting_samples"] === expectedSamples &&
    Abs[N[hex[row["sampled_fitting_error"]] - expectedError, 120]] < 10^-8,
    "sampled fitting observation disagrees with independent reference"];
  need[coefficientError < 10^-8 && precisionDistance < 10^-65 &&
    responseDistance < 10^-8, "independent polynomial comparison failed"];
  <|"case" -> id, "method" -> method, "coefficient_l1_error" ->
    ToString[coefficientError, InputForm], "reference_precision_distance" ->
    ToString[precisionDistance, InputForm], "sampled_response_distance" ->
    ToString[responseDistance, InputForm], "passed" -> True|>];

If[Length[$ScriptCommandLine] != 4, Exit[2]];
result = CheckAbort[Module[{normal = Unique["normalReturn"], caught},
  (* The outer plain Catch handles Throw[value]; the inner handler handles
     tagged throws. A private marker distinguishes normal return from any
     thrown value, including a forged association or the integer zero. *)
  caught = Catch[{normal, Check[Catch[MemoryConstrained[TimeConstrained[
  Module[{input, rows, identities, expected, algebra},
    input = Import[$ScriptCommandLine[[2]], "RawJSON"];
    need[AssociationQ[input] && input["source_commit"] === $ScriptCommandLine[[4]],
      "source identity mismatch"];
    need[input["classification"] === "actual installed API coefficients; numerical observations",
      "changed evidence scope"];
    rows = input["records"];
    need[ListQ[rows] && Length[rows] == 12, "incomplete record set"];
    identities = Sort[({#["method"], #["case"]} &) /@ rows];
    expected = Sort[Tuples[{{"constrained_lp", "constrained_exchange"},
      {"inverse", "soft_peak", "physical_singleton", "cosine_constant", "colliding_singletons", "bounded_sign"}}]];
    need[identities === expected, "duplicate or missing case"];
    algebra = projectionChecks[];
    <|"source_commit" -> input["source_commit"], "input_sha256" ->
      FileHash[$ScriptCommandLine[[2]], "SHA256", "HexString"],
      "classification" -> "numerical comparisons with independent constrained references",
      "uniform_proof" -> False, "algebra" -> algebra, "records" -> (audit /@ rows), "normal_completion" -> True|>],
  60, Failure["WolframTimeout", <||>]], 1024^3, Failure["WolframMemoryLimit", <||>]],
  _, Function[{value, tag}, Failure["WolframTaggedThrow", <|
    "value" -> ToString[value, InputForm], "tag" -> ToString[tag, InputForm]|>]]],
  Failure["WolframMessage", <||>]]}];
  If[MatchQ[caught, {normal, _}], Last[caught],
    Failure["WolframUntaggedThrow", <|"value" -> ToString[caught, InputForm]|>]]],
  Failure["WolframAbort", <||>]];
If[FailureQ[result], Print[result]; Exit[1]];
If[!AssociationQ[result] || !TrueQ[result["normal_completion"]] ||
  Length[result["records"]] != 12, Exit[1]];
If[Check[Export[$ScriptCommandLine[[3]], result, "RawJSON"], $Failed] === $Failed, Exit[1]];
Print["Twelve actual constrained outputs and projection algebra passed independent checks."];
Exit[0];
