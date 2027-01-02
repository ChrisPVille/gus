import sys, math; sys.path.insert(0,"build/w")
import numpy as np
from gstat import load
A,B=sys.argv[1],sys.argv[2]; tags=sys.argv[3].split(",") if len(sys.argv)>3 else [""]
ks=["Write, the others at rest","Write, all four at 5 characters a second","Write, with Plan and Notes typing","Write, all four typing","Write, all four typing, Calc without a pause","Write, three sessions idle for minutes"]
def runs(v):
    out={}
    for t in tags:
        r=load(v,t)
        for o,d in r.items(): out[(t,o)]=d
    return out
ra,rb=runs(A),runs(B); common=sorted(set(ra)&set(rb))
print("%s: %d runs, %s: %d runs, %d in common (same offset and shift)"%(A,len(ra),B,len(rb),len(common)))
for k in ks:
    for st in ("median","p95","longest"):
        a=np.array([ra[c]["echo"][k][st]*1e3 for c in ra]); b=np.array([rb[c]["echo"][k][st]*1e3 for c in rb])
        se=math.sqrt(a.var(ddof=1)/len(a)+b.var(ddof=1)/len(b))
        print("  %-44s %-7s %6.0f (sd %4.0f)  %6.0f (sd %4.0f)  difference %+5.0f  se %3.0f  %+.1f sigma"%(k[:44],st,a.mean(),a.std(ddof=1),b.mean(),b.std(ddof=1),b.mean()-a.mean(),se,(b.mean()-a.mean())/se))
cpu=lambda r:[[p["cpu"] for p in d["memory"][-1]["procs"] if p["uid"]==1001][0]-[p["cpu"] for p in d["memory"][-2]["procs"] if p["uid"]==1001][0] for d in r.values()]
print("  processor time of Write in the run, s: %.1f and %.1f"%(np.mean(cpu(ra)),np.mean(cpu(rb))))
