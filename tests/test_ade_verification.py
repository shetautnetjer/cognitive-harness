"""Opt-in ADE host adapter; actual registered solver + worker; never action authority."""
from contextlib import closing
import argparse,pathlib,sqlite3,sys,tempfile
root=pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/"tools"))
from ade_verification import inspect_candidate
p=argparse.ArgumentParser();p.add_argument("--sdk",type=pathlib.Path,required=True);p.add_argument("--native",type=pathlib.Path,required=True);p.add_argument("--z3",type=pathlib.Path,required=True);a=p.parse_args()
sys.path.insert(0,str(a.sdk.resolve()/"tools"))
from verified_dispatcher import VerifiedDispatcher,filehash
with tempfile.TemporaryDirectory() as td:
 db=pathlib.Path(td)/"registry"
 with closing(sqlite3.connect(db)) as conn, conn as c:
  c.execute("create table equations(equation_id text,version integer,formula text,source_id text)");c.execute("insert into equations values('M031',1,'commit permitted iff token.owner=current_owner AND token.epoch=current_epoch AND not cancelled','synthetic')");c.execute("create view current_equations as select * from equations")
 with VerifiedDispatcher(catalog=db,registry_sha=filehash(db),native=a.native,native_sha=filehash(a.native),solver=a.z3,solver_sha=filehash(a.z3),cache_capacity=4) as d:
  ctx={"source_epoch":1,"source_sha":"a"*64,"scope_sha":"b"*64}
  r={"equation_id":"M031","version":1,"inputs":{"token_owner":"a","current_owner":"a","token_epoch":1,"current_epoch":1,"cancelled":False,"snapshot_ref":"f"}}
  for expected,epoch,cancel,source_epoch in (("VERIFIED_TRUE",1,False,1),("VERIFIED_FALSE",0,False,2),("VERIFIED_FALSE",1,True,3)):
   r["inputs"]["token_epoch"]=epoch;r["inputs"]["cancelled"]=cancel;ctx["source_epoch"]=source_epoch
   a1=inspect_candidate(d,r,**ctx);assert a1["verification_status"]==expected,a1
   assert not a1["action_authorized"] and a1["requires_authority_gate"] and a1["requires_atomic_freshness_recheck"]
   assert not a1["verification_receipt"]["action_authorized"]
# A correctly hash-pinned registry must still match installed semantics.
with tempfile.TemporaryDirectory() as td:
 db=pathlib.Path(td)/"registry"
 with closing(sqlite3.connect(db)) as conn, conn as c:
  c.execute("create table current_equations(equation_id text,version integer,formula text,source_id text)")
  c.execute("insert into current_equations values(?,1,?,?)",("M031","commit permitted iff cancelled","synthetic-negative"))
 with VerifiedDispatcher(catalog=db,registry_sha=filehash(db),native=a.native,native_sha=filehash(a.native),solver=a.z3,solver_sha=filehash(a.z3),cache_capacity=4) as d:
  ctx={"source_epoch":1,"source_sha":"a"*64,"scope_sha":"b"*64}
  r={"equation_id":"M031","version":1,"inputs":{"token_owner":"a","current_owner":"a","token_epoch":1,"current_epoch":1,"cancelled":False,"snapshot_ref":"f"}}
  for _ in range(2):
   result=inspect_candidate(d,r,**ctx);receipt=result["verification_receipt"]
   if receipt["status"]!="DEFER" or receipt["reason"]!="registry_formula_mismatch" or receipt["native"] is not None or receipt["solver"] is not None or receipt["cache_hit"] or result["action_authorized"]:raise RuntimeError(result)
   if result["verification_status"]!="DEFER" or not result["requires_authority_gate"] or not result["requires_atomic_freshness_recheck"]:raise RuntimeError(result)
print("ADE bounded verification adapter passed")
