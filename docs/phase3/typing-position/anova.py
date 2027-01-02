import sys; sys.path.insert(0,"build/w")
import numpy as np
from gstat import load
ks=[("Write, the others at rest","longest"),("Write, three sessions idle for minutes","longest"),("Write, all four at 5 characters a second","median"),("Write, all four at 5 characters a second","p95"),("Write, with Plan and Notes typing","p95"),("Write, all four typing","median"),("Write, all four typing","p95"),("Write, all four typing, Calc without a pause","median"),("Write, all four typing, Calc without a pause","p95")]
def table(cells, offs):
    R=[load(v,t) for v,t in cells]
    out={}
    for k,st in ks:
        out[(k,st)]=np.array([[r[o]["echo"][k][st]*1e3 for o in offs] for r in R])
    return out
def anova(x):
    """rows = cells (builds/shifts), columns = offsets. Returns grand mean, sd of row effect (excess), sd of column effect, residual sd, F for rows"""
    n,m=x.shape; g=x.mean(); rm=x.mean(1); cm=x.mean(0)
    ssr=m*((rm-g)**2).sum(); ssc=n*((cm-g)**2).sum(); sse=((x-rm[:,None]-cm[None,:]+g)**2).sum()
    msr=ssr/(n-1); msc=ssc/(m-1); mse=sse/((n-1)*(m-1))
    return g, np.sqrt(max(msr-mse,0)/m), np.sqrt(max(msc-mse,0)/n), np.sqrt(mse), msr/mse, msc/mse, rm.min(), rm.max()
if __name__=="__main__":
    sets={"pads x 16 offsets":([(v,"") for v in ("p0","p512","p1024","p2048","p3072","p4096")],range(16)),
          "p0 x 8 shifts x 8 offsets":([("p0",s) for s in ("",)+tuple("s%d"%x for x in range(20000,160000,20000))],range(8)),
          "3 pads x 8 shifts x 8 offsets":([(v,s) for v in ("p0","p1024","p3072") for s in ("",)+tuple("s%d"%x for x in range(20000,160000,20000))],range(8))}
    for name,(cells,offs) in sets.items():
        print(name); t=table(cells,offs)
        for (k,st),x in t.items():
            g,sr,sc,se,fr,fc,lo,hi=anova(x)
            print("  %-40s %-7s mean %5.0f  cell sd %4.0f  offset sd %4.0f  residual sd %4.0f  F(cell) %4.1f F(offset) %4.1f  cell means %4.0f..%4.0f"%(k[:40],st,g,sr,sc,se,fr,fc,lo,hi))
