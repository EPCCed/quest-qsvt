(* Independent direct-cosine checks of eight actual installed-API outputs.
   Invoke: wolframscript -file THIS INPUT.json OUTPUT.json EXPECTED_COMMIT.
   No timing, benchmark importer, FFT implementation or uniform error claim. *)
ClearAll[need, hex, reference, clenshaw, audit];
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
clenshaw[c_, x_] := Module[{a = 0, b = 0, next},
  Do[next = 2 x a - b + c[[j]]; b = a; a = next, {j, Length[c], 2, -1}];
  c[[1]] + x a - b];
reference[grid_, degree_, wp_] := Module[{n = degree + 1, angles, v, weights, c},
  angles = If[degree == 0, {1/2}, If[grid == "interpolation_extrema_fft",
    Range[0, degree]/degree, (Range[0, degree] + 1/2)/n]];
  v = N[(7/16) (Cos[Cos[Pi #]] + 1/8), wp] & /@ angles;
  c = If[degree == 0, v, If[grid == "interpolation_extrema_fft",
    weights = Join[{1/2}, ConstantArray[1, degree - 1], {1/2}];
    Table[(2 weights[[k + 1]]/degree) Total[Table[
      weights[[j + 1]] v[[j + 1]] N[Cos[Pi j k/degree], wp],
      {j, 0, degree}]], {k, 0, degree}],
    Table[If[k == 0, 1/n, 2/n] Total[Table[
      v[[j + 1]] N[Cos[Pi (j + 1/2) k/n], wp], {j, 0, degree}]],
      {k, 0, degree}]]];
  Table[If[EvenQ[k], c[[k + 1]], 0], {k, 0, degree}]];
audit[row_] := Module[{grid = row["method"], degree = row["degree"],
    stored, r80, r120, coefficientError, precisionError, evaluationError},
  need[MemberQ[{"interpolation_extrema_fft", "interpolation_roots_fft"}, grid] &&
    MemberQ[{0, 8, 9, 16}, degree], "unexpected case"];
  need[hex[row["map_center"]] == 4 && hex[row["map_scale"]] == 2 &&
    hex[row["output_scale"]] == 7/16, "changed interpretation"];
  stored = hex /@ row["coefficients"];
  need[Length[stored] == degree + 1, "incomplete coefficient array"];
  r80 = reference[grid, degree, 80]; r120 = reference[grid, degree, 120];
  coefficientError = Total[Abs[N[stored, 120] - r120]];
  precisionError = Total[Abs[r80 - r120]];
  evaluationError = Max[Table[Abs[clenshaw[N[stored, 120], x] -
    clenshaw[r120, x]], {x, N[Subdivide[-1, 1, 256], 120]}]];
  need[coefficientError < 10^-12 && precisionError < 10^-65 &&
    evaluationError < 10^-12, "independent numerical comparison failed"];
  <|"method" -> grid, "degree" -> degree, "coefficient_l1_error" ->
    ToString[coefficientError, InputForm], "reference_precision_distance" ->
    ToString[precisionError, InputForm], "sampled_clenshaw_distance" ->
    ToString[evaluationError, InputForm], "passed" -> True|>];

If[Length[$ScriptCommandLine] != 4, Exit[2]];
result = CheckAbort[Check[Catch[Module[{input, rows, identities, expected},
  input = Import[$ScriptCommandLine[[2]], "RawJSON"];
  need[AssociationQ[input] && input["source_commit"] === $ScriptCommandLine[[4]],
    "source identity mismatch"];
  need[input["target"] === "cos((x-4)/2)+1/8", "changed target"];
  rows = input["records"];
  need[ListQ[rows] && Length[rows] == 8, "incomplete record set"];
  identities = Sort[({#["method"], #["degree"]} &) /@ rows];
  expected = Sort[Tuples[{{"interpolation_extrema_fft", "interpolation_roots_fft"},
    {0, 8, 9, 16}}]];
  need[identities === expected, "duplicate or missing case"];
  <|"source_commit" -> input["source_commit"], "input_sha256" ->
    FileHash[$ScriptCommandLine[[2]], "SHA256", "HexString"],
    "classification" -> "numerical direct-cosine and Clenshaw checks",
    "uniform_proof" -> False, "records" -> (audit /@ rows),
    "normal_completion" -> True|>]], Failure["WolframMessage", <||>]],
  Failure["WolframAbort", <||>]];
If[FailureQ[result], Print[result]; Exit[1]];
If[!TrueQ[result["normal_completion"]] || Length[result["records"]] != 8, Exit[1]];
If[Export[$ScriptCommandLine[[3]], result, "RawJSON"] === $Failed, Exit[1]];
Print["Eight actual interpolation outputs passed independent numerical checks."];
Exit[0];
