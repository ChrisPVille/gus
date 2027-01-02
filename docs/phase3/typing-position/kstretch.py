import sys, json, bisect, collections; sys.path.insert(0,"build/w")
import numpy as np
syms=[(int(l.split()[0],16),l.split()[2]) for l in open("build/w/ksyms.txt")]
ad=[s[0] for s in syms]
def sym(pc):
    i=bisect.bisect_right(ad,pc)-1; return syms[i][1]
v,tag,lo,hi,minms=sys.argv[1],sys.argv[2],float(sys.argv[3]),float(sys.argv[4]),float(sys.argv[5])
r=json.load(open("build/w/v/%s/gate2/%s/result.json"%(v,tag))); go=r["go"]-r["epoch"]
dd=np.fromfile("build/w/v/%s/gate2/%s.trace"%(v,tag), dtype=[("t","<u8"),("ka","<u4"),("b","<u4")])
k=(dd["ka"]>>24); P=dd[((k==ord("P"))|(k==ord("Q")))&(dd["t"]>=(go+lo)*8e6)&(dd["t"]<=(go+hi)*8e6)]
t=P["t"].astype(np.int64); sr=P["ka"]&0xFFFF; stopped=(P["ka"]>>24)==ord("Q"); pc=P["b"]
kern=((sr&0x2000)!=0)&~stopped
runs=[]; i=0; n=len(t)
while i<n:
    if kern[i]:
        j=i
        while j+1<n and kern[j+1]: j+=1
        if t[j]-t[i] >= minms*8000: runs.append((i,j))
        i=j+1
    else: i+=1
marks={"ffs_sync_selector","vfs_vnode_iterator_next1","vfs_vnode_iterator_init","_mountlist_iterator_next","ffs_sync","sched_sync","vn_syncer_remove_from_worklist","ffs_itimes","vnis_marker"}
fs={"ffs_fsync","sys_fsync","ffs_full_fsync","vflushbuf","ffs_update","wapbl_vphaswapbl"}
for i,j in runs:
    names=[sym(int(p)) for p in pc[i:j+1]]
    c=collections.Counter(names)
    kind="syncer" if len(marks & set(names))>=2 else ("fsync?" if fs & set(names) else "?")
    print("  at go%+8.2f s  %5.1f ms  %-7s %s"%(t[i]/8e6-go,(t[j]-t[i])/8e3,kind," ".join("%s:%d"%x for x in c.most_common(6))))
