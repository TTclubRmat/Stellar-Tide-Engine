# SPDX-License-Identifier: AGPL-3.0-only
"""Black-box USPI 1.0 checks. Copy only built-in engines into a temporary folder."""
import json, sys, subprocess, pathlib, tempfile, shutil, time
source=pathlib.Path(sys.argv[1]).resolve()
scratch=tempfile.TemporaryDirectory()
root=pathlib.Path(scratch.name)
shutil.copytree(source/"Engines",root/"Engines",ignore=shutil.ignore_patterns("local_*"))
def replay(b,s):
    a=b["tiles"].copy()
    w=b["width"]
    z=a.index(0)
    for c in s:
        j=z+dict(U=-w,D=w,L=-1,R=1)[c]
        assert 0<=j<len(a) and abs(z//w-j//w)+abs(z%w-j%w)==1
        a[z],a[j]=a[j],a[z]
        z=j
    assert a==list(range(1,len(a)))+[0]

def send(method,**params):
    global serial
    serial+=1
    p.stdin.write(json.dumps(dict(jsonrpc="2.0",method=method,id=serial,params=params))+"\n")
    p.stdin.flush()
    return serial

def read():
    raw=p.stdout.readline()
    assert raw,"unexpected EOF"
    r=json.loads(raw)
    assert r["jsonrpc"]=="2.0"
    return r

def call(method,code=None,**params):
    i=send(method,**params)
    r=read()
    assert r["id"]==i,r
    if code:
        assert r["error"]["code"]==code,r
    else:return r["result"]

def solve(b,stop=False,**args):
    i=send("solve",board=b,**args)
    upper=len(args.get("incumbent","")) if "incumbent" in args else float("inf")
    lower=0
    ack=result=None
    while result is None or ack:
        r=read()
        if ack and r.get("id")==ack:
            assert r["result"]["accepted"]
            ack=None
            continue
        if "id" in r:
            assert r["id"]==i,r
            d=result=r["result"]
        else:
            assert r["method"]=="progress"
            d=r["params"]
            assert d["requestId"]==i
            if stop and not ack and d["paths"]:
                ack=send("stop",requestId=i)
                stop=False
        assert lower<=d["lowerBound"] and d["optimal"]==(d["lowerBound"]==d["upperBound"])
        lower=d["lowerBound"]
        assert bool(d["paths"])==(d["upperBound"] is not None)
        assert len(set(d["paths"]))==len(d["paths"])
        if d["paths"]:
            assert lower<=d["upperBound"]<=upper
            upper=d["upperBound"]
            for s in d["paths"]:
                assert len(s)==upper
                replay(b,s)
        else:assert upper==float("inf")
    return result

for v in ("5.5","5.4"):
    serial=0
    exe=root/"Engines"/v/f"Stellar Tide Engine {v}.exe"
    p=subprocess.Popen([exe],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True,encoding="utf-8")
    try:
        p.stdin.write("{\n");p.stdin.flush()
        assert read()["error"]["code"]==-32700
        call("solve",-32002)
        init=call("initialize",protocolVersion="1.0")
        assert init["name"]=="Stellar Tide Engine "+v
        call("unknown",-32601)
        call("board.shuffle",-32602,width=4,height=5)
        call("solve",-32602,board=dict(width=3,height=3,tiles=[1,2,3,4,5,6,8,7,0]))
        b=dict(width=3,height=3,tiles=[1,2,3,4,0,8,7,6,5])
        call("solve",-32602,board=b,incumbent="U")
        call("solve",-32602,board=b,incumbent="R3")
        call("solve",-32602,board=b,timeLimitMs=-1)
        call("solve",-32602,board=b,modelId="missing")
        call("solve",-32602,board=b,deviceId="gpu:0")
        assert not call("stop",requestId=123)["accepted"]
        r=solve(b,maxSolutions=5,incumbent="UDRDLURD")
        assert r["optimal"] and set(r["paths"])=={"DRULDR","RDLURD"}
        assert solve(dict(b,tiles=[1,2,3,4,5,6,7,8,0]))["paths"]==[""]
        big=call("board.shuffle",width=10,height=10)
        s=solve(big,stop=True)
        assert s["reason"]=="stopped" and s["paths"]
        t=solve(big,timeLimitMs=1,incumbent=s["paths"][0])
        assert t["reason"]=="timeout" and t["upperBound"]<=s["upperBound"]
        timed=solve(big,timeLimitMs=200,incumbent=s["paths"][0])
        print(v,"200ms",timed["elapsedMs"],timed["reason"],flush=True)
        assert timed["upperBound"]<=s["upperBound"]
        print(v,"multi, invalid, solved, stop, inherit, deadline PASS",flush=True)
        for n in range(3,11):
            board=call("board.shuffle",width=n,height=n)
            call("board.validate",board=board)
            for device in init["devices"]:
                if n<max(device.get("minWidth",1),device.get("minHeight",1)):continue
                d=solve(board,deviceId=device["id"])
                assert d["paths"] and (n>=5 or d["optimal"])
                if n>=5 and device["type"]=="gpu" and not d["optimal"]:assert d["gpuStates"]>0
                print(v,n,device["id"],d["upperBound"],d["elapsedMs"],flush=True)
        with tempfile.TemporaryDirectory() as temp:
            name=str(pathlib.Path(temp)/"自定义.stmodel")
            call("model.export",modelId=init["defaultModel"],path=name)
            imported=call("model.import",path=name)
            clone=imported["modelId"]
            assert solve(call("board.shuffle",width=5,height=5),modelId=clone)["paths"]
            bad=pathlib.Path(temp)/"bad.stmodel";bad.write_bytes(b"invalid")
            call("model.import",-32010,path=str(bad))
        print(v,"PASS",flush=True)
    finally:
        p.stdin.close()
        if p.wait(timeout=10)!=0:raise RuntimeError("bad shutdown")
scratch.cleanup()
