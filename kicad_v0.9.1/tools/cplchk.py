import pcbnew,csv,io
mm=pcbnew.ToMM
J='/mnt/project-files/测试版设计/PCB/jlc/v0.9.1/'
b=pcbnew.LoadBoard('prj/swim.kicad_pcb')
fps={f.GetReference():f for f in b.GetFootprints()}
bom=list(csv.DictReader(io.open(J+'swim_BOM_JLC_v0.9.1.csv',encoding='utf-8-sig')))
cpl=list(csv.DictReader(io.open(J+'swim_CPL_JLC_v0.9.1.csv',encoding='utf-8-sig')))
bomref={r.strip():row for row in bom for r in row['Designator'].split(',')}
cplref={r['Designator']:r for r in cpl}
print('BOM rows',len(bom),'BOM refs',len(bomref),'CPL rows',len(cplref))
print('in BOM not CPL',sorted(set(bomref)-set(cplref)),'in CPL not BOM',sorted(set(cplref)-set(bomref)))
print('board parts not in CPL:',[(r,fps[r].GetValue()) for r in sorted(set(fps)-set(cplref))])
n=0
for r,row in cplref.items():
    f=fps[r]; x=float(row['Mid X'][:-2]); y=float(row['Mid Y'][:-2])
    ok=abs(x-mm(f.GetPosition().x))<1e-3 and abs(-y-mm(f.GetPosition().y))<1e-3 and int(row['Rotation'])==int(round(f.GetOrientationDegrees()))%360 and (row['Layer']=='Top')==(not f.IsFlipped())
    n+=ok
    if not ok: print('CPL mismatch',r,row)
print('CPL rows matching board',n)
for r,row in bomref.items():
    fpn=str(fps[r].GetFPID().GetLibItemName())
    if fpn!=row['Footprint']: print('BOM footprint differs',r,row['Footprint'],fpn)
    v=fps[r].GetValue()
    if v.split()[0].lower().rstrip('rf') not in row['Comment'].lower(): print('  value vs BOM:',r,'| board:',v,'| BOM:',row['Comment'][:60])
print('--- polarised parts')
for r in ['D1','D2','D3','D4','D5','Q1','U1','U2','U3','U4','J4']:
    f=fps[r]; ps=[p for p in f.Pads() if p.GetNumber() in ('1','2','3')]
    print(r,f.GetValue(),str(f.GetFPID().GetLibItemName()),'rot',f.GetOrientationDegrees(),[(p.GetNumber(),p.GetNetname(),round(mm(p.GetPosition().x)-100,2),round(mm(p.GetPosition().y)-100,2)) for p in ps][:3])
