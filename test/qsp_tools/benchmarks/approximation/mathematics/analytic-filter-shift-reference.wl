(* Evaluate analytic-filter-reference.wl first; uses its independent lt/cheb. *)
shifted=Expand[lt[1,1/10]/.y->(4y-1)/5]; ExportString[<|"shifted_degree2_gap1over8_center1over4"->ToString[InputForm[cheb[shifted,2]]],"peak_exact"->((shifted/.y->1/4)===1),"unrestricted_parity"->(Coefficient[shifted,y,1]!=0),"normalized_coefficients"->ToString[InputForm[(15/16)cheb[shifted,2]]]|>,"RawJSON"]

