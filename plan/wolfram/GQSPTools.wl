(* ::Package:: *)

(*****************************************************************************
   GQSPTools.
   A package for QSP and GQSP angle decomposition and related utilities.
   
   1) Convert a standard polynomial P(x) to a Laurent polynomial in w, 
      via x -> (w + 1/w)/2.
   2) Compute the symbolic conjugate of a Laurent polynomial, i.e. 
      OverBar[F(1/OverBar[w])], expressed back in terms of w.
   3) Hybrid symbolic/numeric "completion" step for GQSP:
      Compute G(w) so that 1 - F(w)\[CenterDot]conjF(1/w) = G(w)\[CenterDot]conjG(1/w),
      ensuring zeros of G lie inside the unit circle.
   4) Decomposition/Carving to obtain QSP/GQSP angles from polynomials F, G.
   5) Test routines to verify basic functionality.
   
   Author: Erich Essmann
   Date:   31 January 2025, Updated: 3 February 2025
   License: Proprietary
*****************************************************************************)

BeginPackage["GQSPTools`"];

(* Public function usage messages *)
polyToLaurent::usage = 
"polyToLaurent[poly, x, w] replaces x in poly with (w + 1/w)/2, expands the result, and collects powers of w.";
laurentConjugate::usage =
"laurentConjugate[fPoly, w] returns the conjugate of fPoly(1/w), re-expressed in terms of w.";
completeLaurentPolynomialWithRootChoice::usage =
"completeLaurentPolynomialWithRootChoice[polyF, w, Options] computes G(w) such that 1 - F(w) conjF(1/w) = G(w) conjG(1/w) while placing zeros of G inside |w| < 1. Options include \"SolveSymbolically\", \"Tolerance\", and \"CheckOnUnitCircle\".";
gqspAngleDecomposition::usage =
"gqspAngleDecomposition[F, G, dmin, dmax, w, tol] implements the GQSP angle decomposition (carving method) with improved exponent alignment and base-case checks. It returns an association with keys \"dMin\", \"Theta\", \"Phi\", and \"Lambda\".";
GQSPToolsTest::usage =
"GQSPToolsTest[] runs a suite of tests for the GQSPTools package and prints example outputs.";

(* Default Options for completionLaurentPolynomialWithRootChoice *)
ClearAll[completeLaurentPolynomialWithRootChoice];
Options[completeLaurentPolynomialWithRootChoice] = {
   "SolveSymbolically" -> True,
   "Tolerance" -> 10^-12,
   "CheckOnUnitCircle" -> 1
};

Begin["`Private`"];

(******************************************************************************
  Helper Utilities
******************************************************************************)

(* trimSmall: Removes small numerical noise and expands the expression. *)
ClearAll[trimSmall];
trimSmall[expr_, tol_: 1.*^-12] := Chop[expr, tol] // Expand;

(* exponentRange: Returns {minExponent, maxExponent} of w in an expression. *)
ClearAll[exponentRange];
exponentRange[expr_, w_Symbol] := Module[{terms, powers},
  terms = List @@ Expand[expr];
  If[Head[terms] =!= List, terms = {terms}];
  powers = Exponent[#, w] & /@ terms;
  If[powers === {}, Return[{Infinity, -Infinity}]];
  {Min[powers], Max[powers]}
];

(* leadingTerm: Returns {maxExponent, correspondingTerm} for the leading term in w. 
   If expr is zero, returns {-Infinity, 0}. *)
ClearAll[leadingTerm];
leadingTerm[expr_, w_Symbol] := Module[{terms, exps},
  If[expr === 0, Return[{-Infinity, 0}]];
  terms = List @@ Expand[expr];
  If[Head[terms] =!= List, terms = {terms}];
  exps = Table[{Exponent[t, w], t}, {t, terms}];
  If[exps === {}, Return[{-Infinity, 0}]];
  (* Sort by exponent descending, take the top one *)
  SortBy[exps, First][[-1]]
];

(******************************************************************************
  Convert to/from Laurent polynomials
******************************************************************************)

(*---------------------------------------------------------------------
  polyToLaurent: Convert polynomial in x to Laurent polynomial in w.
---------------------------------------------------------------------*)
ClearAll[polyToLaurent];
polyToLaurent[poly_, x_Symbol, w_Symbol: w] := Module[{temp},
  temp = Expand[poly /. x -> (w + 1/w)/2];
  Collect[temp, w]
];

(*---------------------------------------------------------------------
  laurentConjugate: Compute the conjugate of F(1/w), expressed in w.
---------------------------------------------------------------------*)
ClearAll[laurentConjugate];
laurentConjugate[fPoly_, w_Symbol: w] := Module[{tmp},
  tmp = fPoly /. w -> 1/w;
  tmp = Conjugate[tmp] /. Conjugate[w] -> w;
  Collect[tmp, w]
];

(******************************************************************************
  Completion Step for GQSP
******************************************************************************)

ClearAll[completeLaurentPolynomialWithRootChoice];
completeLaurentPolynomialWithRootChoice[polyF_, w_Symbol, OptionsPattern[]] := 
 Module[{hPoly, conjF, expandedH, minPow, shiftPow, hShift, sol, symbolic, tol, wCheck,
         gRaw, gScaled, cScale},
  
  symbolic = OptionValue["SolveSymbolically"];
  tol      = OptionValue["Tolerance"];
  wCheck   = OptionValue["CheckOnUnitCircle"];
  
  (* Compute H(w) = 1 - F(w)*conjF(1/w) *)
  conjF = laurentConjugate[polyF, w];
  hPoly = Expand[1 - polyF*conjF];
  If[hPoly === 0,
    Message[completeLaurentPolynomialWithRootChoice::zeroh,
      "H(w) is identically 0; no valid factorization exists."];
    Return[0];
  ];
  
  (* Multiply out negative powers to obtain a standard polynomial in w. *)
  expandedH = Expand[hPoly];
  minPow = exponentRange[expandedH, w][[1]];
  shiftPow = If[minPow < 0, -minPow, 0];
  hShift = Expand[expandedH * w^shiftPow];
  
  (* Solve for roots: try symbolic solution first, then fall back to NSolve. *)
  sol = {};
  If[symbolic,
    Quiet[ sol = Solve[hShift == 0, w, Complexes] ];
  ];
  If[sol === {} || Head[sol] === Solve,
    sol = NSolve[hShift == 0, w, WorkingPrecision -> 50];
  ];
  If[sol === {} || Head[sol] === NSolve,
    Message[completeLaurentPolynomialWithRootChoice::nsolvefail,
      "Could not solve for roots of H(w); the polynomial might be too complicated."];
    Return[$Failed];
  ];
  
  sol = w /. sol;  (* Extract the list of roots *)
  
  (* Build G by reflecting roots outside the unit circle inside. *)
  gRaw = 1;
  Do[
   Module[{alpha = sol[[j]]},
    If[Abs[alpha] < 1 + tol,
      (* Root is inside or near the unit circle -> keep it *)
      gRaw *= (w - alpha),
      (* Reflect root outside: use (w - (1/Conjugate[alpha])). *)
      gRaw *= (w - (1/Conjugate[alpha]))
    ]
   ],
   {j, 1, Length[sol]}
  ];
  gRaw = Expand[gRaw];
  
  (* Scale G so that G(w)*conjG(1/w) matches H(w) at w = wCheck *)
  cScale = Sqrt[
    (hPoly /. w -> wCheck) / ((Conjugate[gRaw]*gRaw) /. w -> wCheck)
  ];
  gScaled = Expand[cScale * gRaw];
  
  Return[gScaled];
];

(******************************************************************************
  Carving/Decomposition Step 
******************************************************************************)

(*---------------------------------------------------------------------
  The single-step carve: we factor out one SU(2) rotation block, 
  returning (theta, phi, fNew, gNew).

  - We handle exponent alignment so that |expF - expG| <= 1.
  - If there's a large gap, we peel off extra exponents one by one 
    using "theta=0" or "theta=Pi" (standard fallback).
  - We also do a base-case check if polynomials are deg <= 1.
---------------------------------------------------------------------*)

ClearAll[carvingStep];
carvingStep[fPoly_, gPoly_, w_, tol_] :=
  Module[{expF, termF, expG, termG, cF, cG, magF, magG,
          th, ph, phase, c, s, fNew, gNew,
          done = False, ftemp = fPoly, gtemp = gPoly,
          eF, eG, partialAngles = {}},

   (**********************************************)
   (* 1) Possibly handle "small-degree" base case *)
   (**********************************************)
   Module[{rangeF, rangeG, degF, degG},
    rangeF = exponentRange[ftemp, w];
    rangeG = exponentRange[gtemp, w];
    degF = rangeF[[2]] - rangeF[[1]];
    degG = rangeG[[2]] - rangeG[[1]];
    If[degF <= 1 && degG <= 1,
      (* Solve direct 0- or 1-degree case *)
      {th, ph, fNew, gNew} = carveBaseCase[ftemp, gtemp, w, tol];
      Return[{th, ph, fNew, gNew}];
    ];
   ];

   (****************************************************)
   (* 2) Align exponents if |expF - expG| > 1 by peeling 
         off small rotation blocks. 
         We do repeated "theta=0" or "theta=Pi" until 
         exponents differ by at most 1.
   ****************************************************)
   While[True,
    {eF, termF} = leadingTerm[ftemp, w];
    {eG, termG} = leadingTerm[gtemp, w];
    If[eF == -Infinity && eG == -Infinity,
      (* Both zero => trivial *)
      Return[{0, 0, 0, 0}];
    ];

    If[Abs[eF - eG] <= 1, Break[]];  (* done aligning exponents *)
    
    (* Otherwise peel off one exponent: 
       If eF > eG => carve with theta=0, phi=Arg(cF)
       If eG > eF => carve with theta=Pi, phi=-Arg(cG).
       This is standard fallback logic for QSP. 
    *)
    cF = N[trimSmall[termF/w^eF, tol]];
    cG = N[trimSmall[termG/w^eG, tol]];
    If[Abs[eF] > Abs[eG],
      (* eF > eG => set th=0, ph=Arg(cF) *)
      th = 0;  ph = Arg[cF],
      (* eG > eF => set th=Pi, ph=-Arg(cG) *)
      th = Pi; ph = -Arg[cG];
    ];
    (* reduce one block *)
    {ftemp, gtemp} = gqspReduceLaurent[ftemp, gtemp, th, ph, w];
    (* we do NOT return these angles from this sub-step 
       (some users do store them, but they're "exponent alignment" steps). 
       We'll just keep going until aligned. 
       If you DO want to keep them, you can store them in partialAngles. 
    *)
   ]; (* end While exponent alignment *)

   (*************************************)
   (* 3) Now the exponents differ by 0 or 1. 
         Carve out the actual block via standard formula.
   *************************************)
   {expF, termF} = leadingTerm[ftemp, w];
   {expG, termG} = leadingTerm[gtemp, w];
   If[expF == -Infinity && expG == -Infinity,
     (* trivial *)
     Return[{0, 0, 0, 0}];
   ];
   cF = N[trimSmall[termF/w^expF, tol]];
   cG = N[trimSmall[termG/w^expG, tol]];
   magF = Abs[cF]; magG = Abs[cG];

   Which[
     expF > expG,
       (* difference is exactly 1 => standard fallback *)
       th = 0; 
       ph = Arg[cF],
     expF < expG,
       (* difference is -1 => standard fallback *)
       th = Pi;
       ph = -Arg[cG],
     True,
       (* expF == expG => normal formula *)
       th = ArcTan[magG, magF];
       ph = Arg[cF] - Arg[cG]
   ];

   (* 4) Do the final single-block carve step. *)
   {fNew, gNew} = gqspReduceLaurent[ftemp, gtemp, th, ph, w];
   Return[{th, ph, fNew, gNew}]
];

(* A small helper for 0-1 degree leftover polynomials. *)
ClearAll[carveBaseCase];
carveBaseCase[fPoly_, gPoly_, w_, tol_] := 
 Module[{expF, termF, expG, termG, cF, cG, degF, degG, th, ph, fNew, gNew},
   {expF, termF} = leadingTerm[fPoly, w];
   {expG, termG} = leadingTerm[gPoly, w];
   If[expF == -Infinity && expG == -Infinity,
     (* all zero => trivial *)
     Return[{0, 0, 0, 0}];
   ];
   (* Leading coefficients: *)
   cF = N[trimSmall[termF/w^expF, tol]];
   cG = N[trimSmall[termG/w^expG, tol]];
   
   (* If both deg <= 1, we can solve a direct formula for (th, ph). 
      For example, if deg=0 => F, G are constants => we can store them in leftover? 
      Or if deg=1 => there's a known direct formula. 
      We'll do a very simple approach: 
   *)
   degF = exponentRange[fPoly, w][[2]] - exponentRange[fPoly, w][[1]];
   degG = exponentRange[gPoly, w][[2]] - exponentRange[gPoly, w][[1]];
   
   If[degF <= 0 && degG <= 0,
     (* everything is constant => incorporate into (theta=0, phi=Arg(...)) 
        We'll define th=0, ph=Arg(cF) for instance, or just 0,0 
        and treat that as leftover. 
     *)
     th = 0; 
     ph = Arg[cF];
     fNew = 0; 
     gNew = 0;
     Return[{th, ph, fNew, gNew}];
   ];
   If[degF <= 1 && degG <= 1,
     (* For the simplest approach, we do the same extraction as normal. 
        Actually let's do the standard final step: 
     *)
     (* We'll just do the same logic as if exponents match or differ by 1. *)
     Which[
       expF > expG, 
         th = 0; 
         ph = Arg[cF],
       expF < expG, 
         th = Pi; 
         ph = -Arg[cG],
       True,
         th = ArcTan[Abs[cG], Abs[cF]];
         ph = Arg[cF] - Arg[cG]
     ];
     {fNew, gNew} = gqspReduceLaurent[fPoly, gPoly, th, ph, w];
     Return[{th, ph, fNew, gNew}];
   ];
   
   (* fallback if something else is weird *)
   Return[{0, 0, fPoly, gPoly}];
];

(******************************************************************************
   The standard "reduce" step: single SU(2) rotation block + shift
******************************************************************************)

ClearAll[gqspReduceLaurent];
gqspReduceLaurent[fPoly_, gPoly_, theta_, phi_, w_Symbol: w] := 
 Module[{phase = Exp[-I phi], c = Cos[theta], s = Sin[theta]},
   {
    Expand[(phase*c*fPoly + s*gPoly)*w^-1],
    Expand[(phase*s*fPoly - c*gPoly)*w^-1]
   }
 ];

(******************************************************************************
   5) gqspAngleDecomposition: The main carving driver
   - Repeatedly calls carvingStep until polynomials vanish 
     or we've done enough steps.
   - Collects angles in arrays.
   - Then does leftover factor check.
******************************************************************************)

ClearAll[gqspAngleDecomposition];
gqspAngleDecomposition[fInit_, gInit_, dmin_, dmax_, w_Symbol, 
                       tol_: 1.*^-10] := Module[
  {
    fPoly = fInit, gPoly = gInit,
    Nsteps = dmax - dmin, 
    i, 
    thetaList, phiList, lambda = 0,
    leftoverF, leftoverG
  },

  (* Validate input: dmax >= dmin? *)
  If[dmax < dmin,
    Message[gqspAngleDecomposition::dmaxerr, dmax, dmin];
    Return[$Failed];
  ];

  thetaList = Table[0., {Nsteps + 1}];
  phiList   = Table[0., {Nsteps + 1}];

  (* Carve from degree dmax down to dmin in steps. 
     We'll do Nsteps steps in reverse order: i = Nsteps ... 1. 
     However, you can also do i=1..Nsteps; the direction is a matter of style. 
  *)
  Do[
    (* Carve off 1 block *)
    Module[{th, ph, fN, gN},
      {th, ph, fN, gN} = carvingStep[fPoly, gPoly, w, tol];
      thetaList[[i+1]] = th;
      phiList[[i+1]]   = ph;
      fPoly = trimSmall[fN, tol];
      gPoly = trimSmall[gN, tol];
    ],
    {i, Nsteps, 1, -1}
  ];

  (*************************************************)
  (* 6) Final leftover factor: 
        if there's still a constant or near-constant 
        factor, incorporate it into (thetaList[[1]], 
        phiList[[1]], or lambda).
  *************************************************)
  Module[{expF2, termF2, expG2, termG2, cF2, cG2, magF, magG},
    {expF2, termF2} = leadingTerm[fPoly, w];
    {expG2, termG2} = leadingTerm[gPoly, w];
    If[expF2 == -Infinity && expG2 == -Infinity,
      (* nothing left => done *)
      Null,
      (* otherwise some constant leftover or small deg leftover *)
      cF2 = 0; cG2 = 0; magF = 0; magG = 0;
      If[expF2 > -Infinity,
        cF2 = N[trimSmall[termF2/w^expF2, tol]];
        magF = Abs[cF2];
      ];
      If[expG2 > -Infinity,
        cG2 = N[trimSmall[termG2/w^expG2, tol]];
        magG = Abs[cG2];
      ];
      If[magF > tol || magG > tol,
        (* We can interpret leftover as another SU(2) rotation. *)
        thetaList[[1]] = ArcTan[magG, magF];
        lambda = Arg[cG2];
        phiList[[1]] = Arg[cF2] - lambda;
      ];
    ];
  ];

  <|
    "dMin"   -> dmin,
    "Theta"  -> thetaList,
    "Phi"    -> phiList,
    "Lambda" -> lambda
  |>
];

(******************************************************************************
  Test routine
******************************************************************************)

ClearAll[GQSPToolsTest];
GQSPToolsTest[] := Module[{poly, laurPoly, F, G, angles},
   Print["--- Testing polyToLaurent ---"];
   poly = x^2 + 2*x + 1;
   laurPoly = polyToLaurent[poly, x, w];
   Print["Input polynomial: ", poly];
   Print["Laurent polynomial: ", laurPoly];
   
   Print["\n--- Testing laurentConjugate ---"];
   Print["Conjugate of Laurent polynomial: ", laurentConjugate[laurPoly, w]];
   
   Print["\n--- Testing completeLaurentPolynomialWithRootChoice ---"];
   (* For a clearer numerical test, let F(x) = x^2 + x + 1. *)
   F = polyToLaurent[x^2 + x + 1, x, w];
   Print["Using F(w) = ", F];
   G = completeLaurentPolynomialWithRootChoice[F, w];
   Print["Computed G(w) = ", G];
   
   Print["\n--- Testing gqspAngleDecomposition (Carving) ---"];
   (* Use a simple degree range; here dmin=0, dmax=3. *)
   angles = gqspAngleDecomposition[F, G, 0, 3, w];
   Print["Decomposition angles: "];
   Print[angles];
   
   Return[angles];
];

(*****************************************************************************
   End of Private Context
*****************************************************************************)
End[];

(*****************************************************************************
   End of GQSPTools` package
*****************************************************************************)
EndPackage[];