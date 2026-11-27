(* Root-owned local Wolfram evaluation of frozen auditor output.
   Usage: wolframscript -file local-native-analysis.wls INPUT.json OUTPUT_DIRECTORY
   Partial row artifacts are retained if a later evaluation fails. *)
dir=DirectoryName[$InputFileName];
worksheet=FileNameJoin[{dir,"native-reciprocal-reference.wl"}];
loaded=Check[Get[worksheet];True,False];
If[!TrueQ[loaded],Print["Reference worksheet did not load"];Exit[2]];
args=Rest[$ScriptCommandLine];
If[Length[args]!=2,Print["Expected INPUT.json OUTPUT_DIRECTORY"];Exit[2]];
input=First[args];output=Last[args];
If[!FileExistsQ[input],Print["Input file is missing"];Exit[2]];
If[DirectoryQ[output],Print["Output directory must be fresh"];Exit[2]];
CreateDirectory[output,CreateIntermediateDirectories->True];
packet=Quiet[Check[Import[input,"RawJSON"],$Failed]];
If[!AssociationQ[packet]||!ListQ[Lookup[packet,"records",None]]||
  Length[packet["records"]]==0||
  !And@@(KeyExistsQ[packet,#]&/@{"source_commit","campaign_sha256","excluded_without_coefficients"}),
  Print["Invalid auditor packet"];Exit[2]];
If[!And@@(Function[row,AssociationQ[row]&&And@@(KeyExistsQ[row,#]&/@
  {"identity","source_commit","request_exact_binary64","stored_coefficients","output_scale_native"})]
  /@packet["records"]),
  Print["Incomplete auditor row"];Exit[2]];
metadataKeys={"identity","method","status","request_sha256","artifact_sha256",
  "input_file_sha256","output_file_sha256","source_commit","actual_degree",
  "admission_domain","failure"};
identity=<|"wolfram_version"->$Version,"system_id"->$SystemID,
  "worksheet_revision"->1,
  "reference_scope"->"reciprocal constructors and geometric inverse fixtures, preserving all native identities",
  "native_math_inputs_file_sha256"->FileHash[input,"SHA256","HexString"],
  "source_commit"->packet["source_commit"],"campaign_sha256"->packet["campaign_sha256"],
  "worksheet_file_sha256"->FileHash[worksheet,"SHA256","HexString"],
  "public_formula_source_sha256"->FileHash[FileNameJoin[{dir,"reciprocal-reference.wl"}],"SHA256","HexString"],
  "runner_file_sha256"->FileHash[$InputFileName,"SHA256","HexString"],
  "evaluation_memory_constraint_bytes"->1024^3,
  "per_unique_row_time_constraint_seconds"->180,
  "global_evaluation_time_constraint_seconds"->1800,
  "resource_scope"->"Wolfram expression memory/time constraints; outer launcher cgroup does not attest container kernel RSS",
  "classification"->"local Mathematica, actual native coefficients; numerical observations, no uniform certificate"|>;
Export[FileNameJoin[{output,"identity.json"}],identity,"RawJSON"];
cache=<||>;results={};globalLimitHit=False;globalMemoryHit=False;
MemoryConstrained[TimeConstrained[Do[
  row=packet["records"][[index]];
  equivalence=Hash[{row["source_commit"],
    KeyDrop[exactNative[row["request_exact_binary64"]],
      {"executor","workers","request_sha256"}],
    row["stored_coefficients"],row["output_scale_native"]},"SHA256","HexString"];
  If[KeyExistsQ[cache,equivalence],
    prior=cache[equivalence];
    result=Join[KeyTake[row,metadataKeys],KeyDrop[prior,metadataKeys],
      <|"reused_exact_numerical_identity_from"->prior["identity"]|>],
    result=CheckAbort[Module[{normal=Unique["normalReturn"],caught},
      caught=Catch[{normal,Catch[
        Check[TimeConstrained[auditNativeRow[row],180,
          <|"identity"->row["identity"],"error"->"180 second per unique row limit"|>],
          <|"identity"->row["identity"],"error"->"Wolfram evaluation message; see retained raw stdout"|>],
        _,Function[{value,tag},<|"identity"->row["identity"],
          "error"->"Uncaught tagged Throw during row audit","throw_value"->ToString[InputForm[value]],
          "throw_tag"->ToString[InputForm[tag]]|>]]}];
      If[MatchQ[caught,{normal,_}],Last[caught],<|"identity"->row["identity"],
        "error"->"Uncaught untagged Throw during row audit","throw_value"->ToString[InputForm[caught]]|>]],
      <|"identity"->row["identity"],"error"->"Aborted row audit"|>];
    If[AssociationQ[result]&&!KeyExistsQ[result,"error"],AssociateTo[cache,equivalence->result]]];
  If[!AssociationQ[result],result=<|"identity"->row["identity"],"error"->"evaluation did not return an association"|>];
  result=Join[result,<|"numerical_equivalence_sha256_wolfram"->equivalence|>];
  AppendTo[results,result];
  Export[FileNameJoin[{output,IntegerString[index,10,4]<>".json"}],
    serialNumbers[result],"RawJSON"];
  Print[ToString[index]<>" "<>row["identity"]<>" precision_agreement="<>
    ToString[Lookup[result,"precision_agreement_pass",False]]],
  {index,Length[packet["records"]]}],1800,globalLimitHit=True],
  1024^3,globalMemoryHit=True];
If[Length[results]<Length[packet["records"]],
  Do[result=<|"identity"->packet["records"][[index]]["identity"],
      "error"->If[globalMemoryHit,"global 1 GiB expression-memory constraint",
        If[globalLimitHit,"global 1800 second evaluation deadline","incomplete evaluation"]]|>;
    AppendTo[results,result];
    Export[FileNameJoin[{output,IntegerString[index,10,4]<>".json"}],result,"RawJSON"],
    {index,Length[results]+1,Length[packet["records"]]}]];
passed=And@@(TrueQ[Lookup[#,"precision_agreement_pass",False]]&/@results);
report=Join[identity,<|"runner_completed"->True,"record_count"->Length[results],"unique_calculation_count"->Length[cache],
  "all_precision_agreements_passed"->passed,
  "global_time_constraint_hit"->globalLimitHit,
  "global_memory_constraint_hit"->globalMemoryHit,
  "excluded_without_coefficients"->packet["excluded_without_coefficients"],
  "records"->results|>];
Export[FileNameJoin[{output,"report.json"}],serialNumbers[report],"RawJSON"];
Print["all_precision_agreements_passed="<>ToString[passed]];
Exit[If[passed,0,1]];
