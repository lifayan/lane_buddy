# J4 (Hirose FH34SRJ-10S-0.5SH) 封装修正：固定脚 MP 焊盘位置按规格书第 4 页
# 规格书：信号焊盘外端到固定脚焊盘外端总跨度 3.3mm（不是两排之间的间隙 3.3），
# 所以两排中心距 = 3.3 - 0.8 = 2.5mm；原封装画成 4.1mm，固定脚会焊不上。
# 信号焊盘不动，MP 焊盘往信号侧挪 1.6mm；外形框同步改（本体实际比原图靠信号侧 0.9mm）。
# 用法: python3 j4fix.py in.kicad_pcb out.kicad_pcb
import pcbnew,sys
MM=pcbnew.FromMM; mm=pcbnew.ToMM
b=pcbnew.LoadBoard(sys.argv[1]); f=b.FindFootprintByReference('J4')
D=MM(1.6)
f.SetDescription('Hirose FH34SRJ-10S-0.5SH(50) 0.5mm 10P back-flip, top+bottom contact, 1.0mm high; pads per Hirose p.4 (signal-to-MP centre 2.5mm, fixed 2026-11-11); tails -Y, FPC enters +Y; contact 1 at +X')
for p in f.Pads():
    if p.GetNumber()=='MP':
        q=p.GetPosition(); p.SetPosition(pcbnew.VECTOR2I(q.x-D,q.y)); p.SetLocalCoord()
# 板上 J4 转 90°：封装本地 -Y（信号脚）= 板 -X。信号焊盘中心 x=119.8
for g in f.GraphicalItems():
    if g.GetClass()=='FP_TEXT': continue
    if g.GetLayerName()=='F.Fab': x0,x1,y0,y1=119.8-0.4-0.39,119.8+3.05,103.75,110.75
    elif g.GetLayerName()=='F.Courtyard': x0,x1,y0,y1=119.8-0.4-0.6,119.8+3.25,103.55,110.95
    else: continue
    R=lambda v:MM(round(v,3))
    g.SetStart(pcbnew.VECTOR2I(R(x0),R(y1))); g.SetEnd(pcbnew.VECTOR2I(R(x1),R(y0))); g.SetLocalCoord()
pcbnew.ZONE_FILLER(b).Fill(b.Zones()); b.Save(sys.argv[2])
