(* Independent references for the build-tree Hamiltonian comparison.
   No production source is evaluated and no timing claim is made. *)
TimeConstrained[MemoryConstrained[Module[
  {kapteyn, factorial, degree, h, inputs, checks, coefficients, matrices},
  kapteyn[u_, d_] := Log[2] - d ArcCosh[d/u] + Sqrt[d^2-u^2]
    - Log[1-Exp[-ArcCosh[d/u]]];
  factorial[u_, d_] := Log[4] + d Log[u/2] - LogGamma[d+1];
  degree[bound_, u_] := First[Select[Range[Floor[u]+1, 400],
    N[bound[u, #], 80] < Log[10^-6] &]] - 1;
  h = N[{{1/4, (1-2 I)/4}, {(1+2 I)/4, -1/2}}, 80];
  inputs = {{1,9}, {64,90}, {128,161}, {1000-2^-40,1000},
            {2^-1074,32768}, {1/10,1}};
  coefficients = Table[N[Table[If[n == 0, 1, 2] (-I)^n BesselJ[n,t],
    {n,0,16}],40], {t, {0,-1,1,4,16,64}}];
  matrices = Table[N[MatrixExp[-I h t/2],40],{t,{-1,0,1,4}}];
  checks = {
    FullSimplify[D[z ArcCosh[z/u]-Sqrt[z^2-u^2],z] == ArcCosh[z/u],
      Assumptions -> z > u > 0],
    FullSimplify[D[ArcTanh[v]-v,v] == v^2/(1-v^2)],
    FullSimplify[D[v^67/(67(1-v^2))-(ArcTanh[v]-v-
      Sum[v^(2k+1)/(2k+1),{k,1,32}]),v] == 2v^68/(67(1-v^2)^2)],
    (v^67/(67(1-v^2)) /. v -> 1/4) < 2^-139,
    FullSimplify[1-Exp[-ArcTanh[v]] == 2v/(1+v+Sqrt[1-v^2]),
      Assumptions -> 0 < v < 1],
    And@@Table[FullSimplify[BesselJ[n,-t] == (-1)^n BesselJ[n,t]],{n,0,16}],
    Max[Abs[Flatten[MatrixExp[-I h/2].MatrixExp[I h/2]-IdentityMatrix[2]]]] < 10^-70,
    Abs[Det[h]] > 0 && Abs[Tr[h]] > 0
  };
  <|"version" -> $Version, "all_checks" -> And@@checks,
    "checks" -> checks, "coefficient_times" -> {0,-1,1,4,16,64},
    "coefficients" -> coefficients, "tail_inputs" -> inputs,
    "tail_log_references" -> (N[kapteyn[#[[1]],#[[2]]],45]& /@ inputs),
    "degree_times" -> {1,4,16,64,128},
    "kapteyn_degrees" -> (degree[kapteyn,#]& /@ {1,4,16,64,128}),
    "factorial_degrees" -> (degree[factorial,#]& /@ {1,4,16,64,128}),
    "matrix_times" -> {-1,0,1,4}, "matrix_references" -> matrices,
    "scope" -> "High precision references and exact identities; no rounded coefficient certificate or native execution claim"|>
],1024^3],60]
