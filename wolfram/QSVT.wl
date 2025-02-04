(* ::Package:: *)

(****************************************************************************
   GQSVT Package using QuestLink

   This package builds a QuESTlink Circuit implementing the
   (generalised) quantum singular value transformation (GQSVT)
   from a block-encoded matrix and QSP (or GQSP) angles.

   Inputs:
    - blockEncoding: {U, PiL, PiR, alpha} from the CreateBlockEncoding[A] function.
      U must be a 2^m x 2^m unitary acting on the "data" register, where m is an integer.
      CreateBlockEncoding will pad the input matrix as needed to ensure this.
    - qspAngles: A list of angles in the form
         {{\[Theta]\:2080, \[CurlyPhi]\:2080}, {\[Theta]\:2081, \[CurlyPhi]\:2081}, \[Ellipsis], {\[Theta]_d, \[CurlyPhi]_d}}
      with an optional final lambda shift (for example, appended as {\[Lambda]}).

   The circuit uses one ancilla qubit (index 0) plus m qubits for U.
   The qubitized operator is Q = R U, where R is a reflection operator based on PiL.
   U is controlled by the ancilla qubit.

   The final circuit has the structure:

      --- [ R(\[Theta]\:2080, \[CurlyPhi]\:2080 + \[Lambda]) on ancilla ] ---
      For i = 2,\[Ellipsis], d+1:
           -- controlled-reflection gate (applied when ancilla is in |0>) --
           -- controlled-U gate (applied when ancilla is in |0>) --
           -- controlled-reflection gate (applied when ancilla is in |0>) --
           -- controlled-U^dagger gate (applied when ancilla is in |0>) --
           -- [ R(\[Theta]_i, \[CurlyPhi]_i) on ancilla ] ---

   The resulting Circuit[...] object can be applied via ApplyCircuit[].

   Author: Erich Essmann
   Date:   February 2025
****************************************************************************)

BeginPackage["GQSVT`", {"QuEST`"}];

MakeGQSVTCircuit::usage = 
"MakeGQSVTCircuit[A, qspAngles] builds a QuESTlink Circuit implementing (G)QSVT on an ancilla qubit plus the (Hermitianised) block-encoded data qubits.

  - A is the input matrix (square or rectangular). We check if A is Hermitian within a tolerance; if not, we Hermitianise it.
  - qspAngles is a list {{\[Theta]0, \[CurlyPhi]0}, {\[Theta]1, \[CurlyPhi]1}, \[Ellipsis]} with optionally a trailing {lambda}.
  The returned Circuit[...] can be passed to ApplyCircuit[]. 
  Optional arguments:
    \"HermiticityTolerance\" -> 1.e-12,
    \"ShowDiagnostics\" -> True/False.";

CreateBlockEncoding::usage =
"CreateBlockEncoding[A] constructs a block encoding {U, PiL, PiR, alpha} of matrix A,
 padded to a power-of-two dimension. U is 2^m x 2^m. PiL, PiR are projectors, alpha is the spectral norm.";

HermitianiseBlockEncoding::usage =
"HermitianiseBlockEncoding[{U, PiL, PiR, alpha}] returns {U_h, Pi_h, alpha}, where 
 U_h = [[0, U],[U^dagger, 0]], Pi_h = diag(PiL, PiR), implementing the Hermitianisation of A's block-encoding.";
 
 (* --------------------------------------------------------------------- *)
ClearAll[ControlledBlockEncodingGate];
Options[ControlledBlockEncodingGate] = {
  "ControlOnKet0" -> True
};

ClearAll[QSVTReflectionMatrix];
Options[QSVTReflectionMatrix] = {
  "ApplyGlobalMinus" -> True,  (* some references prefer a global - sign *)
  "ControlOnKet0" -> True
};

ClearAll[MakeGQSVTCircuit];
Options[MakeGQSVTCircuit] = {
  "HermiticityTolerance" -> 1.*^-12,
  "ShowDiagnostics" -> True,
  "ApplyGlobalMinusInReflection" -> True
};

Begin["`Private`"];


(* --------------------------------------------------------------------------
   1) Check if A is Hermitian within a given tolerance 
      E.g. Norm[A - A^\dagger, 2] < tol
-------------------------------------------------------------------------- *)
ClearAll[isHermitianWithinTolerance];
isHermitianWithinTolerance[A_, tol_:1.*^-12] := Module[{testVal},
   testVal = Norm[A - ConjugateTranspose[A], 2];
   Return[testVal < tol]
];


(* --------------------------------------------------------------------------
   2) CreateBlockEncoding[A]
      Re-using your earlier code, possibly tweaked for small clarifications.
      Returns {U, PiL, PiR, alpha}.
-------------------------------------------------------------------------- *)
ClearAll[CreateBlockEncoding];
CreateBlockEncoding[A_] := Module[
  {
    m, n, dimM, paddedA, alpha, aprime,
    dimA,
    PiL, PiR, matB, matC, eigsB, vecsB, eigsC, vecsC,
    sqrtB, sqrtC, u
  },
  {m, n} = Dimensions[A];

  (* Possibly pad A to be square if rectangular, then to next power-of-2 dimension. 
     If m != n, we do a simple extension by zeros. (Customize if you like.)
  *)
(*  dimA = Max[m,n];
  If[m != n,
    If[m > n,
      aprime = ArrayFlatten[{{A, ConstantArray[0,{m,m-n}]}}],
      aprime = ArrayFlatten[{{A},{ConstantArray[0,{n-m,n}]}}]
    ],
    aprime = A
  ];*)
(*  dimM = 2^(Ceiling[Log2[dimA]]);
  paddedA = PadRight[aprime, {dimM,dimM}];*)
  dimM = m + n;

  (* alpha = spectral norm (largest sv). Subnormalise. *)
  alpha = Max[SingularValueList[A]];
  If[alpha < 1.*^-14,
    alpha = 1.*^-14;  (* to avoid zero alpha for all-zero A *)
  ];
  aprime = A / alpha;

  (* Construct PiL, PiR as isometries of size M x m or M x n, 
     but here we store them as M x M with Identity in top-left block. 
     We can handle smaller or bigger dimensions as you see fit.
  *)
  If[ dimM-m == 0,
   PiL = IdentityMatrix[m],
   PiL = ArrayFlatten[{{IdentityMatrix[m]},{ConstantArray[0,{dimM-m,m}]}}]
  ];
  If[ dimM-n == 0,
   PiR = IdentityMatrix[n],
   PiR = ArrayFlatten[{{IdentityMatrix[n]},{ConstantArray[0,{dimM-n,n}]}}]
  ];

  (* B = I - aprime^\dagger aprime
     C = I - aprime aprime^\dagger
     Then sqrtB, sqrtC for the block-encoding formula.
  *)
  matB = IdentityMatrix[m] - (aprime . ConjugateTranspose[aprime]);
  matC = IdentityMatrix[n] - (ConjugateTranspose[aprime] . aprime);

  {eigsB, vecsB} = Eigensystem[matB];
  {eigsC, vecsC} = Eigensystem[matC];

  sqrtB = Transpose[vecsB] . DiagonalMatrix[Sqrt /@ eigsB] . Inverse[Transpose[vecsB]];
  sqrtC = Transpose[vecsC] . DiagonalMatrix[Sqrt /@ eigsC] . Inverse[Transpose[vecsC]];

  (* Full block-encoding matrix U (2^m x 2^m) *)
  u = ArrayFlatten[{
    { aprime,        sqrtB },
    { sqrtC,  -ConjugateTranspose[aprime] }
  }];

  Return[{u, PiL, PiR, alpha}]
];


(* --------------------------------------------------------------------------
   3) HermitianiseBlockEncoding[{U, PiL, PiR, alpha}]
      If A is non-Hermitian, we build a bigger block-encoding for:
         \bar A = [[0, A],[A^\dagger, 0]]
      => \bar U = [[0, U],[U^\dagger, 0]]
         \bar Pi = blockdiag(PiL, PiR)
      dimension doubles 
-------------------------------------------------------------------------- *)
ClearAll[HermitianiseBlockEncoding];
HermitianiseBlockEncoding[blockEnc_List] := Module[
  {u, PiL, PiR, alpha, mDim, Ubar, PiBar, lDim, rDim},
  {u, PiL, PiR, alpha} = blockEnc;

  mDim = Max[Dimensions[u]]; (* U is MxM *)
  (* Construct the Hermitianised operator: 
       \bar U = (|0><0| \otimes U) + (|1><1| \otimes U^\dagger) times X on the extra qubit 
     or simpler approach: 
       \bar U = [[0, U],[U^\dagger, 0]] 
     but must embed in dimension 2M x 2M.
  *)
  {aDim, lDim} = Dimensions[PiL];
  {aDim, rDim} = Dimensions[PiR];
  Ubar = ArrayFlatten[{
    { ConstantArray[0,{mDim,mDim}],       u             },
    { ConjugateTranspose[u], ConstantArray[0,{mDim,mDim}]}
  }];

  (* PiBar = diag(PiL, PiR) in block form => dimension 2M x 2m ?? 
     Actually PiL, PiR are MxM. So we do block diagonal 
        PiBar = [[PiL, 0],[0, PiR]]
  *)
  PiBar = ArrayFlatten[{
    {PiL, ConstantArray[0,{mDim,rDim}]},
    {ConstantArray[0,{mDim, lDim}], PiR}
  }];

  Return[{Ubar, PiBar, alpha}];
];


(* --------------------------------------------------------------------------
   4) singleQubitRGate[theta, phi]:
      Return a QuESTlink U[...] gate for 
         R(\[Theta], \[CurlyPhi]) = [[ cos(\[Theta]),  e^{i\[CurlyPhi]} sin(\[Theta])],
                    [ e^{-i\[CurlyPhi]} sin(\[Theta]),  -cos(\[Theta]) ]]
-------------------------------------------------------------------------- *)
ClearAll[singleQubitRGate];
singleQubitRGate[theta_, phi_] := Module[{c, s, eiphi, mat},
  c = Cos[theta];
  s = Sin[theta];
  eiphi = Exp[I phi];
  mat = {
    { c,       eiphi s },
    { Conjugate[eiphi] s,  -c}
  };
  U[mat]
];


(* --------------------------------------------------------------------------
   5) QSVTReflectionMatrix[Pi, ancQ, negControl->True/False]
      Build reflection operator  R = I - 2 Pi Pi^\dagger  (possibly with global minus).
      We typically anti-control on ancQ=|0> => 'C[ancQ,"neg"]'.
-------------------------------------------------------------------------- *)


QSVTReflectionMatrix[piR_, ancQ_Integer, OptionsPattern[]] := Module[
  {applyMinus, controlKet0, piPi, dim, Rdata, ctrlSpec},
  applyMinus = OptionValue["ApplyGlobalMinus"];
  controlKet0 = OptionValue["ControlOnKet0"];

  dim = Dimensions[piR][[1]]; (* Pi is dim x something *)
  piPi = piR . ConjugateTranspose[piR];  (* PiPi^dag = PiPi *)

  (* reflection = +/- ( I - 2 PiPi ) *)
  Rdata = IdentityMatrix[dim] - 2 piPi;
  If[applyMinus, Rdata = - Rdata];

  ctrlSpec = If[controlKet0, C[ancQ, "neg"], C[ancQ]];
  Return[ ctrlSpec @ Matr[Rdata, Range[ancQ+1, ancQ + Log2[dim]]] ];
];


(* --------------------------------------------------------------------------
   6) ControlledBlockEncodingGate[uMat, ancQ, negControl->True/False]
      If we want to apply U if ancQ=|0>, we do 'C[ancQ,"neg"]@U[uMat,...]'.
-------------------------------------------------------------------------- *)
ControlledBlockEncodingGate[uMat_, ancQ_Integer, OptionsPattern[]] := Module[
  {controlKet0 = OptionValue["ControlOnKet0"], ctrlSpec, dim, m},
  dim = Dimensions[uMat][[1]];
  m = Log2[dim];
  ctrlSpec = If[controlKet0, C[ancQ, "neg"], C[ancQ]];

  Return[ ctrlSpec @ U[uMat, Range[ancQ+1, ancQ+m]] ];
];


(* --------------------------------------------------------------------------
   7) MakeGQSVTCircuit[A, qspAngles, opts...]
      Main user function:
         1) check hermiticity
         2) build block enc  {U, PiL, PiR, alpha}
         3) if not Hermitian => hermitianise => {U_h, Pi_h, alpha}
         4) build QSP circuit with reflection & controlled U steps
-------------------------------------------------------------------------- *)
MakeGQSVTCircuit[A_, qspAngles_, OptionsPattern[]] := Module[
  {
    isHerm, tol, showDiag, applyMinus,
    blockEnc, Umat, PiL, PiR, alpha,
    hermEnc, Uh, Pih, alphaH,
    isActuallyHerm, circuit = {},

    angles, lambda=0, numAngles,
    ancQ=0, i,

    reflectionGate, controlledU, controlledUdag
  },

  tol = OptionValue["HermiticityTolerance"];
  showDiag = OptionValue["ShowDiagnostics"];
  applyMinus = OptionValue["ApplyGlobalMinusInReflection"];

  (*** 1) Check if A is Hermitian ***)
  isHerm = isHermitianWithinTolerance[A, tol];
  If[showDiag,
    Print["MakeGQSVTCircuit:  matrix A isHerm = ", isHerm, 
          " (tolerance=", tol,")"];
  ];

  (*** 2) Build block encoding ***)
  blockEnc = CreateBlockEncoding[A];
  {Umat, PiL, PiR, alpha} = blockEnc;

  (*** 3) If not Hermitian, hermitianise ***)
  If[!isHerm,
    If[showDiag, Print["Applying Hermitianisation. Original dimension=", Dimensions[Umat]]];
    hermEnc = HermitianiseBlockEncoding[blockEnc];
    {Uh, Pih, alphaH} = hermEnc;
    ,
    (* else skip hermitianisation, just unify PiL=PiR for reflection if needed *)
    Uh = Umat;
    (* for hermitian, PiL=PiR, so just pick one or unify them *)
    Pih = PiL;  (* or PiR, they are the same if truly Hermitian *)
    alphaH = alpha;
  ];

  If[showDiag,
    Print["Hermitianised operator dimension = ", Dimensions[Uh]];
  ];

  (*** 4) parse QSP angles: if last is {lambda}, store it ***)
  angles = qspAngles;
  If[ ListQ[angles[[-1]]] && Length[angles[[-1]]]===1 && NumericQ[angles[[-1,1]]] ,
    lambda = angles[[-1,1]];
    angles = Most[angles];
  ];
  numAngles = Length[angles];
  If[numAngles<1,
    Message[MakeGQSVTCircuit::error, "Need at least one QSP angle {\[Theta],\[CurlyPhi]}."];
    Return[$Failed];
  ];

  (*** 5) Build reflection & controlled gates ***)
  reflectionGate = QSVTReflectionMatrix[
    Pih,
    ancQ,
    "ApplyGlobalMinus"->applyMinus, 
    "ControlOnKet0"->True
  ];
  controlledU = ControlledBlockEncodingGate[Uh, ancQ, "ControlOnKet0"->True];
  controlledUdag = ControlledBlockEncodingGate[ConjugateTranspose[Uh], ancQ, "ControlOnKet0"->True];

  (*** 6) Circuit structure: 
       R(\[Theta]0, \[CurlyPhi]0+\[Lambda]), 
       for i=2..(d+1):
         reflection -> controlledU -> reflection -> controlledUdag -> R(\[Theta]i, \[CurlyPhi]i)
  ***)
  AppendTo[circuit, singleQubitRGate[ angles[[1,1]], angles[[1,2]] + lambda ] -> {ancQ}];

  Do[
    AppendTo[circuit, reflectionGate];
    AppendTo[circuit, controlledU];
    AppendTo[circuit, reflectionGate];
    AppendTo[circuit, controlledUdag];
    AppendTo[circuit, singleQubitRGate[ angles[[i,1]], angles[[i,2]] ] -> {ancQ}];
    ,
    {i, 2, numAngles}
  ];

  Return[ Circuit[circuit] ];
];


End[];  (* `Private` *)

EndPackage[];
