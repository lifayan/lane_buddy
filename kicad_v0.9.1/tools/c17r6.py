"""C17/R6 挪位。usage: c17r6.py in.kicad_pcb out.kicad_pcb（先跑 j4fix.py，后跑 silk.py）"""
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
# ---- 2026-11-12：C17、R6 挪出屏排线补强板下面（排线宽 5.5，KiCad y 4.5–10.0；补强板底面离板面约 0.14） ----
# C17（VIO 100nF）→ (24.3, 4.0) 横放转 180，1 脚 VIO 在右；R6（VSET2 150k）→ (24.3, 2.9) 转 180，1 脚 VSET2 在右
place('C17',124.3,104.0,180); place('R6',124.3,102.9,180)
# 原 C17 焊盘上汇合的两段 VIO 线改成直接相连
del_seg('VIO','F',(124.275,106.825),(124.575,106.825)); del_seg('VIO','F',(124.375,107.375),(124.525,107.225))
seg('VIO','F',[(124.275,106.825),(124.375,107.375)],0.15)
# 原焊盘留下的短线
del_seg('GND','F',(124.575,106.175),(124.525,106.125)); del_seg('GND','F',(124.525,108.525),(124.375,108.525))
del_seg('VSET2','F',(124.875,108.825),(125.375,108.825))
# C17 VIO：顶层沿 U2 左侧下来接到原 VIO 过孔
seg('VIO','F',[(124.62,104.0),(124.95,104.33),(124.95,106.4),(125.275,106.72)],0.15)
import maze
# 终点过孔放在原 R6 位置（离 U2 第 16 脚焊盘 0.22），不压焊盘
via('VSET2',(124.95,108.825)); seg('VSET2','F',[(124.95,108.825),(125.45,108.8)],0.1)
# 起点过孔离 R6 焊盘 0.15，不压焊盘
via('VSET2',(125.2,102.75)); seg('VSET2','F',[(124.62,102.9),(125.05,102.9),(125.2,102.75)],0.1)
r=maze.route(b,'VSET2',(125.2,102.75,'I2'),(124.95,108.825,'B'),(122.5,102.5,127.5,111.5),eps=0.001)
assert r,'VSET2 no route'
L=0
for l,pts in r[0]:
    if len(pts)>1: seg('VSET2',l,pts,0.1); L+=sum(math.dist(a,c) for a,c in zip(pts,pts[1:]))
for v in r[1]: via('VSET2',v)
print('VSET2 len',round(L,2),'vias',len(r[1]),r)
pcbnew.SaveBoard(sys.argv[2],b)
b2=pcbnew.LoadBoard(sys.argv[2]); pcbnew.ZONE_FILLER(b2).Fill(b2.Zones()); pcbnew.SaveBoard(sys.argv[2],b2)
