(* Actual public-API affine-map witness and regular-domain control.
   wolframscript -file THIS INPUT.json OUTPUT.json EXPECTED_COMMIT red|green
   Pachon--Trefethen (2009), section 1, equation (1.1), defines the error
   using f and the same polynomial p on I=[a,b]:
   https://people.maths.ox.ac.uk/trefethen/publication/PDF/2009_132.pdf
   Hexadecimal binary64 outputs are decoded exactly, without padding their
   precision. This is a finite numerical audit, not a uniform-error proof. *)
ClearAll[need, hex, inspect];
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
inspect[row_] := Module[{center, scale, coefficients, errors},
  center = hex[row["map_center"]]; scale = hex[row["map_scale"]];
  need[row["method"] === "barycentric_remez", "unexpected method"];
  coefficients = hex /@ row["coefficients"];
  need[Length[coefficients] == 2, "incomplete polynomial"];
  need[Length[row["observations"]] == 3, "incomplete observations"];
  errors = Map[Function[observation, Module[{x, y, target, value, residual},
    x = hex[observation["physical"]]; y = (x - center)/scale;
    target = hex[observation["target"]]; value = hex[observation["value"]];
    residual = hex[observation["absolute_residual"]];
    need[target == y, "changed target interpretation"];
    need[Abs[value - (coefficients[[1]] + coefficients[[2]] y)] < 10^-14,
      "public evaluation does not use stored affine map"];
    need[Abs[residual - Abs[value - target]] < 10^-14, "inconsistent residual"];
    residual]], row["observations"]];
  <|"coefficients" -> coefficients, "max_residual" -> Max[errors],
    "reported_maximum" -> hex[row["sampled_maximum"]]|>];
If[Length[$ScriptCommandLine] != 5, Exit[2]];
result = CheckAbort[Module[{normal = Unique["normalReturn"], caught},
  caught = Catch[{normal, Check[Catch[TimeConstrained[MemoryConstrained[Module[
    {input, mode, narrow, control, observed, accepted, epsilon = 2^-52},
    input = Import[$ScriptCommandLine[[2]], "RawJSON"];
    mode = $ScriptCommandLine[[5]];
    need[MemberQ[{"red", "green"}, mode], "invalid mode"];
    need[input["source_commit"] === $ScriptCommandLine[[4]], "source identity mismatch"];
    need[input["classification"] === "actual installed API affine-map observations",
      "changed evidence scope"];
    need[Length[input["records"]] == 2, "incomplete cases"];
    {narrow, control} = input["records"];
    need[hex[narrow["lower"]] == 1 && hex[narrow["upper"]] == 1 + 3 epsilon &&
      hex[narrow["map_center"]] == 1 + 2 epsilon &&
      hex[narrow["map_scale"]] == 2 epsilon &&
      hex[narrow["upper_standard"]] == 1/2, "changed narrow witness"];
    (* Endpoint interpolation sends t=1 to the upper endpoint; the stored
       map assigns that exact physical value t=1/2. *)
    need[(hex[narrow["upper"]] - hex[narrow["map_center"]])/
      hex[narrow["map_scale"]] == 1/2, "affine-map identity"];
    If[mode == "red",
      need[TrueQ[narrow["accepted"]] && narrow["target_calls"] > 0, "missing original output"];
      observed = inspect[narrow];
      need[Total[Abs[observed["coefficients"] - {-1/4, 3/4}]] < 10^-13 &&
        Abs[observed["max_residual"] - 3/8] < 10^-13 &&
        Abs[observed["reported_maximum"] - 1/4] < 10^-13 &&
        observed["max_residual"] > observed["reported_maximum"] + 1/10,
        "original mapping mismatch not reproduced"],
      need[!TrueQ[narrow["accepted"]] && TrueQ[narrow["unsupported_request"]] &&
        narrow["target_calls"] == 0, "unsupported mapping reached target production"]];
    need[hex[control["lower"]] == 2 && hex[control["upper"]] == 6 &&
      hex[control["map_center"]] == 4 && hex[control["map_scale"]] == 2 &&
      TrueQ[control["accepted"]], "changed regular control"];
    accepted = inspect[control];
    need[Total[Abs[accepted["coefficients"] - {0, 1}]] < 10^-13 &&
      accepted["max_residual"] < 10^-13, "regular control failed"];
    <|"source_commit" -> input["source_commit"], "input_sha256" ->
      FileHash[$ScriptCommandLine[[2]], "SHA256", "HexString"], "version" -> $Version,
      "mode" -> mode, "classification" -> "exact decoding and finite actual-output residual audit",
      "uniform_proof" -> False, "passed" -> True, "normal_completion" -> True|>],
    1024^3, Failure["MemoryLimit", <||>]], 60, Failure["TimeLimit", <||>]],
    _, Function[{value, tag}, Failure["WolframTaggedThrow", <|
      "value" -> ToString[value, InputForm], "tag" -> ToString[tag, InputForm]|>]]],
    Failure["WolframMessage", <||>]]}];
  If[MatchQ[caught, {normal, _}], Last[caught],
    Failure["WolframUntaggedThrow", <|"value" -> ToString[caught, InputForm]|>]]],
  Failure["WolframAbort", <||>]];
If[FailureQ[result], Print[result]; Exit[1]];
If[!AssociationQ[result] || !TrueQ[result["normal_completion"]], Exit[1]];
If[Check[Export[$ScriptCommandLine[[3]], result, "RawJSON"], $Failed] === $Failed, Exit[1]];
Print["Actual barycentric affine-map audit passed: ", result["mode"]];
Exit[0];
