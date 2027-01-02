import sys, json, collections, bisect; sys.path.insert(0,"build/w")
from tr2 import TL
def who(s):
    if s in ("irq","kt","kx"): return "kernel"
    if s=="idle": return "idle"
    return int(s[1:].split(":")[0])
def analyse(v,tag,ph,W=4,quiet=False):
    r=json.load(open("build/w/v/%s/gate2/%s/result.json"%(v,tag)))
    raw=r["echo"][ph]["raw"]
    t0=int(raw[0][0]*8e6)-8000000; t1=int(raw[-1][0]*8e6)+16000000
    tl=TL("build/w/v/%s/gate2/%s.trace"%(v,tag), t0, t1)
    gt=collections.Counter(c for a,b,c,n in tl.sys if n==418)
    helpers=set(c for c,n in gt.most_common(2) if c!=W)
    out=[]
    for t,d in raw:
        a=int(round(t*8e6)); b=int(round((t+d)*8e6))
        i=max(bisect.bisect_right(tl.st_t,a)-1,0)
        seq=[]   # (who, cycles) merged
        while i<len(tl.st_t) and tl.st_t[i]<b:
            s=max(tl.st_t[i],a); e=min(tl.st_t[i+1] if i+1<len(tl.st_t) else b,b)
            w=who(tl.st_s[i])
            if seq and seq[-1][0]==w: seq[-1][1]+=e-s
            else: seq.append([w,e-s])
            i+=1
        procs=[x for x in seq if x[0] not in ("kernel","idle")]
        before=0; started=False; mid=collections.Counter(); first_mid=None; kern_before=0; kern_mid=0
        for w,c in seq:
            if w==W: started=True
            elif not started:
                if w=="kernel": kern_before+=c
                else: before+=c
            else:
                if w=="kernel": kern_mid+=c
                else:
                    if first_mid is None: first_mid=w
                    mid[w]+=c
        tk=tl.ticks[bisect.bisect_right(tl.ticks,a)-1]
        out.append(dict(d=d*1e3, phi=(a-tk)/8e3, before=before/8e3, kern_before=kern_before/8e3, mid=sum(mid.values())/8e3, kern_mid=kern_mid/8e3,
                        first_mid=("helper" if first_mid in helpers else "session") if first_mid is not None else None,
                        mid_helpers=sum(c for w,c in mid.items() if w in helpers)/8e3))
    return out, helpers
if __name__=="__main__":
    for v,tag in [x.split(":") for x in sys.argv[2:]]:
        out,helpers=analyse(v,tag,sys.argv[1])
        n=len(out); pre=[x for x in out if x["mid"]>0.5]; wait=[x for x in out if x["before"]>0.5 and x["mid"]<=0.5]
        clean=[x for x in out if x["before"]<=0.5 and x["mid"]<=0.5]
        f=lambda L: "%3d keys, mean %5.1f ms, longest %5.1f"%(len(L), sum(x["d"] for x in L)/max(len(L),1), max([x["d"] for x in L] or [0]))
        print(v,tag,"helpers are contexts",sorted(helpers))
        print("   ran alone (kernel and idle only besides):    ", f(clean))
        print("   waited for others before it began:           ", f(wait))
        print("   interrupted after it began, others ran then: ", f(pre), "| first to run then: helper %d, session %d"%(sum(x["first_mid"]=="helper" for x in pre), sum(x["first_mid"]=="session" for x in pre)))
        top=sorted(out,key=lambda x:-x["d"])[:max(1,n//20+1)]
        print("   slowest %d keys: "%len(top), ["%.0f(%s)"%(x["d"], "I-"+x["first_mid"][0] if x["mid"]>0.5 else "W" if x["before"]>0.5 else "K") for x in top])
        print("   waiting of all keys, ms: others before %.0f, kernel before %.0f, others after it began %.0f (helpers %.0f), kernel after it began %.0f"%(sum(x["before"] for x in out),sum(x["kern_before"] for x in out),sum(x["mid"] for x in out),sum(x["mid_helpers"] for x in out),sum(x["kern_mid"] for x in out)))
