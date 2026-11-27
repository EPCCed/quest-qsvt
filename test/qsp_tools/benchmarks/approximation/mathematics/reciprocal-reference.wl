(* Independent public-formula references for the reciprocal prototypes.
   Exact finite identities and high-precision observations are separate from
   native admission, uniform bounds, and performance evidence. *)
ClearAll[reciprocalExplicit, reciprocalGeometric, reciprocalErf,
  reciprocalWindow, reciprocalChebyshevCoefficients, reciprocalReferenceChecks];

reciprocalExplicit[n_Integer,a_,x_] := If[TrueQ[x==0],0,
  With[{r=(1-a)/(1+a),t=(2 x^2-1-a^2)/(1-a^2)},
    (1-(-1)^n (1+a)^2/(2 a) r^n
      (ChebyshevT[n,t]+r ChebyshevT[n-1,t]))/x]];
reciprocalGeometric[b_Integer,x_] := If[TrueQ[x==0],0,(1-(1-x^2)^b)/x];
reciprocalErf[n_Integer,k_,x_,wp_:80] := Module[{beta=N[k^2/2,wp]},
  2 N[k,wp] Exp[-beta]/Sqrt[N[Pi,wp]] (BesselI[0,beta] x+
    Sum[(-1)^j BesselI[j,beta]
      (ChebyshevT[2j+1,x]/(2j+1)-ChebyshevT[2j-1,x]/(2j-1)),
      {j,1,(n-1)/2}])];
reciprocalWindow[d_Integer,k_,a_,x_,wp_:80] :=
  1-(reciprocalErf[d+1,k (1+3a/4),(x+3a/4)/(1+3a/4),wp]-
     reciprocalErf[d+1,k (1+3a/4),(x-3a/4)/(1+3a/4),wp])/2;

(* Laurent substitution independently recovers low-degree exact coefficients.
   The production constructor does not perform a monomial conversion. *)
reciprocalChebyshevCoefficients[p_,x_,d_Integer] := Module[{z,q},
  q=Expand[p/.x->(z+1/z)/2];
  Table[If[j==0,1,2] Coefficient[q,z,j],{j,0,d}]];
reciprocalReferenceChecks[] := Module[{x,z,explicit,geometric,counterexample,secantUpper},
  explicit=Table[With[{p=Cancel[reciprocalExplicit[n,a,x]]},
    {a,n,Exponent[p,x]==2n-1,Expand[p+(p/.x->-x)]===0,
     reciprocalChebyshevCoefficients[p,x,2n-1]}],
    {a,{1/2,1/4,1/8}},{n,1,6}];
  geometric=Table[Expand[Cancel[reciprocalGeometric[b,x]]-
    4 Sum[(-1)^j Sum[Binomial[2b,b+i],{i,j+1,b}]/4^b
      ChebyshevT[2j+1,x],{j,0,b-1}]]===0,{b,1,20}];
  counterexample=With[{p=x (1-ChebyshevT[10,x])},
    (p/.x->953/1000)>501/500 Max[Table[Abs[p/.x->2j/275-1],{j,0,274}]]];
  (* pi<22/7 and cos(u)>=1-u^2/2 imply sec(pi/50)<501/500. *)
  secantUpper=TrueQ[Pi<22/7]&&1-(22/350)^2/2>500/501;
  <|"explicit_exact_cases"->explicit,"binomial_tail_identities"->geometric,
    "invalid_algebraic_grid_certificate_counterexample"->counterexample,
    "secant_factor_upper_comparison"->secantUpper,
    "all_exact_checks_pass"->(And@@Flatten[explicit[[All,All,{3,4}]]]&&
      And@@geometric&&counterexample&&secantUpper),
    "classification"->"exact finite identities; no native implementation or norm-certificate claim"|>];
