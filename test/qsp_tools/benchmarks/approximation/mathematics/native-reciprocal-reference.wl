(* Exact serialized native inputs; independent high-precision source formulas.
   No constructor, admission, synthesis, timing or RSS measurement is invoked. *)
Get[FileNameJoin[{DirectoryName[$InputFileName],"reciprocal-reference.wl"}]];
ClearAll[signedInteger,exactNative,hexRational,cv,referenceCoefficients,
  referenceObservations,numberText,serialNumbers,auditNativeRow];
signedInteger[s_String]:=If[StringStartsQ[s,"-"],
  -FromDigits[StringDrop[s,1]],FromDigits[StringTrim[s,"+"]]];
exactNative[a_Association]:=If[KeyExistsQ[a,"exact_numerator"],
  signedInteger[a["exact_numerator"]]/FromDigits[a["exact_denominator"]],Map[exactNative,a]];
exactNative[l_List]:=exactNative/@l;
exactNative[x_]:=x;
hexRational[s_String]:=Module[{u=s,sign=1,p,m,e,d,f},
  If[StringStartsQ[u,"-"],sign=-1;u=StringDrop[u,1]];
  If[StringStartsQ[u,"+"],u=StringDrop[u,1]];
  p=StringSplit[ToLowerCase[u],"p"];m=StringDrop[p[[1]],2];
  e=signedInteger[p[[2]]];d=StringSplit[m,"."];
  f=If[Length[d]==2,StringLength[d[[2]]],0];
  sign FromDigits[StringJoin[d],16] 2^e/16^f];
cv[c_List,x_]:=Module[{b1=0,b2=0,b0},
  Do[b0=2x b1-b2+c[[j]];b2=b1;b1=b0,{j,Length[c],2,-1}];c[[1]]+x b1-b2];
numberText[x_]:=ToString[InputForm[N[x,35]]];
serialNumbers[a_Association]:=Map[serialNumbers,a];
serialNumbers[l_List]:=serialNumbers/@l;
serialNumbers[x_Real]:=numberText[x];
serialNumbers[x_Rational]:=ToString[InputForm[x]];
serialNumbers[x_]:=x;

referenceCoefficients[request_,wp_,oversample_:1]:=Module[
  {n=request["degree"],p=request["target_parameters"],cp=request["constructor_parameters"],
   a,r,count,angles,y,values,d,b},
  r=p["map_radius"];a=p["gap"]/r;count=oversample(n+1);
  angles=N[Pi(Range[0,count-1]+1/2)/count,wp+20];y=Cos[angles];
  values=Which[
    request["method"]=="sunderhauf_reciprocal",
      reciprocalExplicit[(n+1)/2,a,y]/r,
    request["method"]=="windowed_inverse",
      d=cp["window_degree"];b=(n-d+1)/2;
      reciprocalGeometric[b,y] reciprocalWindow[d,cp["smoothing"],a,y,wp+20]/r,
    request["method"]=="frozen_chebyshev_fixture",
      reciprocalGeometric[(n+1)/2,y]/r,
    True,Return[$Failed]];
  N[Table[If[j==0,1,2] Dot[values,Cos[j angles]]/count,{j,0,n}],wp]];

referenceObservations[request_,stored_,reference_,wp_]:=Module[
  {p=request["target_parameters"],s=request["output_scale"],r,a,fit,global,gap,
   values,raw,scaledError,absoluteError,residualError,n,theorem},
  r=p["map_radius"];a=p["gap"]/r;n=request["degree"];
  fit=DeleteDuplicates[Flatten[Subdivide[#[[1]],#[[2]],256]&/@request["fitting_set"]]];
  global=N[Subdivide[-1,1,1024],wp+20];gap=N[Subdivide[-a,a,1024],wp+20];
  values=cv[stored,N[fit/r,wp+20]];
  scaledError=Max[Abs[values-s/fit]];
  absoluteError=Max[Abs[values/s-1/fit]];
  residualError=Max[Abs[1-fit values/s]];
  theorem=If[request["method"]=="sunderhauf_reciprocal",
    N[(1-a)^((n+1)/2)/(a (1+a)^((n-1)/2) r),wp],Null];
  <|"working_precision"->wp,"fitting_point_count"->Length[fit],
    "global_point_count"->Length[global],"gap_point_count"->Length[gap],
    "scaled_output_error"->scaledError,"inverse_absolute_error"->absoluteError,
    "inverse_residual_error"->residualError,
    "scaled_absolute_identity_difference"->Abs[scaledError/s-absoluteError],
    "raw_reference_fitting_error"->Max[Abs[cv[reference,N[fit/r,wp+20]]-1/fit]],
    "ideal_explicit_absolute_error_formula"->theorem,
    "stored_global_norm_sample"->Max[Abs[cv[stored,global]]],
    "stored_central_gap_norm_sample"->Max[Abs[cv[stored,gap]]],
    "raw_global_norm_sample"->Max[Abs[cv[stored,global]/s]],
    "raw_central_gap_norm_sample"->Max[Abs[cv[stored,gap]/s]],
    "origin_value"->cv[stored,0],
    "near_origin_values"->(cv[stored,N[#,wp]]&/@{10^-30,10^-15,-10^-15}),
    "uniform_upper_bound"->Null|>];

auditNativeRow[row_]:=Module[
  {request=exactNative[row["request_exact_binary64"]],stored,scale,c80,c100,c100b,
   obs80,obs100,keys,complete,difference,identities,expectedKeys},
  stored=hexRational/@row["stored_coefficients"];scale=hexRational[row["output_scale_native"]];
  If[scale!=request["output_scale"],Return[<|"error"->"stored scale differs from request"|>]];
  c80=referenceCoefficients[request,80];c100=referenceCoefficients[request,100];
  c100b=referenceCoefficients[request,100,2];
  If[!ListQ[c100]||Length[stored]!=Length[c100],Return[<|"error"->"coefficient extent differs"|>]];
  obs80=referenceObservations[request,stored,c80,80];
  obs100=referenceObservations[request,stored,c100,100];
  expectedKeys={"working_precision","fitting_point_count","global_point_count","gap_point_count",
    "scaled_output_error","inverse_absolute_error","inverse_residual_error",
    "scaled_absolute_identity_difference","raw_reference_fitting_error",
    "stored_global_norm_sample","stored_central_gap_norm_sample","raw_global_norm_sample",
    "raw_central_gap_norm_sample","origin_value"};
  complete=And@@Flatten[Table[KeyExistsQ[obs,key]&&NumberQ[obs[key]]&&TrueQ[Im[obs[key]]==0],
    {obs,{obs80,obs100}},{key,expectedKeys}]];
  complete=complete&&And@@Table[obs["uniform_upper_bound"]===Null&&
    MatchQ[obs["near_origin_values"],{_?NumberQ,_?NumberQ,_?NumberQ}]&&
    If[request["method"]=="sunderhauf_reciprocal",
      NumberQ[obs["ideal_explicit_absolute_error_formula"]],
      obs["ideal_explicit_absolute_error_formula"]===Null],{obs,{obs80,obs100}}];
  keys=DeleteCases[expectedKeys,"working_precision"];
  difference=Max[Abs[(obs80[#]-obs100[#])&/@keys]];
  identities=KeyTake[row,{"identity","method","status","request_sha256","artifact_sha256",
    "input_file_sha256","output_file_sha256","source_commit","actual_degree","admission_domain","failure"}];
  Join[identities,<|"exact_output_scale"->ToString[InputForm[scale]],
    "precision_digits"->{80,100},"coefficient_dct_node_counts"->{request["degree"]+1,2(request["degree"]+1)},
    "coefficient_precision_difference_max"->Max[Abs[c80-c100]],
    "coefficient_oversampling_difference_max"->Max[Abs[c100-c100b]],
    "observation_precision_difference_max"->difference,
    "normalized_coefficient_difference_l1"->Total[Abs[stored-scale c100]],
    "observation_fields_complete"->complete,
    "precision_agreement_pass"->TrueQ[complete&&Max[Abs[c80-c100]]<10^-65&&
      Max[Abs[c100-c100b]]<10^-85&&difference<10^-65],
    "reference_coefficients_100_digits"->(ToString[InputForm[#]]&/@c100),
    "observations_80_digits"->obs80,"observations_100_digits"->obs100,
    "classification"->"independent high-precision numerical observations; sampled errors are not uniform certificates"|>]];
