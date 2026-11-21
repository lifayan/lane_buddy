import pcbnew,re,collections,sys
MM=pcbnew.FromMM
b=pcbnew.LoadBoard('prj/swim.kicad_pcb')
ds=b.GetDesignSettings()
ds.m_MinClearance=MM(0.3); ds.m_CopperEdgeClearance=MM(0.6); ds.m_HoleClearance=MM(0.45); ds.m_HoleToHoleMin=MM(0.6)
ds.m_ViasMinAnnularWidth=MM(0.2); ds.m_TrackMinWidth=MM(0.3); ds.m_ViasMinSize=MM(0.6); ds.m_MinThroughDrill=MM(0.4)
try: ds.m_MinSilkTextHeight=0
except Exception as e: pass
nc=ds.m_NetSettings.m_DefaultNetClass; nc.SetClearance(MM(0.3))
pcbnew.WriteDRCReport(b,'mins.rpt',pcbnew.EDA_UNITS_MILLIMETRES,True)
t=open('mins.rpt').read()
blocks=re.split(r'\n(?=\[)',t)
res=collections.defaultdict(list)
for bl in blocks:
    m=re.match(r'\[(\w+)\]: (.*?)\n',bl)
    if not m: continue
    a=re.search(r'actual (-?[\d.]+) mm',bl)
    items=re.findall(r'@\(([\d.]+) mm, ([\d.]+) mm\): (.*)',bl)
    if a: res[m.group(1)].append((float(a.group(1)),items))
for k,v in res.items():
    v.sort(key=lambda x:x[0]); print(k,len(v),'min',v[0][0])
    c=collections.Counter(round(x[0],3) for x in v); print('   hist',sorted(c.items())[:8])
    for x in v[:4]: print('   ',x[0],[(i[0],i[1],i[2][:60]) for i in x[1]])
