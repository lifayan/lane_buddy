"""v0.9 -> v0.9.1 board edits (2026-11-10 layout review fixes).
usage: python3 v0.9.1_edit.py <v0.9 swim.kicad_pcb> <out swim.kicad_pcb>   (KiCad 7 pcbnew; maze.py next to this file)
"""
import os
sys_path=os.path.dirname(os.path.abspath(__file__))
import sys; sys.path.insert(0,sys_path)
import pcbnew,sys,math
MM=pcbnew.FromMM; mm=pcbnew.ToMM
b=pcbnew.LoadBoard(sys.argv[1])
LAY={'F':pcbnew.F_Cu,'B':pcbnew.B_Cu,'I2':pcbnew.In2_Cu}
def net(n): return b.FindNet(n)
TR=[t for t in b.GetTracks()]
GONE=set()
def rm(t):
    GONE.add(id(t)); b.Remove(t)
def near(a,b_,t=0.02): return abs(a[0]-b_[0])<t and abs(a[1]-b_[1])<t
def P(p): return pcbnew.VECTOR2I(MM(p[0]),MM(p[1]))
def del_seg(n,layer,p1,p2):
    for t in [t for t in TR if id(t) not in GONE]:
        if t.GetClass()=='PCB_TRACK' and t.GetNetname()==n and t.GetLayer()==LAY[layer]:
            s=(mm(t.GetStart().x),mm(t.GetStart().y)); e=(mm(t.GetEnd().x),mm(t.GetEnd().y))
            if (near(s,p1) and near(e,p2)) or (near(s,p2) and near(e,p1)):
                rm(t); return
    raise Exception(('seg not found',n,layer,p1,p2))
def del_net_segs(n,layer=None):
    k=0
    for t in [t for t in TR if id(t) not in GONE]:
        if t.GetClass()=='PCB_TRACK' and t.GetNetname()==n and (layer is None or t.GetLayer()==LAY[layer]): rm(t);k+=1
    return k
def del_via(n,p):
    for t in [t for t in TR if id(t) not in GONE]:
        if t.GetClass()=='PCB_VIA' and t.GetNetname()==n and near((mm(t.GetPosition().x),mm(t.GetPosition().y)),p):
            rm(t); return
    raise Exception(('via not found',n,p))
def seg(n,layer,pts,w):
    for a,c in zip(pts,pts[1:]):
        t=pcbnew.PCB_TRACK(b); t.SetStart(P(a)); t.SetEnd(P(c)); t.SetWidth(MM(w)); t.SetLayer(LAY[layer]); t.SetNet(net(n)); b.Add(t)
def via(n,p):
    v=pcbnew.PCB_VIA(b); v.SetPosition(P(p)); v.SetWidth(MM(0.4)); v.SetDrill(MM(0.2)); v.SetLayerPair(pcbnew.F_Cu,pcbnew.B_Cu); v.SetNet(net(n)); b.Add(v)
def fp(ref): return [f for f in b.GetFootprints() if f.GetReference()==ref][0]
def place(ref,x,y,rot):
    f=fp(ref); f.SetPosition(P((x,y))); f.SetOrientationDegrees(rot)
    for p in f.Pads(): print(' ',ref,p.GetNumber(),p.GetNetname(),round(mm(p.GetPosition().x),3),round(mm(p.GetPosition().y),3))

# ---- fix 3: C8 next to L3 (swap C8/C9 spots, turn L3) ----
place('C9',132.13,106.32,90); place('C8',123.85,101.5,180); place('L3',126.6,101.35,180)
del_net_segs('BUCK2_SW')
del_seg('V3V0','F',(126.775,101.975),(127.025,101.975)); del_via('V3V0',(126.775,101.975))
del_seg('V3V0','I2',(131.075,104.925),(132.475,106.325)); del_via('V3V0',(132.475,106.325)); del_seg('V3V0','F',(132.475,106.325),(132.475,106.675))
del_seg('VSYS','F',(122.675,101.725),(123.725,102.775)); del_seg('VSYS','F',(123.725,102.775),(126.425,102.775))
seg('V3V0','B',[(126.775,101.975),(126.925,102.025)],0.15)
seg('V3V0','F',[(124.625,101.5),(125.875,101.5)],0.3)
seg('V3V0','F',[(125.875,101.9),(125.875,102.875)],0.25); via('V3V0',(125.875,102.875))
seg('VSYS','F',[(131.475,109.225),(131.475,108.0),(131.9,107.5)],0.25)
# ---- fix 4: C16 turned, VSYS pad straight onto U2 pin 4 ----
place('C16',127.65,103.13,180)
del_via('VSYS',(127.075,103.675)); del_seg('VSYS','F',(127.075,103.675),(127.075,103.575))
del_seg('VSYS','B',(128.125,103.675),(127.075,103.675)); del_seg('VSYS','B',(128.425,103.975),(128.125,103.675))
del_seg('VSYS','F',(128.425,104.125),(128.425,103.975))
del_via('GND',(128.225,102.525)); del_seg('GND','F',(128.225,102.625),(128.225,102.525))
seg('VSYS','F',[(128.5,104.35),(128.5,103.975),(128.425,103.5)],0.25)
via('GND',(126.85,102.5)); seg('GND','F',[(126.85,102.5),(126.875,102.9)],0.2)
seg('BUCK2_SW','F',[(128.0,104.35),(128.0,104.1),(127.65,103.75),(127.65,102.4),(127.45,102.05)],0.25)
# ---- fix 2: BUCK1_SW 0.25 wide ----
del_net_segs('BUCK1_SW')
del_seg('GND','F',(129.425,104.125),(129.425,103.725)); del_seg('GND','F',(129.425,105.275),(129.425,103.175))
del_via('GND',(129.425,103.175)); del_via('GND',(129.425,103.725))
via('GND',(129.6,103.1)); via('GND',(129.6,103.6))
seg('GND','F',[(129.425,105.275),(129.425,104.2),(129.55,103.95),(129.6,103.6),(129.6,103.1)],0.1)
seg('BUCK1_SW','F',[(129.05,104.35),(129.12,104.1),(129.12,102.3),(128.9,102.05)],0.25)


# ---- fix 1: FLASH_WP (was a 41 mm loop with 5 vias) ----
import maze
RIP=['SWDCLK']   # SWDCLK fenced U4 pin 3 in on the bottom layer: re-route it too
GNDTRIM=True     # two spare GND stitching vias next to U4 pin 4 / C1 were in the way
for t in [t for t in TR if id(t) not in GONE and t.GetNetname() in ['FLASH_WP']+RIP]: rm(t)
if GNDTRIM:
    for t in [t for t in TR if id(t) not in GONE and t.GetNetname()=='GND']:
        if t.GetClass()=='PCB_VIA': p=t.GetPosition(); pts=[(mm(p.x),mm(p.y))]
        else: pts=[(mm(t.GetStart().x),mm(t.GetStart().y)),(mm(t.GetEnd().x),mm(t.GetEnd().y))]
        if all(109.8<x<111.5 and 107.6<y<109.5 for x,y in pts) and not (t.GetClass()=='PCB_VIA' and near(pts[0],(111.225,107.725))) and not(t.GetClass()=='PCB_VIA' and near(pts[0],(109.925,107.925))) and not(t.GetClass()=='PCB_VIA' and near(pts[0],(111.425,109.375))):
            if t.GetClass()=='PCB_VIA' or t.GetLayer()!=pcbnew.F_Cu or near(pts[0],(110.725,108.125)): rm(t)
def padpos(netname):
    r=[]
    for f in b.GetFootprints():
        for p in f.Pads():
            if p.GetNetname()==netname: r.append((mm(p.GetPosition().x),mm(p.GetPosition().y),'F' if p.IsOnLayer(pcbnew.F_Cu) else 'B',f.GetReference()))
    return r
def do(n,src,dst):
    r=maze.route(b,n,src,dst,(104,102,120,114),eps=0.001)
    if not r: print(n,'NO ROUTE'); return
    L=0
    for l,pts in r[0]:
        if len(pts)>1: seg(n,l,pts,0.1); L+=sum(math.dist(a,c) for a,c in zip(pts,pts[1:]))
    for v in r[1]: via(n,v)
    print(n,'len',round(L,2),'vias',len(r[1]),r)
do('FLASH_WP',(110.9,107.2,'F'),(110.28,109.95,'F'))
for n in RIP:
    pp=padpos(n); print(pp); do(n,pp[0][:3],pp[1][:3])
# ---- fix 5 (2026-11-11, pre-order check): PMIC_IRQ ran 0.175 mm from the +Y board edge -> 0.25 mm ----
del_seg('PMIC_IRQ','F',(108.225,104.175),(112.175,100.225)); del_seg('PMIC_IRQ','F',(112.175,100.225),(119.775,100.225)); del_seg('PMIC_IRQ','F',(119.775,100.225),(123.075,103.525))
seg('PMIC_IRQ','F',[(108.225,104.175),(112.1,100.3),(119.85,100.3),(123.075,103.525)],0.1)
pcbnew.SaveBoard(sys.argv[2],b)
b2=pcbnew.LoadBoard(sys.argv[2]); pcbnew.ZONE_FILLER(b2).Fill(b2.Zones()); pcbnew.SaveBoard(sys.argv[2],b2)
