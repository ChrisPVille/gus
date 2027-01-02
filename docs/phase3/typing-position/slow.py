import sys, json, collections; sys.path.insert(0,"build/w")
from tr2 import TL
v,tag,ph,ntop=sys.argv[1],sys.argv[2],sys.argv[3],int(sys.argv[4])
r=json.load(open("build/w/v/%s/gate2/%s/result.json"%(v,tag)))
raw=r["echo"][ph]["raw"]
t0=int(raw[0][0]*8e6)-8000000; t1=int(raw[-1][0]*8e6)+16000000
tl=TL("build/w/v/%s/gate2/%s.trace"%(v,tag), t0, t1)
tot=tl.account(int(raw[0][0]*8e6), int(raw[-1][0]*8e6))
W=4
def cat(s):
    if s in ("irq","kt","kx"): return "kernel threads, interrupts"
    if s=="idle": return "idle"
    c=int(s[1:].split(":")[0]); who="Write" if c==W else "others"
    if s[0]=="u": return who+" user"
    if s.endswith("fsync"): return who+" fsync"
    return who+" calls"
T=collections.Counter()
for s,c in tot.items(): T[cat(s)]+=c
print(v,tag,ph,"| whole phase, ms:",{k:round(c/8e3) for k,c in T.most_common()})
print("   by context:",{k:round(c/8e3) for k,c in sorted(tot.items(), key=lambda x:-x[1])[:16]})
fs=[(a,b,c) for a,b,c,n in tl.sys if n==95]
print("   fsyncs: %d, ms:"%len(fs), sorted(round((b-a)/8e3) for a,b,c in fs))
lat=sorted(raw,key=lambda x:-x[1])
print("   keys %d, median %.0f, p95 %.0f"%(len(raw), sorted(d for t,d in raw)[len(raw)//2]*1e3, sorted(d for t,d in raw)[min(int(len(raw)*.95),len(raw)-1)]*1e3))
S=collections.Counter()
for t,d in lat[:ntop]:
    a=int(round(t*8e6)); b=int(round((t+d)*8e6)); acc=collections.Counter()
    for s,c in tl.account(a,b).items(): acc[cat(s)]+=c
    # what was running when the key came
    import bisect
    i=bisect.bisect_right(tl.st_t,a)-1
    S.update(acc)
    print("     %5.1f ms, came during %-16s:"%(d*1e3, tl.st_s[i]), {k:round(c/8e3,1) for k,c in acc.most_common()})
print("   sum over these keys:",{k:round(c/8e3) for k,c in S.most_common()})
