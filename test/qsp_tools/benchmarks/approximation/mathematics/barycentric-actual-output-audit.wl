(* Pure independent audit: call Get[this file][nativeMathPacket, oracleJSON].
   The shared campaign auditor establishes request/artifact/provenance joins.
   Here native hexadecimal coefficients and finite decimal reference values
   become exact rationals before any basis evaluation or subtraction.
   A difference from a numerical reference is not a uniform target-error
   certificate, nor an isolated bound on barycentric-to-Chebyshev conversion. *)
Function[{packet, oracle}, Module[
 {integer, number, fraction, evaluate, checks, tolerance = 1/10^10},
 integer[s_String] := Module[{sign = 1, digits = s},
   If[StringStartsQ[digits, "-"], sign = -1; digits = StringDrop[digits, 1]];
   If[StringStartsQ[digits, "+"], digits = StringDrop[digits, 1]];
   If[!StringMatchQ[digits, DigitCharacter ..], Throw["invalid integer"]];
   sign FromDigits[digits]];
 number[s_String, base_] := Module[{value = ToLowerCase[s], sign = 1,
     pieces, mantissa, exponent, digits, fractional},
   If[StringStartsQ[value, "-"], sign = -1; value = StringDrop[value, 1]];
   If[StringStartsQ[value, "+"], value = StringDrop[value, 1]];
   If[base == 16,
     If[!StringStartsQ[value, "0x"], Throw["missing hexadecimal prefix"]];
     value = StringDrop[value, 2]];
   pieces = StringSplit[value, If[base == 16, "p", "e"]];
   If[Length[pieces] < 1 || Length[pieces] > 2, Throw["invalid exponent"]];
   mantissa = First[pieces]; exponent = If[Length[pieces] == 2, integer[Last[pieces]], 0];
   If[!StringMatchQ[mantissa, RegularExpression[
        If[base == 16, "[0-9a-f]+(\\.[0-9a-f]*)?", "[0-9]+(\\.[0-9]*)?"]]],
     Throw["invalid mantissa"]];
   fractional = If[StringContainsQ[mantissa, "."],
                    StringLength[Last[StringSplit[mantissa, ".", All]]], 0];
   digits = StringDelete[mantissa, "."];
   sign FromDigits[digits, base] * If[base == 16, 2^exponent, 10^exponent] / base^fractional];
 fraction[s_String] := Module[{parts = StringSplit[s, "/"]},
   If[Length[parts] == 1, integer[First[parts]],
     If[Length[parts] != 2 || integer[Last[parts]] <= 0, Throw["invalid fraction"]];
     integer[First[parts]]/integer[Last[parts]]]];
 evaluate[c_List, x_] := Total[MapIndexed[#1 ChebyshevT[First[#2] - 1, x] &, c]];
 checks = Map[Function[row, Catch[Module[
    {request, reference, coefficients, expected, scale, points, values,
     coefficientDifference, offReferenceDifference, nativeScale, valid},
    request = row["request_exact_binary64"];
    reference = SelectFirst[oracle["cases"],
      #["target"] == request["target"] && #["requested_degree"] == request["degree"] &,
      Missing["reference"]];
    If[MissingQ[reference], Throw["missing reference"]];
    coefficients = number[#, 16] & /@ row["stored_coefficients"];
    If[Length[coefficients] > request["degree"] + 1 || coefficients == {},
      Throw["invalid coefficient count"]];
    coefficients = PadRight[coefficients, request["degree"] + 1];
    scale = number[row["output_scale_native"], 16];
    nativeScale = integer[request["output_scale"]["exact_numerator"]] /
                  integer[request["output_scale"]["exact_denominator"]];
    expected = scale (number[#, 10] & /@ reference["raw_chebyshev_coefficients"]);
    points = fraction /@ reference["off_reference_points"];
    values = scale (number[#, 10] & /@ reference["raw_off_reference_values"]);
    If[Length[expected] != Length[coefficients] || Length[points] != Length[values],
      Throw["reference dimensions differ"]];
    coefficientDifference = Total[Abs[coefficients - expected]];
    offReferenceDifference = Max[Abs[(evaluate[coefficients, #] & /@ points) - values]];
    valid = TrueQ[scale > 0 && scale == nativeScale &&
      coefficientDifference <= tolerance && offReferenceDifference <= tolerance];
    <|"identity" -> row["identity"], "method" -> row["method"],
      "request_sha256" -> row["request_sha256"], "artifact_sha256" -> row["artifact_sha256"],
      "target" -> request["target"], "requested_degree" -> request["degree"],
      "coefficient_l1_difference_exact" -> ToString[coefficientDifference, InputForm],
      "off_reference_difference_exact" -> ToString[offReferenceDifference, InputForm],
      "coefficient_l1_difference_numerical" -> ToString[N[coefficientDifference, 30], InputForm],
      "off_reference_difference_numerical" -> ToString[N[offReferenceDifference, 30], InputForm],
      "passed" -> valid|>
   ], _, Function[{failure, tag}, <|"identity" -> row["identity"],
                                  "failure" -> failure, "passed" -> False|>]]], packet["records"]];
 <|"schema_version" -> "1.0.0", "campaign_sha256" -> packet["campaign_sha256"],
   "source_commit" -> packet["source_commit"], "version" -> $Version,
   "scope" -> "exact stored-polynomial comparison with finite-decimal numerical reference",
   "uniform_target_error_certificate" -> False, "isolated_conversion_error_certificate" -> False,
   "tolerance" -> ToString[tolerance, InputForm], "check_count" -> Length[checks],
   "all_observed_passed" -> (Length[checks] > 0 && And @@ checks[[All, "passed"]]),
   "checks" -> checks,
   "excluded_without_coefficients" -> Lookup[packet, "excluded_without_coefficients", {}]|>
]]
