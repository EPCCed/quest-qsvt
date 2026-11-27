(* Focused independent checks of eight actual installed-API outputs.
   Invoke: wolframscript -file THIS INPUT.json OUTPUT.json EXPECTED_COMMIT.
   References are from constrained-reference.wlt and constrained-family-reference.wlt.
   Checks are numerical comparisons, not continuum certificates or performance evidence. *)
ClearAll[need, hex, reference, audit];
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
reference[id_] := Switch[id,
  "inverse", {0, 3/4},
  "soft_peak", {3/32, 0, -3/8},
  "physical_singleton", {3/8},
  "cosine_constant", {3 (1 + Cos[1])/8},
  _, need[False, "unknown case"]];
audit[row_] := Module[{id, method, degree, stored, ref, r80, r120,
    coefficientError, precisionDistance, responseDistance, expectedFit,
    expectedError, expectedSamples},
  need[AssociationQ[row], "invalid row"];
  need[And @@ (KeyExistsQ[row, #] & /@ {"case", "method", "degree", "precision_digits",
    "map_center", "map_scale", "output_scale", "normalization", "strict_slack", "global_bound", "sampled_fitting_error",
    "fitting_samples", "fitting_set", "coefficients"}), "missing row fields"];
  id = row["case"]; method = row["method"]; degree = row["degree"];
  need[MemberQ[{"constrained_lp", "constrained_exchange"}, method] &&
    MemberQ[{"inverse", "soft_peak", "physical_singleton", "cosine_constant"}, id], "unexpected case"];
  need[row["precision_digits"] === 53 && IntegerQ[degree], "changed native precision"];
  need[hex[row["global_bound"]] == 3/4 &&
    hex[row["normalization"]] == 1 &&
    hex[row["strict_slack"]] == If[id == "inverse", 1/2, 1/4] &&
    hex[row["output_scale"]] == If[id == "inverse", 1/2, 3/4] &&
    hex[row["map_center"]] == If[id == "physical_singleton", -1/2, 0] &&
    hex[row["map_scale"]] == If[id == "physical_singleton", 1/2, 1], "changed interpretation"];
  expectedFit = Switch[id,
    "inverse", {{-1, -1/2}, {1/2, 1}},
    "soft_peak", {{-1, -1/2}, {0, 0}, {1/2, 1}},
    "physical_singleton", {{-1, hex["-0x1.999999999999ap-3"]},
      {hex["-0x1.999999999999ap-4"], hex["-0x1.999999999999ap-4"]}},
    "cosine_constant", {{-1, 1}}];
  need[Map[hex, row["fitting_set"], {2}] === expectedFit, "changed physical fitting set"];
  ref = reference[id]; stored = hex /@ row["coefficients"];
  need[Length[stored] == degree + 1 && Length[stored] == Length[ref], "incomplete coefficients"];
  r80 = N[ref, 80]; r120 = N[ref, 120];
  coefficientError = Total[Abs[N[stored, 120] - r120]];
  precisionDistance = Total[Abs[r80 - r120]];
  responseDistance = Max[Table[Abs[Sum[(N[stored[[k + 1]], 120] - r120[[k + 1]])
    ChebyshevT[k, x], {k, 0, degree}]], {x, N[Subdivide[-1, 1, 256], 120]}]];
  expectedError = Switch[id, "inverse", 5/8, "soft_peak", 9/32,
    "physical_singleton", 3/8, "cosine_constant", 3 (1 - Cos[1])/8];
  expectedSamples = Switch[id, "inverse", 258, "soft_peak", 259,
    "physical_singleton", 130, "cosine_constant", 129];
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
result = CheckAbort[Check[Catch[MemoryConstrained[TimeConstrained[
  Module[{input, rows, identities, expected},
    input = Import[$ScriptCommandLine[[2]], "RawJSON"];
    need[AssociationQ[input] && input["source_commit"] === $ScriptCommandLine[[4]],
      "source identity mismatch"];
    need[input["classification"] === "actual installed API coefficients; numerical observations",
      "changed evidence scope"];
    rows = input["records"];
    need[ListQ[rows] && Length[rows] == 8, "incomplete record set"];
    identities = Sort[({#["method"], #["case"]} &) /@ rows];
    expected = Sort[Tuples[{{"constrained_lp", "constrained_exchange"},
      {"inverse", "soft_peak", "physical_singleton", "cosine_constant"}}]];
    need[identities === expected, "duplicate or missing case"];
    <|"source_commit" -> input["source_commit"], "input_sha256" ->
      FileHash[$ScriptCommandLine[[2]], "SHA256", "HexString"],
      "classification" -> "numerical comparisons with independent constrained references",
      "uniform_proof" -> False, "records" -> (audit /@ rows), "normal_completion" -> True|>],
  60, Failure["WolframTimeout", <||>]], 1024^3, Failure["WolframMemoryLimit", <||>]],
  _, Function[{value, tag}, Failure["WolframThrow", <|"value" -> ToString[value, InputForm]|>]]],
  Failure["WolframMessage", <||>]], Failure["WolframAbort", <||>]];
If[FailureQ[result], Print[result]; Exit[1]];
If[!AssociationQ[result] || !TrueQ[result["normal_completion"]] ||
  Length[result["records"]] != 8, Exit[1]];
If[Check[Export[$ScriptCommandLine[[3]], result, "RawJSON"], $Failed] === $Failed, Exit[1]];
Print["Eight actual constrained outputs passed independent numerical checks."];
Exit[0];
