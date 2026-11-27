(* Public-formula references. The returned JSON distinguishes exact identities
   from high-precision coefficient observations; no native or timing claim. *)
ClearAll[y,z,delta,q,a,r,p,cheb,lt,stable];
cheb[p_,n_]:=With[{v=Expand[z^n(p/.y->(z+1/z)/2)]},Table[If[j==0,1,2]Coefficient[v,z,n+j],{j,0,n}]];
lt[l_,d_]:=ChebyshevT[l,(2y^2-1-d^2)/(1-d^2)]/ChebyshevT[l,-(1+d^2)/(1-d^2)];
stable[l_,d_]:=Module[{q=(1-d)/(1+d),prev=1,cur=(d^2-ChebyshevT[2,y])/(1+d^2),next,ratio,oldratio},
Do[ratio=q(1+q^(2i-2))/(1+q^(2i));oldratio=q(1+q^(2i-4))/(1+q^(2i-2));next=Expand[2/(1+d)^2 (1+q^(2i-2))/(1+q^(2i)) (d^2-ChebyshevT[2,y])cur-ratio oldratio prev];prev=cur;cur=next,{i,2,l}];cur];
checks=Flatten[Table[Expand[stable[l,d]-lt[l,d]]===0,{l,1,8},{d,{1/64,1/8,1/2,31/32}}]];
rule=Table[If[OddQ[j],4/Pi (-1)^((j-1)/2)Exp[-j^2/16]/j,0],{j,0,7}];
erf=2*2 Exp[-2]/Sqrt[Pi](BesselI[0,2]y+Sum[(-1)^j BesselI[j,2](ChebyshevT[2j+1,y]/(2j+1)-ChebyshevT[2j-1,y]/(2j-1)),{j,1,3}]);
ExportString[<|"version"->$Version,"exact_recurrence_check_count"->Length[checks],"exact_recurrence_all_pass"->And@@checks,"lin_tong_degree2_gap1over8"->ToString[InputForm[cheb[lt[1,1/8],2]]],"lin_tong_degree4_gap1over8"->ToString[InputForm[cheb[lt[2,1/8],4]]],"rule_sign_degree7_smoothing2"->(ToString[InputForm[N[#,80]]]&/@rule),"erf_sign_degree7_smoothing2"->(ToString[InputForm[N[#,80]]]&/@cheb[erf,7]),"classification"->"32 exact polynomial identities; numeric coefficient references at 80 decimal digits; no floating-point certification or timing claim"|>,"RawJSON"]

