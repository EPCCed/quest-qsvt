(* Usage: wolframscript -file reciprocal-exact-checks.wls OUTPUT.json *)
dir=DirectoryName[$InputFileName];args=Rest[$ScriptCommandLine];
If[Length[args]!=1,Print["Expected a fresh OUTPUT.json"];Exit[2]];
output=First[args];If[FileExistsQ[output],Print["Output already exists"];Exit[2]];
source=FileNameJoin[{dir,"native-reciprocal-reference.wl"}];
loaded=Check[Get[source];True,False];
If[!TrueQ[loaded],Print["Reference worksheet did not load"];Exit[2]];
result=CheckAbort[Module[{normal=Unique["normalReturn"],caught},
  (* The tagged Catch does not intercept Throw[value]. The outer plain Catch
     and private normal-return marker distinguish every thrown value from a
     returned result, including a thrown association resembling success. *)
  caught=Catch[{normal,Catch[Check[MemoryConstrained[
    TimeConstrained[reciprocalReferenceChecks[],60,<|"error"->"60 second limit"|>],
    1024^3,<|"error"->"1 GiB expression memory limit"|>],
    <|"error"->"Wolfram evaluation message"|>],_,
    Function[{value,tag},<|"error"->"Uncaught tagged Throw","throw_value"->ToString[InputForm[value]],
      "throw_tag"->ToString[InputForm[tag]]|>]]}];
  If[MatchQ[caught,{normal,_}],Last[caught],
    <|"error"->"Uncaught untagged Throw","throw_value"->ToString[InputForm[caught]]|>]],
  <|"error"->"Aborted evaluation"|>];
If[!AssociationQ[result],result=<|"error"->"Non-association result"|>];
report=Join[<|"runner_completed"->True,"wolfram_version"->$Version,"system_id"->$SystemID,
  "reference_sha256"->FileHash[FileNameJoin[{dir,"reciprocal-reference.wl"}],"SHA256","HexString"],
  "runner_sha256"->FileHash[$InputFileName,"SHA256","HexString"]|>,result];
Export[output,serialNumbers[report],"RawJSON"];
Print["all_exact_checks_pass="<>ToString[Lookup[report,"all_exact_checks_pass",False]]];
Exit[If[TrueQ[Lookup[report,"all_exact_checks_pass",False]],0,1]];
