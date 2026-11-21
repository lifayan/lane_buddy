import re,sys,pcbnew,collections
def parse(s):
    tok=re.findall(r'"(?:[^"\\]|\\.)*"|[()]|[^\s()]+',s); st=[[]]
    for t in tok:
        if t=='(': st.append([])
        elif t==')': x=st.pop(); st[-1].append(x)
        else: st[-1].append(t[1:-1] if t.startswith('"') else t)
    return st[0][0]
def kids(n,k): return [c for c in n if isinstance(c,list) and c and c[0]==k]
def load(f):
    t=parse(open(f).read()); comps={}; pins={}
    for c in kids(kids(t,'components')[0],'comp'):
        comps[kids(c,'ref')[0][1]]=(kids(c,'value')[0][1],kids(c,'footprint')[0][1] if kids(c,'footprint') else '')
    for n in kids(kids(t,'nets')[0],'net'):
        name=kids(n,'name')[0][1].lstrip('/')
        for nd in kids(n,'node'): pins[(kids(nd,'ref')[0][1],kids(nd,'pin')[0][1])]=name
    return comps,pins
b=pcbnew.LoadBoard('swim.kicad_pcb')
bc={f.GetReference():(f.GetValue(),str(f.GetFPID().GetUniStringLibId())) for f in b.GetFootprints()}
bp={}
for f in b.GetFootprints():
    for p in f.Pads():
        if p.GetNumber(): bp.setdefault((f.GetReference(),p.GetNumber()),set()).add(p.GetNetname())
for nf in sys.argv[1:]:
    comps,pins=load(nf); print('==',nf,'sch comps',len(comps),'board fps',len(bc),'sch pins',len(pins),'board numbered pads',len(bp))
    print(' only in sch:',sorted(set(comps)-set(bc)),' only on board:',sorted(set(bc)-set(comps)))
    for r in sorted(set(comps)&set(bc)):
        if comps[r]!=bc[r]: print('  differs',r,comps[r],bc[r])
    bad=0
    for k,n in sorted(pins.items()):
        bn=bp.get(k)
        if bn is None: print('  pin missing on board',k,n); bad+=1
        elif bn!={n} and not (n.startswith('unconnected-') and bn=={''}): print('  net mismatch',k,'sch',n,'board',bn); bad+=1
    for k,ns in sorted(bp.items()):
        if k not in pins and ns!={''}: print('  board pad with net but not in sch',k,ns); bad+=1
    unc=[k for k,n in pins.items() if n.startswith('unconnected-')]
    print(' mismatches',bad,' sch no-connect pins',len(unc))
    print(' nets sch',len(set(n for n in pins.values() if not n.startswith('unconnected-'))),'board',len(set(x for s in bp.values() for x in s if x)))
