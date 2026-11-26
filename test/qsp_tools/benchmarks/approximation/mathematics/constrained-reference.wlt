(* Exact checks of the finite-model formulation used by native_constrained.
   These do not certify its binary64 optimizer or the actual synthesis target. *)
VerificationTest[
 FullSimplify[(p - t <= g && -p - t <= -g) ==
   (p + z <= m + g && -p + z <= m - g) /. t -> m - z,
  Element[{p, z, m, g}, Reals]], True,
 TestID -> "simplex objective translation preserves fitting rows"]
VerificationTest[
 Resolve[ForAll[c, Exists[{u, v}, u >= 0 && v >= 0 && c == u-v]], Reals],
 True, TestID -> "nonnegative split represents every free coefficient"]
VerificationTest[
 FullSimplify[{-g + m >= 0, g + m >= 0},
  Element[{g, m}, Reals] && m >= Abs[g]], {True, True},
 TestID -> "zero coefficient tableau has nonnegative fitting slacks"]
VerificationTest[
 Minimize[{t, -3/4 <= c <= 3/4 && t >= 0 &&
    And @@ Flatten[Table[{c*y-t <= 1/(2*y), -c*y-t <= -1/(2*y)},
      {y, {-1,-1/2,1/2,1}}]]}, {c,t}],
 {5/8,{c -> 3/4,t -> 5/8}}, TestID -> "bounded inverse finite optimum"]
VerificationTest[
 Maximize[{Abs[(3/4)*y-1/(2*y)], 1/2 <= y <= 1},y][[1]],
 5/8, TestID -> "bounded inverse independent continuum error"]
VerificationTest[
 Maximize[{z, u >= 0 && v >= 0 && 0 <= z <= 1 &&
   -3/4 <= u-v <= 3/4 &&
   And @@ Flatten[Table[{(u-v)*y+z <= 1+1/(2*y),
      -(u-v)*y+z <= 1-1/(2*y)}, {y,{-1,-1/2,1/2,1}}]]},
  {u,v,z}][[1]], 3/8, TestID -> "split simplex inverse objective"]
VerificationTest[
 {0,1}+Transpose[{{-1/2,-1},{1,0}}].{1,1/2},
 {0,0}, TestID -> "active inverse KKT stationarity sign"]
VerificationTest[
 Minimize[{t,-3/4 <= c <= 3/4 && t >= 0 &&
   And @@ Flatten[Table[{c*y-t <= Sign[y]/2,
     -c*y-t <= -Sign[y]/2},{y,{-1,-1/2,1/2,1}}]]},{c,t}],
 {1/6,{c -> 2/3,t -> 1/6}}, TestID -> "inactive bound sign optimum"]
VerificationTest[
 Minimize[{t,t >= 0 &&
   And @@ Flatten[Table[{a+b*ChebyshevT[2,y]-t <= If[y==0,3/4,0],
     -a-b*ChebyshevT[2,y]-t <= -If[y==0,3/4,0]},
      {y,{-1,-1/2,0,1/2,1}}]] &&
   And @@ Table[-3/4 <= a+b*ChebyshevT[2,y] <= 3/4,
      {y,{-1,0,1}}]}, {a,b,t}],
 {9/32,{a -> 3/32,b -> -3/8,t -> 9/32}},
 TestID -> "soft peak is a fitting singleton not a hard equality"]
VerificationTest[
 {Table[9/16*(1-ChebyshevT[4,y]),{y,{-1,0,1}}],
  Maximize[{9/16*(1-ChebyshevT[4,y]),-1 <= y <= 1},y][[1]]},
 {{0,0,0},9/8}, TestID -> "finite grid misses a contractivity violation"]
VerificationTest[1-63/64 < 1/32, True,
 TestID -> "nonstrict interval feasibility is not requested margin"]
VerificationTest[
 With[{p = 5/4 ChebyshevT[1,y]-5/16 ChebyshevT[3,y]},
  {Table[p,{y,{1/2,1}}], Maximize[{p,0<=y<=1},y][[1]]}],
 {{15/16,15/16},35 Sqrt[7/3]/48},
 TestID -> "completed coarse sign fit violates continuum contractivity"]
