(* Read-only mathematical review, 2026-11-19. No project tests or solves.
   Execute: Get[FileNameJoin[{preparedOutputDirectory,"approximation-checks.wl"}]]
   Fixture coefficients are exact rational representations of binary64 inputs.
   Exact finite identities are distinguished from numerical sampled experiments.
*)
ClearAll["ApproximationReview`*"];
Begin["ApproximationReview`"];
base = DirectoryName[$InputFileName];
Get[FileNameJoin[{base, "fixture-data.wl"}]];
exactChecks = <||>;
check[name_, expression_] := AssociateTo[exactChecks, name -> TrueQ[expression]];

monoCheb[n_Integer] := Sum[Binomial[n,j] If[n-2j == 0,1,2] ChebyshevT[n-2j,x]/2^n,{j,0,Floor[n/2]}];
check["monomial_to_chebyshev_0_through_64", And@@Table[Expand[monoCheb[n]-x^n]===0,{n,0,64}]];
check["affine_map", Together[(x-(a+b)/2)/((b-a)/2)-(2*x-a-b)/(b-a)]===0];
check["isolated_mapped_endpoints_and_peak", ((#-3/8)/(5/8)& /@ {-1/4,3/8,1}) === {-1,0,1}];
check["isolated_mapped_gap", ((#-3/8)/(5/8)& /@ {7/32,17/32}) === {-1/4,1/4}];
check["shifted_even_is_not_physical_even", Expand[(1-((x-3/8)/(5/8))^2)-(1-((-x-3/8)/(5/8))^2)] =!= 0];

geometric[m_Integer] := Expand[x Sum[(1-x^2)^k,{k,0,m}]];
check["geometric_inverse_residual", And@@Table[Expand[1-x geometric[m]-(1-x^2)^(m+1)]===0,{m,{3,7,15,31}}]];
check["geometric_inverse_odd", And@@Table[Expand[(geometric[m]/.x->-x)+geometric[m]]===0,{m,{3,7,15,31}}]];

tail[n_Integer,r_Integer] := Expand[Sum[Binomial[n,k] ((1+x)/2)^k ((1-x)/2)^(n-k),{k,r,n}]];
majorityIntegral[n_Integer] := Module[{m=(n-1)/2,v},v=Sum[(-1)^k Binomial[m,k] x^(2*k+1)/(2*k+1),{k,0,m}];Expand[v/(v/.x->1)]];
check["binomial_sign_equals_normalized_integral", And@@Table[Expand[2 tail[n,(n+1)/2]-1-majorityIntegral[n]]===0,{n,{7,15,31,63}}]];
check["binomial_sign_parity_and_endpoints", And@@Table[With[{p=majorityIntegral[n]},Expand[(p/.x->-x)+p]===0 && (p/.x->1)===1 && (p/.x->-1)===-1],{n,{7,15,31,63}}]];
check["central_filter_is_binomial_central_probability", And@@Table[With[{r=Ceiling[21*n/32]},Expand[1-tail[n,r]-(tail[n,r]/.x->-x)-Sum[Binomial[n,k] ((1+x)/2)^k ((1-x)/2)^(n-k),{k,n-r+1,r-1}]]===0],{n,{15,31,63}}]];
check["shifted_filter_is_binomial_interval_probability", And@@Table[With[{lo=Ceiling[19*n/32],hi=Ceiling[25*n/32]},Expand[tail[n,lo]-tail[n,hi]-Sum[Binomial[n,k] ((1+x)/2)^k ((1-x)/2)^(n-k),{k,lo,hi-1}]]===0],{n,{15,31,63}}]];

(* Independent coefficient recovery by Laurent substitution, not the generator's
   monomial-to-Chebyshev summation. Constant coefficient is not doubled. *)
chebCoefficients[p_] := Module[{degree,shifted},If[p===0,Return[{0}]];degree=Exponent[p,x];shifted=Expand[z^degree (p/.x->(z+1/z)/2)];Table[If[k==0,1,2] Coefficient[shifted,z,degree+k],{k,0,degree}]];
(* Exact round-to-nearest, ties-to-even for normal binary64 numbers.
   Do not infer stored bits with Rationalize: it can choose a nearby small ratio. *)
roundBinary64[q_] := Module[{u=Abs[q],e,v,lo,frac,n},If[q===0,Return[0]];e=IntegerLength[Numerator[u],2]-IntegerLength[Denominator[u],2];If[u<2^e,e--];If[e < -1022 || e>1023,Return[$Failed]];v=u*2^(52-e);lo=Floor[v];frac=v-lo;n=Which[frac<1/2,lo,frac>1/2,lo+1,EvenQ[lo],lo,True,lo+1];Sign[q]*n*2^(e-52)];
ideal[row_] := Module[{source=row["source"],n,kind,degree,tau},
  Switch[row["family"],
    "inverse",geometric[source["m"]],
    "sign",majorityIntegral[source["n"]],
    "spectral_filter",n=source["n"];kind=source["construction"];
      Switch[kind,"central",With[{r=Ceiling[21*n/32]},Expand[Sum[Binomial[n,k] ((1+x)/2)^k ((1-x)/2)^(n-k),{k,n-r+1,r-1}]]],
        "endpoint",tail[n,Ceiling[27*n/32]],
        "shifted",Expand[tail[n,Ceiling[19*n/32]]-tail[n,Ceiling[25*n/32]]],
        "isolated",Expand[(1-x^2)^((n-1)/2)]],
    "hamiltonian",degree=source["degree_at_most"];tau=source["effective_time"];
      If[tau===0,If[row["component_name"]=="cosine",1,0],If[row["component_name"]=="cosine",Sum[(-1)^k (tau*x)^(2*k)/(2*k)!,{k,0,Floor[degree/2]}],Sum[(-1)^k (tau*x)^(2*k+1)/(2*k+1)!,{k,0,Floor[(degree-1)/2]}]]],
    "diagnostic",If[StringContainsQ[row["case_id"],"cosine"],Sum[(-1)^k x^(2*k)/(2*k)!,{k,0,4}],Sum[(-1)^k x^(2*k+1)/(2*k+1)!,{k,0,3}]]
  ]
];
roundingRows=Map[Function[row,Module[{expected,stored,length,delta,nearest},expected=chebCoefficients[Expand[ideal[row]]];stored=row["coefficients"];length=Max[Length[expected],Length[stored]];expected=PadRight[expected,length];stored=PadRight[stored,length];delta=Total[Abs[stored-expected]];nearest=roundBinary64 /@ expected;<|"case"->row["case_id"],"candidate"->row["candidate_id"],"component"->row["component_name"],"exact_rounding_l1"->ToString[delta,InputForm],"rounding_l1_decimal"->ToString[N[delta,12],InputForm],"nearest_binary64_match"->(nearest===stored),"structural_zeros_preserved"->And@@MapThread[If[#1===0,#2===0,True]&,{expected,stored}]|>]],fixtureRows];
check["all_68_frozen_components_match_independent_coefficients_rounded_to_binary64",Length[roundingRows]===68 && And@@Lookup[roundingRows,"nearest_binary64_match"]];
check["all_structural_coefficient_zeros_preserved",And@@Lookup[roundingRows,"structural_zeros_preserved"]];

(* Two real low-degree minimax objectives differ already at a=1/2. *)
check["degree_one_inverse_absolute_error",{Abs[2*x-1/x]/.x->1/2,Abs[2*x-1/x]/.x->1}==={1,1}];
check["degree_one_inverse_residual_error",{Abs[x*(8*x/5)-1]/.x->1/2,Abs[x*(8*x/5)-1]/.x->1}==={3/5,3/5}];
check["odd_reduction_weight",FullSimplify[Abs[Sqrt[y]*q-1/Sqrt[y]]==Sqrt[y]*Abs[q-1/y],Assumptions->y>0&&Element[q,Reals]]];

(* Complex coefficients: average opposite arguments, never conjugate coefficients. *)
check["analytic_orientation_average",And@@Table[Expand[(z^k+z^(-k))/2-(ChebyshevT[k,x]/.x->(z+1/z)/2)]===0,{k,0,16}]];
check["conjugating_value_is_wrong_for_complex_coefficients",((I+I*z+I+I/z)/2 /.z->I)===I && Re[I+I*I]===-1];
counterP=(6/13)*(1+ChebyshevT[2,x]-ChebyshevT[4,x]);
check["real_interval_vs_analytic_disc_counterexample",(counterP/.x->Sqrt[5/8])===51/52 && 6*Sqrt[5]/13>1];
check["interval_counterexample_global_bound",FullSimplify[Abs[counterP]<=51/52,Assumptions->-1<=x<=1]];

rz[phi_]:=DiagonalMatrix[{Exp[I*phi],Exp[-I*phi]}];
wx[x_]:={{x,I*Sqrt[1-x^2]},{I*Sqrt[1-x^2],x}};
check["phase_degree_zero_imaginary00",ComplexExpand[Im[rz[Pi/6][[1,1]]]]===1/2];
check["phase_degree_one_imaginary00",FullSimplify[ComplexExpand[Im[(rz[Pi/12].wx[x].rz[Pi/12])[[1,1]]]]==x/2,Assumptions->-1<=x<=1]];
check["hamiltonian_lcu_sign_and_scale",FullSimplify[(15/32)*(Cos[tau*x]-I*Sin[tau*x])/2==(15/64)*Exp[-I*tau*x],Assumptions->Element[{tau,x},Reals]]];
check["hamiltonian_ideal_success_mass",(15/64)^2===225/4096];
check["negative_time_conjugacy",FullSimplify[Exp[-I*(-tau)*x]==Conjugate[Exp[-I*tau*x]],Assumptions->Element[{tau,x},Reals]]];

(* Exact finite counterexample to the printed algebraic-grid norming claim.
   cos(pi/50)>500/501 follows from pi<22/7 and cos(t)>=1-t²/2. *)
gridPoly=Expand[x*(1-ChebyshevT[10,x])];
gridMaximum=Max[Abs[gridPoly/.x->#]& /@ Table[2*j/275-1,{j,0,274}]];
check["algebraic_grid_secant_counterexample",(gridPoly/.x->953/1000)>(501/500)*gridMaximum && 1-(22/350)^2/2>500/501 && (gridPoly/.x->1)===0 && (gridPoly/.x->-1)===0];

(* Exact barycentric kernel example, independent of any numerical extrema search. *)
nodes={-1,0,1};weights=Table[1/Times@@Delete[nodes[[j]]-nodes,j],{j,1,3}];sigma={1,-1,1};
height=(weights.(nodes^2))/(weights.sigma);ordinates=nodes^2-sigma*height;
check["barycentric_degree_one_x_squared",height===1/2 && ordinates==={1/2,1/2,1/2} && weights.ordinates===0];

(* Independent interpolation normalization for c0 + Sum[ck Tk], without c0/2. *)
rootCoefficient[m_,mode_,k_]:=If[k==0,1,2]/m Sum[Cos[mode*Pi*(j+1/2)/m] Cos[k*Pi*(j+1/2)/m],{j,0,m-1}];
extremaCoefficient[n_,mode_,k_]:=If[k==0||k==n,1,2]/n Sum[If[j==0||j==n,1/2,1] Cos[mode*Pi*j/n] Cos[k*Pi*j/n],{j,0,n}];
check["root_DCT_normalization_modes",And@@Flatten[Table[FullSimplify[rootCoefficient[m,mode,k]==KroneckerDelta[mode,k]],{m,{1,2,4,8}},{mode,0,m-1},{k,0,m-1}]]];
check["extrema_DCT_normalization_modes",And@@Flatten[Table[FullSimplify[extremaCoefficient[n,mode,k]==KroneckerDelta[mode,k]],{n,{1,2,4,8}},{mode,0,n},{k,0,n}]]];
check["root_grid_aliasing_counterexample",And@@Table[FullSimplify[ChebyshevT[8,Cos[Pi*(j+1/2)/4]]]==-1,{j,0,3}] && ChebyshevT[8,1]===1];
check["finite_grid_feasibility_counterexample",And@@Table[(16*x^2*(1-x^2)/.x->v)===0,{v,{-1,0,1}}] && (16*x^2*(1-x^2)/.x->1/Sqrt[2])===4];

(* Numerical experiment only: 41 probes, 60-digit arithmetic, degree 23.
   These numbers are not uniform enclosures or rounded-coefficient certificates. *)
ja[t_,d_,v_]:=N[BesselJ[0,t]+2 Sum[(-I)^k BesselJ[k,t] ChebyshevT[k,v],{k,1,d-1}],60];
tailBound[t_,d_]:=2 Exp[-d ArcCosh[d/t]+Sqrt[d^2-t^2]]/(1-Exp[-ArcCosh[d/t]]);
jaRows=Table[Module[{error,positive=Abs[t],bound},error=Max[Function[v,Abs[ja[t,24,v]-N[Exp[-I*t*v],60]]] /@ Subdivide[-1,1,40]];bound=If[t==0,0,N[tailBound[positive,24],60]];<|"signed_tau"->t,"retained_degree"->23,"samples"->41,"sampled_error"->ToString[N[error,16],InputForm],"exact_arithmetic_tail_formula_value"->ToString[N[bound,16],InputForm],"sample_below_formula"->TrueQ[error<=bound]|>],{t,{-4,-1,0,1,4}}];

report=<|"date"->"2026-11-19","wolfram_version"->$Version,"system_id"->$SystemID,"exact_checks"->exactChecks,"all_exact_checks_pass"->And@@Values[exactChecks],"fixture_rounding"->roundingRows,"numerical_jacobi_anger"->jaRows,"limits"->{"Finite exact identities do not by themselves prove an arbitrary-degree theorem.","Raw fixture coefficient rounding only; later native scaling and preparation need separate admission.","Bessel experiments are sampled observations, not continuum or floating-point certificates.","No project build, test, synthesis solve, performance measurement, or catalog validation was run."}|>;
Export[FileNameJoin[{base,"wolfram-results.json"}],report,"RawJSON"];
summary=<|"version"->$Version,"exact_check_count"->Length[exactChecks],"all_exact_checks_pass"->report["all_exact_checks_pass"],"failed_exact_checks"->Keys[Select[exactChecks,Not]],"fixture_component_count"->Length[roundingRows],"fixture_rounding_failures"->Select[roundingRows,Not[#["nearest_binary64_match"]]&],"numerical_jacobi_anger"->jaRows|>;
End[];
ApproximationReview`summary
