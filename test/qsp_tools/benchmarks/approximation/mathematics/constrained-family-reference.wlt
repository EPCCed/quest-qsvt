(* Exact references for build-tree constrained target adapters, not native
   roundoff or general optimizer convergence certificates. *)
VerificationTest[
 With[{p=3/32-3/8 ChebyshevT[2,y]},
  {p/.y->0, Table[p,{y,{-1,-1/2,1/2,1}}]}],
 {15/32,{-9/32,9/32,9/32,-9/32}},
 TestID->"soft isolated peak is not the hard target value"]
VerificationTest[
 With[{p=3/32-3/8 ChebyshevT[2,(x-3/8)/(5/8) ]},
  Table[p,{x,{-1/4,1/16,3/8,11/16,1}}]],
 {-9/32,9/32,15/32,9/32,-9/32},
 TestID->"affine soft peak endpoint and singleton coordinates"]
VerificationTest[
 Minimize[{tt,tt>=0 && cc-tt<=3/4 && -cc-tt<=-3/4 &&
   cc-tt<=0 && -cc-tt<=0 && -3/4<=cc<=3/4},{cc,tt}],
 {3/8,{cc->3/8,tt->3/8}},
 TestID->"constant window minimax equals half the scaled pass target"]
VerificationTest[{Cos[0*x],Sin[0*x]}, {1,0},
 TestID->"zero-time Hamiltonian components"]
VerificationTest[Reduce[-1<=y<=1 && D[Cos[y],y]==0,y,Reals],y==0,
 TestID->"cosine interior stationary point in standard interval"]
VerificationTest[
 Module[{q,c,e},c=(3/4+q)/2;e=(3/4-q)/2;
  FullSimplify[{c-3/4==-e,c-q==e,-3/4<=c<=3/4,e>=0},0<=q<=3/4]],
 {True,True,True,True}, TestID->"constant cosine endpoint primal witness"]
VerificationTest[{0,1}+Transpose[{{1,-1},{-1,-1}}].{1/2,1/2},{0,0},
 TestID->"constant endpoint dual stationarity"]
VerificationTest[
 FullSimplify[-{q,-3/4}.{1/2,1/2}==(3/4-q)/2],True,
 TestID->"constant endpoint exact lower objective"]
VerificationTest[FullSimplify[Sin[-tau*x]==-Sin[tau*x]],True,
 TestID->"signed Hamiltonian time changes the sine sign"]
VerificationTest[
 Module[{center=-0.5,radius=0.5,peak=-0.1,y,reconstructed},
  y=(peak-center)/radius; reconstructed=center+radius*y;
  SetPrecision[reconstructed,Infinity]-SetPrecision[peak,Infinity]],
 1/2^55, TestID->"binary64 roundtrip cannot identify a physical singleton"]
