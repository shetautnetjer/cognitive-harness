"""COG-04 offline training adapter. Use from a trusted, versioned experiment host."""
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
from pathlib import Path
import base64
import json
import math
import re
import subprocess
from boros import portable
from boros.network import Sequential

FILES="adi_cog_cli json math_faculties operators read_evidence sim_env work_plan".split()
TARGETS=["test_adi_cog","adi-cog","test_work_history","test_read_evidence",
         "test_monotonic_generations_and_fail_closed_budget","test_sha256_known_vectors",
         "test_authorize_adversarial_refusals","test_compute_unit_validation_and_math",
         "test_false_visual_equivalence_and_disturbance","test_delayed_outcome_and_verify",
         "test_all_8_sim_scenarios_and_json_roundtrip","test_json_utf16_surrogates",
         "test_bellman_reachability_solver","test_iterative_corrector","test_cog01"]
SCOPE=["all","operators sim_env adi_cog_cli","work_plan","read_evidence",
       "types","sha256","operators","operators","operators","operators",
       "sim_env json","json","math_faculties","math_faculties","work_plan json"]
WIDTH={"link":4,"test":15}
EPOCHS=60
RATE=.035


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def digest(obj):
    return sha256(json.dumps(obj,sort_keys=True,separators=(",",":")).encode()).hexdigest()


def clip(x):
    require(math.isfinite(x),"invalid score")
    return min(1.,max(0.,x))


def features(edit, k):
    """Fixed feature order, independent of outcomes. Source, target, coarse affinity and syntax."""
    f=Path(edit["file"]).stem
    require(f in FILES,"unknown source")
    a,b=edit["old"],edit["new"]
    pieces=set(re.findall("[a-z]{3,}",(a+" "+b).lower()))
    overlap=len(pieces & set(TARGETS[k].split("_")))
    return ([int(s==f) for s in FILES]+[int(i==k) for i in range(15)]+
            [int(SCOPE[k]=="all" or f in SCOPE[k].split()),int(k<4),min(1.,overlap/2),
             min(1.,len(a)/150),min(1.,len(b)/150),min(1.,abs(len(b)-len(a))/40),
             int(bool(re.search("[<>=!]",a+b))),int(bool(re.search("[0-9]",a+b))),
             int("return" in a+b),int('"' in a+b),int("true" in a+b or "false" in a+b)])


def inputs(rows,task):
    return [features(row["edit"],k) for row in rows for k in range(WIDTH[task])]


def labels(rows,task):
    return [[v] for row in rows for v in row[task]]


def train(rows,task,version,dest):
    x,y=inputs(rows,task),labels(rows,task)
    initial=Sequential(len(x[0]),12,1,seed=12345)
    model=portable.fit(initial,x,y,epochs=EPOCHS,lr=RATE,batch_size=32,shuffle_seed=1709)
    require(portable.replay(model,x,y),"training replay failed")
    body=model._checkpoint(None)
    h=sha256(body).hexdigest()
    out=dest/(task+"-"+version+".bnet.b64")
    if out.exists():
        require(base64.b64decode(out.read_bytes())==body,"model drift, use fresh output directory")
    else:
        out.write_bytes(base64.encodebytes(body))
    return dict(sha256=h,version=version,task=task,rows=len(x),builds=len(rows),
                examples_sha256=digest([x,y]),shape=list(model.widths),replay="portable Python")


def reload_model(dest,receipt,rows):
    import tempfile
    task=receipt["task"]
    x,y=inputs(rows,task),labels(rows,task)
    require(digest([x,y])==receipt["examples_sha256"],"training evidence differs")
    body=base64.b64decode((dest/(task+"-"+receipt["version"]+".bnet.b64")).read_bytes())
    require(sha256(body).hexdigest()==receipt["sha256"],"wrong checkpoint")
    with tempfile.TemporaryDirectory() as tmp:
        path=Path(tmp)/"network.bnet"
        path.write_bytes(body)
        model=Sequential.load(path,expect=receipt["sha256"])
    require(portable.replay(model,x,y),"model replay failed")
    return model


def predict(model,rows,task):
    raw=portable.predict(model,inputs(rows,task))
    m=WIDTH[task]
    return [[clip(v[0]) for v in raw[i:i+m]] for i in range(0,len(raw),m)]


def empirical(train_rows,rows,task):
    mean=[sum(col)/len(train_rows) for col in zip(*(r[task] for r in train_rows))]
    result=[]
    for row in rows:
        same=[r[task] for r in train_rows if r["edit"]["file"]==row["edit"]["file"]]
        result.append([(sum(a[k] for a in same)+2*v)/(len(same)+2) for k,v in enumerate(mean)])
    return result


def invoke(exe,op,request):
    cmd=[exe,op]
    payload=request
    if op=="turn":
        cmd+=["--no-identity","--max-llm-calls","0"]
        payload=dict(kind="EXPLICIT_TASK",raw_text="Schedule CPU fitting",attachments=dict(work_board=request))
    obj=json.loads(subprocess.check_output(cmd,input=json.dumps(payload).encode(),timeout=30,env={}))
    require(obj["ok"],"native failure")
    result=obj["result"]
    if op=="turn":
        require(not result["external_actions"] and not result["cost"]["llm_calls"],"unexpected action")
        return result["work_plan"]
    require(result["may_skip_tests"] is False,"unexpected authority")
    return result


def schedule(exe,rows,version,dest,requested):
    dest.mkdir(parents=True,exist_ok=True)
    rev=digest([version,rows])
    jobs=[dict(id=task,cost=1,needs=[],score=int(task in requested)) for task in WIDTH]
    board=dict(revision=rev,goal="fit and replay both specialists",budget=2,workers=2,jobs=jobs)
    plan=invoke(exe,"turn",board)
    require(plan["status"]=="dispatch" and sorted(plan["selected"])==sorted(WIDTH),"incomplete tickets")
    with ThreadPoolExecutor(max_workers=2) as pool:
        active={task:pool.submit(train,rows,task,version,dest) for task in plan["selected"]}
        models={task:future.result() for task,future in active.items()}
    for j in jobs:
        result=models[j["id"]]
        result["purpose"]="requested" if j["id"] in requested else "shadow"
        j["receipt"]=dict(revision=rev,kind="observed",evidence=digest(result),verdict="pass")
    board["budget"]=0
    require(invoke(exe,"turn",board)["status"]=="complete","missing receipt")
    return models


def evaluate(exe,task,stage,history,models,rows,frozen=None):
    forecasts={"baseline":empirical(history,rows,task)}
    forecasts.update({name:predict(m,rows,task) for name,m in models.items()})
    observed=[dict(build=r["key"],observed=r[task],**{k:p[i] for k,p in forecasts.items()})
              for i,r in enumerate(rows)]
    request=dict(task=task,stage=stage,rows=observed)
    if frozen is not None:
        request["frozen"]=frozen
    result=invoke(exe,"specialist",request)
    result.update(builds=len(rows),receipt=digest(request))
    return result,observed
