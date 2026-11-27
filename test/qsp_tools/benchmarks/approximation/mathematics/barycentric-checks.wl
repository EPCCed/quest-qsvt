(* Exact research checks for quest-qsvt-ewh.31, 2026-11-20.
   No package installation, global ClearAll, production implementation or timing.
   All user symbols are lexical to this Module. *)
Module[{x, z, y, eps, weights, bary, dct1, dct2, laurentCoefficients,
  check, checks = {}, fixtures = {}, n, variant, nodes, vals, signs, w, h,
  ordinates, p, dense, expected, transformed, coeffs, logs, scaled, cap,
  oldNodes, oldH, oldP, newNodes, newH, newP, e, nearNodes, ratio,
  perturbed, converted, rationalBary, weightPerturbation, numericNotes},

 weights[t_List] := Table[1/(Times @@ (t[[i]] - Delete[t, i])), {i, Length[t]}];
 bary[t_List, v_List, wt_List, u_] :=
   Together[Total[wt v/(u - t)]/Total[wt/(u - t)]];
 dct1[poly_, degree_Integer] := If[degree == 0, {poly /. x -> 0},
   Table[FullSimplify[(2/degree) If[k == 0 || k == degree, 1/2, 1]
      Sum[If[j == 0 || j == degree, 1/2, 1]
        (poly /. x -> Cos[j Pi/degree]) Cos[k j Pi/degree],
        {j, 0, degree}]], {k, 0, degree}]];
 dct2[poly_, degree_Integer] := Table[
   FullSimplify[If[k == 0, 1, 2]/(degree + 1)
     Sum[(poly /. x -> Cos[(j + 1/2) Pi/(degree + 1)])
       Cos[k (j + 1/2) Pi/(degree + 1)], {j, 0, degree}]],
   {k, 0, degree}];
 laurentCoefficients[poly_, degree_Integer] := Module[{lp},
   lp = Expand[poly /. x -> (z + 1/z)/2];
   Table[If[k == 0, 1, 2] Coefficient[lp, z, k], {k, 0, degree}]];
 check[id_String, expr_] := AppendTo[checks,
   <|"id" -> id, "passed" -> TrueQ[expr]|>];

 (* Four distinct rational reference geometries at each degree 0..6.
    Dense solves use an independent Chebyshev alternation matrix. *)
 Do[
   nodes = Switch[variant,
     1, Table[-1 + 2 j/(n + 1), {j, 0, n + 1}],
     2, Table[-1 + 2 (j/(n + 1))^2, {j, 0, n + 1}],
     3, Table[-1 + 2 (j/(n + 1))^3, {j, 0, n + 1}],
     4, Table[3 + 5 j/(n + 1), {j, 0, n + 1}]];
   vals = (1/7 + 2 # - #^2/3 + #^(n + 3)/11 & /@ nodes);
   signs = Table[(-1)^j, {j, 0, n + 1}]; w = weights[nodes];
   h = Together[w.vals/(w.signs)]; ordinates = vals - signs h;
   p = Expand[InterpolatingPolynomial[Transpose[{nodes, ordinates}], x]];
   dense = LinearSolve[Table[
     Append[Table[ChebyshevT[k, nodes[[i]]], {k, 0, n}], signs[[i]]],
     {i, Length[nodes]}], vals];
   expected = Sum[dense[[k + 1]] ChebyshevT[k, x], {k, 0, n}];
   check["reference-" <> ToString[n] <> "-" <> ToString[variant],
     Exponent[p, x] <= n && Together[p - expected] == 0 &&
     h == Last[dense] && Together[bary[nodes, ordinates, w, x] - p] == 0 &&
     And @@ Table[Together[(p /. x -> nodes[[i]]) - ordinates[[i]]] == 0,
       {i, Length[nodes]}] &&
     w.signs == (-1)^(n + 1) Total[Abs[w]] &&
     And @@ Table[Together[Total[w If[k == 0, ConstantArray[1, Length[nodes]], nodes^k]]] == 0, {k, 0, n}] &&
     Together[Total[w nodes^(n + 1)]] == 1];
   AppendTo[fixtures, <|"degree" -> n, "variant" -> variant,
     "nodes" -> ToString[nodes, InputForm], "h" -> ToString[h, InputForm],
     "polynomial" -> ToString[p, InputForm]|>],
   {n, 0, 6}, {variant, 1, 4}];

 (* Exact monic minimax polynomials: f=x^(n+1), e=2^-n T_(n+1).
    This checks genuine extremal locations and the residual sign convention. *)
 Do[
   nodes = Table[Cos[(n + 1 - j) Pi/(n + 1)], {j, 0, n + 1}];
   vals = nodes^(n + 1); signs = Table[(-1)^j, {j, 0, n + 1}];
   w = FullSimplify[weights[nodes]];
   h = FullSimplify[w.vals/(w.signs)];
   p = Expand[x^(n + 1) - 2^-n ChebyshevT[n + 1, x]];
   check["equioscillation-" <> ToString[n],
     h == (-1)^(n + 1) 2^-n && Exponent[p, x] <= n &&
     And @@ Table[FullSimplify[(x^(n + 1) - p /. x -> nodes[[i]])] ==
       signs[[i]] h, {i, Length[nodes]}] &&
     FullSimplify[bary[nodes, vals - signs h, w, x] - p] == 0],
   {n, 0, 5}];

 nodes = {-1, 0, 1}; w = weights[nodes]; vals = nodes^2;
 signs = {1, -1, 1}; h = w.vals/(w.signs);
 check["residual-sign-and-wrong-sign-witness",
   h == 1/2 && bary[nodes, vals - signs h, w, x] == 1/2 &&
   Together[bary[nodes, vals + signs h, w, x] - (2 x^2 - 1/2)] == 0];
 vals = 2 + 3 nodes;
 check["zero-amplitude-is-exact-fit-not-perturbation",
   w.vals == 0 && Together[bary[nodes, vals, w, x] - (2 + 3 x)] == 0];

 oldNodes = {-1, -1/4, 1}; signs = {1, -1, 1};
 w = weights[oldNodes]; oldH = w.(oldNodes^2)/(w.signs);
 oldP = bary[oldNodes, oldNodes^2 - signs oldH, w, x];
 newNodes = {-1, 0, 1}; w = weights[newNodes];
 newH = w.(newNodes^2)/(w.signs);
 newP = bary[newNodes, newNodes^2 - signs newH, w, x];
 check["reference-update-level-and-upper-error",
   oldH == 15/32 && oldP == 17/32 && newH == 1/2 && newP == 1/2 &&
   ((x^2 - oldP) /. x -> newNodes) == {15/32, -17/32, 15/32} &&
   SolveValues[D[x^2 - oldP, x] == 0, x] == {0} &&
   Abs[newH] == Abs[w].Abs[(x^2 - oldP) /. x -> newNodes]/Total[Abs[w]] &&
   Abs[newH] >= Min[Abs[(x^2 - oldP) /. x -> newNodes]] >= Abs[oldH]];

 nodes = {-3, -2, 1/2, 3, 5}; w = weights[nodes]; cap = 2;
 logs = Table[-Total[Log[Abs[(nodes[[i]] - Delete[nodes, i])/cap]]],
   {i, Length[nodes]}];
 scaled = Table[(-1)^(Length[nodes] - i) Exp[logs[[i]] - Max[logs]],
   {i, Length[nodes]}];
 check["capacity-and-normalized-log-weights",
   FullSimplify[scaled - w/Max[Abs[w]]] == ConstantArray[0, Length[nodes]] &&
   Table[1/(Times @@ ((nodes[[i]] - Delete[nodes, i])/cap)),
     {i, Length[nodes]}] == cap^(Length[nodes] - 1) w];
 vals = {2, 1, -3, 4, 0};
 check["common-weight-scale-invariance",
   Together[bary[nodes, vals, w, x] - bary[nodes, vals, -7 w/13, x]] == 0];

 nearNodes = {-1, 1/2, 1/2 + 2^-60, 1};
 check["distinct-exact-references-coalesce-in-binary64",
   Length[DeleteDuplicates[nearNodes]] == 4 &&
   Length[DeleteDuplicates[N[nearNodes, MachinePrecision]]] == 3];
 nodes = {-1, 0, 10^-400, 2 10^-400, 1}; w = weights[nodes];
 ratio = Min[Abs[w]]/Max[Abs[w]];
 check["log-scale-cannot-prevent-relative-underflow", 0 < ratio < 2^-1074];
 nodes = {-1, 0, 10^-40, 1}; w = weights[nodes];
 ratio = Total[Abs[w/(1/2 - nodes)]]/Abs[Total[w/(1/2 - nodes)]];
 check["coalescence-amplifies-evaluation-conditioning", ratio > 10^39];

 (* Conversion cross-check: DCT-I and DCT-II against independent Laurent
    extraction from low-degree monomial inputs; no high-degree conversion. *)
 Do[
   p = Switch[variant, 1, x^n,
     2, Expand[ChebyshevT[n, x]],
     3, Sum[(-1)^k x^k/(k + 2), {k, 0, n}]];
   expected = laurentCoefficients[p, n];
   coeffs = dct1[p, n]; transformed = dct2[p, n];
   check["chebyshev-conversion-" <> ToString[n] <> "-" <> ToString[variant],
     FullSimplify[coeffs - expected] == ConstantArray[0, n + 1] &&
     FullSimplify[transformed - expected] == ConstantArray[0, n + 1] &&
     Expand[Sum[coeffs[[k + 1]] ChebyshevT[k, x], {k, 0, n}] - p] == 0],
   {n, 0, 6}, {variant, 1, 3}];

 nodes = {-1, 0, 1}; w = weights[nodes]; eps = 1/1000000;
 perturbed = bary[nodes, {1/2, 1/2, 1/2 + eps}, w, x];
 coeffs = dct1[perturbed, 1]; converted = coeffs[[1]] + coeffs[[2]] x;
 check["ordinates-leak-degree-and-conversion-changes-polynomial",
   Exponent[perturbed, x] == 2 &&
   Together[perturbed - (1/2 + eps (x^2 + x)/2)] == 0 &&
   Together[converted - perturbed - eps (1 - x^2)/2] == 0 &&
   (converted - perturbed /. x -> 0) == eps/2];
 weightPerturbation = w {1, 1, 1 + eps};
 vals = nodes^2; signs = {1, -1, 1};
 h = weightPerturbation.vals/(weightPerturbation.signs);
 rationalBary = bary[nodes, vals - signs h, weightPerturbation, x];
 check["perturbed-weights-represent-rational-not-polynomial",
   Exponent[Denominator[Together[rationalBary]], x] == 2 &&
   Not[PolynomialQ[rationalBary, x]] &&
   Together[weightPerturbation.(vals - signs h)] == 0];

 (* Odd reduction and weighted objective: x in [a,1], y=x^2, a=1/2.
    Absolute reciprocal optimum cx uses c=1/a=2; residual optimum c=8/5;
    the unweighted reduced target 1/y has best constant c=5/2. *)
 check["odd-reduction-exact-error-identity",
   FullSimplify[1/Sqrt[y] - Sqrt[y] (2 + 3 y) -
     Sqrt[y] (1/y - (2 + 3 y)), Assumptions -> y > 0] == 0];
 check["odd-reduction-three-distinct-objectives",
   (1/x - 2 x /. x -> {1/2, 1}) == {1, -1} &&
   (1/x - 5 x/2 /. x -> {1/2, 1}) == {3/4, -3/2} &&
   (1 - 8 x^2/5 /. x -> {1/2, 1}) == {3/5, -3/5} &&
   (1/y - 5/2 /. y -> {1/4, 1}) == {3/2, -3/2} &&
   FullSimplify[D[1/x - 2 x, x] < 0, Assumptions -> x > 0] &&
   FullSimplify[D[1/x - 5 x/2, x] < 0, Assumptions -> x > 0]];
 check["odd-space-is-not-haar-on-symmetric-disconnected-domain",
   SolveValues[x (x^2 - 9/16) == 0 && (1/2 <= Abs[x] <= 1), x, Reals]
      == {-3/4, 3/4}];
 nodes = {1/4, 1}; w = weights[nodes]; vals = 1/nodes;
 signs = {1, -1};
 h = FullSimplify[w.vals/Total[w signs/Sqrt[nodes]]];
 check["weighted-leveling-formula",
   h == 1 && FullSimplify[vals - signs h/Sqrt[nodes]] == {2, 2}];

 numericNotes = <|"coalescingReferenceExample" -> "{-1,1/2,1/2+2^-60,1}",
   "relativeWeightUnderflowExample" -> "{-1,0,10^-400,2*10^-400,1}",
   "coalescenceConditionExample" -> "{-1,0,10^-40,1}, evaluation at 1/2",
   "checksAre" -> "exact arithmetic except the explicit binary64 collision observation",
   "doesNotEstablish" -> "all-degree convergence, floating-point accuracy, certified extrema, performance or adoption"|>;
 <|"version" -> $Version, "systemID" -> $SystemID,
   "date" -> DateString[Now, "ISODateTime"],
   "checkCount" -> Length[checks], "passedCount" -> Count[checks[[All, "passed"]], True],
   "allPassed" -> And @@ checks[[All, "passed"]],
   "checks" -> checks, "fixtures" -> fixtures, "notes" -> numericNotes|>
]
