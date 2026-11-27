(* Usage: wolframscript -file THIS INPUT.json NEGATIVE.json POSITIVE.json OUTPUT.json COMMIT
   Independent references for actual installed-API coefficients, tail choices,
   and the two coherent SELECT action outputs. Numerical comparisons do not
   certify rounded coefficients, synthesis responses, or uniform accuracy. *)
ClearAll[need, hex, bound, coefficients, auditAction, auditTail];
need[c_, message_] := If[!TrueQ[c],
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
bound["factorial", u_, d_] := Log[4] + d Log[u/2] - LogGamma[d + 1];
bound["kapteyn", u_, d_] := (Log[2] - d ArcCosh[d/u] + Sqrt[d^2-u^2]
  - Log[1-Exp[-ArcCosh[d/u]]]);
coefficients[t_, degree_, wp_] := N[Table[
  If[n == 0, 1, 2] (-I)^n BesselJ[n, t], {n, 0, degree}], wp];
auditTail[row_] := Module[{kind = row["bound"], u = hex[row["effective_time"]],
    d = row["degree"] + 1, stored = hex[row["log_tail_estimate"]], reference, first},
  need[MemberQ[{"factorial", "kapteyn"}, kind] &&
    MemberQ[{1,4,16,64,128}, u] && IntegerQ[d] && 1 <= d <= 257,
    "changed tail case"];
  first = First[Select[Range[Floor[u]+1, 257],
    N[bound[kind, u, #], 100] <= Log[10^-6] &]];
  reference = N[bound[kind, u, d], 100];
  need[d == first && Abs[reference - stored] < 10^-10,
    "native degree or log-tail estimate differs from independent reference"];
  <|"bound" -> kind, "effective_time" -> u, "first_omitted_order" -> d,
    "log_estimate_error" -> ToString[Abs[reference - stored], InputForm],
    "passed" -> True|>];
auditAction[row_, action_, time_] := Module[{scale, tau, stored, c80, c120,
    h, actual, reference80, reference120, coefficientError, actionError},
  need[hex[row["physical_time"]] == time && hex[row["alpha"]] == 2 &&
    row["degree"] == 12, "changed physical interpretation"];
  scale = hex[row["output_scale"]]; tau = 2 time;
  need[scale == 7/16, "changed normalization"];
  stored = (hex /@ row["cosine_coefficients"]) - I (hex /@ row["sine_coefficients"]);
  need[Length[stored] == 13, "incomplete coefficients"];
  c80 = scale coefficients[tau, 12, 80]; c120 = scale coefficients[tau, 12, 120];
  coefficientError = Total[Abs[N[stored,120] - c120]];
  need[coefficientError < 10^-13 && Total[Abs[c80-c120]] < 10^-65,
    "independent Bessel coefficient check failed"];
  need[action["case_id"] === row["action_input"]["case_id"] &&
    action["candidate_id"] === "jacobi_anger_fixed" &&
    action["physical_time"] == time && action["encoding_alpha"] == 2 &&
    action["effective_time"] == tau && TrueQ[action["accuracy_accepted"]],
    "mismatched or failed native action"];
  need[action["source_oracle_occurrences"] == action["expected_source_oracle_occurrences"] &&
    action["executed_basis_vectors"] == 2 &&
    Max[Abs[action["full_register_mass"] - 1]] < 10^-10,
    "incomplete coherent SELECT action"];
  h = {{1/4,(1-2I)/4},{(1+2I)/4,-1/2}};
  actual = Partition[(hex[#[[1]]] + I hex[#[[2]]]) & /@
    action["extracted_logical_matrix"], 2];
  need[Dimensions[actual] === {2,2}, "incomplete logical matrix"];
  reference80 = (scale/2) MatrixExp[N[-I time h,80]];
  reference120 = (scale/2) MatrixExp[N[-I time h,120]];
  actionError = Norm[N[actual,120] - reference120, "Frobenius"];
  need[actionError < 10^-7 && Norm[reference80-reference120,"Frobenius"] < 10^-65,
    "independent MatrixExp comparison failed"];
  need[Norm[N[actual,100] - (scale/2) MatrixExp[N[I time h,100]],"Frobenius"] > 10^-2 &&
    Norm[N[actual,100] - (scale/2) MatrixExp[N[-2 I time h,100]],"Frobenius"] > 10^-2,
    "action fixture cannot distinguish sign or double alpha errors"];
  <|"physical_time" -> time, "coefficient_l1_error" -> ToString[coefficientError,InputForm],
    "matrix_frobenius_error" -> ToString[actionError,InputForm],
    "global_phase_alignment" -> False, "passed" -> True|>];

If[Length[$ScriptCommandLine] != 6, Exit[2]];
result = CheckAbort[Check[Catch[TimeConstrained[MemoryConstrained[Module[
  {input, negative, positive, rows, tails, identities, formulaChecks},
  input = Import[$ScriptCommandLine[[2]], "RawJSON"];
  negative = Import[$ScriptCommandLine[[3]], "RawJSON"];
  positive = Import[$ScriptCommandLine[[4]], "RawJSON"];
  need[AssociationQ[input] && input["source_commit"] === $ScriptCommandLine[[6]],
    "source identity mismatch"];
  rows = input["records"]; tails = input["tails"];
  need[ListQ[rows] && Length[rows] == 2 && ListQ[tails] && Length[tails] == 10,
    "incomplete actual output packet"];
  identities = Sort[({#["bound"],hex[#["effective_time"]]}&) /@ tails];
  need[identities === Sort[Tuples[{{"factorial","kapteyn"},{1,4,16,64,128}}]],
    "duplicate or missing tail case"];
  formulaChecks = {
    (* acosh(5/3)=log(3), so the complete majorant is exp(4)/81. *)
    FullSimplify[bound["kapteyn",3,5] == 4-4 Log[3]],
    FullSimplify[D[z ArcCosh[z/u]-Sqrt[z^2-u^2],z] == ArcCosh[z/u],
      Assumptions -> z > u > 0],
    FullSimplify[1-Exp[-ArcTanh[v]] == 2v/(1+v+Sqrt[1-v^2]),
      Assumptions -> 0 < v < 1],
    (v^67/(67(1-v^2)) /. v -> 1/4) < 2^-139};
  need[And@@formulaChecks, "exact tail identities failed"];
  <|"source_commit" -> input["source_commit"], "input_sha256" ->
    (FileHash[#, "SHA256", "HexString"] & /@ $ScriptCommandLine[[2;;4]]),
    "classification" -> "exact identities and independent numerical actual-output comparisons",
    "uniform_proof" -> False, "formula_checks" -> formulaChecks,
    "tails" -> (auditTail /@ tails),
    "actions" -> {auditAction[rows[[1]],negative,-1/2],auditAction[rows[[2]],positive,1/2]},
    "normal_completion" -> True|>],1024^3],120]],
  Failure["WolframMessage",<||>]], Failure["WolframAbort",<||>]];
If[FailureQ[result] || !AssociationQ[result] || !TrueQ[result["normal_completion"]],
  Print[result]; Exit[1]];
If[Export[$ScriptCommandLine[[5]], result, "RawJSON"] === $Failed, Exit[1]];
Print["Actual Hamiltonian coefficients, tails and both signed SELECT actions passed independent checks."];
Exit[0];
