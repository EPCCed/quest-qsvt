(* Independent equations for the unit-interval native comparison, 2026-11-26.
   Natural symmetry follows from uniqueness of unrestricted minimax on a
   symmetric interval. These numerical solves are not interval certificates.
   No barycentric weights, reference exchange, or DCT are used here. *)
Module[{make, text, cases},
 text[v_] := If[TrueQ[v == 0], "0",
   StringReplace[ToString[N[v, 80], InputForm],
     {RegularExpression["`[0-9.]*"] -> "", "*^" -> "e"}]];
 make[target_, degree_] := Module[
   {x, modes, coefficientVariables, amplitude, rootVariables, rootCount,
    nextMode, points, f, p, equations, variables, seeds, solution,
    equationResidual, fullPoints, errors, coefficients, offReference},
   modes = Range[If[target == "cosine", 0, 1], degree, 2];
   coefficientVariables = Table[Unique["coefficient$"], {Length[modes]}];
   amplitude = Unique["amplitude$"];
   rootCount = If[target == "cosine", Last[modes]/2, (Last[modes] + 1)/2];
   rootVariables = Table[Unique["root$"], {rootCount}];
   nextMode = Last[modes] + 2;
   points = If[target == "cosine", Join[{0}, rootVariables, {1}],
                                      Join[rootVariables, {1}]];
   f = If[target == "cosine", Cos[x], Sin[x]];
   p = Total[MapThread[#1 ChebyshevT[#2, x] &, {coefficientVariables, modes}]];
   equations = Join[
     Table[((f - p) /. x -> points[[j]]) == (-1)^(j - 1) amplitude,
           {j, Length[points]}],
     Table[(D[f - p, x] /. x -> point) == 0, {point, rootVariables}]];
   variables = Join[coefficientVariables, {amplitude}, rootVariables];
   seeds = Join[Table[If[k == 0, BesselJ[0, 1],
                        2 (-1)^Floor[k/2] BesselJ[k, 1]], {k, modes}],
                {2 BesselJ[nextMode, 1]},
                Reverse[Table[Cos[j Pi/nextMode], {j, rootCount}]]];
   solution = FindRoot[Evaluate[equations],
     Evaluate[Transpose[{variables, N[seeds, 90]}]], WorkingPrecision -> 90,
     AccuracyGoal -> 65, PrecisionGoal -> 65, MaxIterations -> 100];
   equationResidual = Max[Abs[(Subtract @@@ (List @@@ equations)) /. solution]];
   fullPoints = Sort[DeleteDuplicates[Join[points, -points] /. solution]];
   errors = ((f - p) /. x -> # /. solution) & /@ fullPoints;
   coefficients = Table[If[MemberQ[modes, k],
     coefficientVariables[[First[FirstPosition[modes, k]]]] /. solution, 0],
     {k, 0, degree}];
   offReference = {-9/10, -3/7, -1/3, 0, 1/7, 2/3, 9/10};
   <|"target" -> target, "requested_degree" -> degree,
     "raw_chebyshev_coefficients" -> (text /@ coefficients),
     "raw_error_amplitude" -> text[amplitude /. solution],
     "off_reference_points" -> (ToString[#, InputForm] & /@ offReference),
     "raw_off_reference_values" -> (text[(p /. solution) /. x -> #] & /@ offReference),
     "equation_residual" -> text[equationResidual],
     "passed" -> TrueQ[equationResidual < 10^-60 &&
       Length[fullPoints] >= degree + 2 &&
       Max[Abs[errors]] - Min[Abs[errors]] < 10^-60 &&
       And @@ Thread[Most[errors] Rest[errors] < 0] &&
       (rootVariables == {} || (0 < Min[rootVariables /. solution] &&
                                Max[rootVariables /. solution] < 1))]|>
 ];
 cases = Flatten[Table[make[target, degree],
                      {target, {"cosine", "sine"}}, {degree, {1, 4, 6, 8}}]];
 <|"schema_version" -> "1.0.0", "working_precision" -> 90,
   "version" -> $Version, "scope" -> "high_precision_numerical_equioscillation_reference",
   "uniform_certificate" -> False,
   "coefficient_basis" -> "Chebyshev_full_constant_raw_target",
   "cases" -> cases, "all_passed" -> And @@ cases[[All, "passed"]]|>
]
