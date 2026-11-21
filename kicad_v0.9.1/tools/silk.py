# v0.9.1 丝印整理：按嘉立创字符工艺（字高>=1.0mm，线宽>=0.15mm，距焊盘>=0.15mm）
# 用法: python3 silk.py in.kicad_pcb out.kicad_pcb
import pcbnew,sys,math
from shapely.geometry import box,Point,Polygon
from shapely.ops import unary_union
from shapely import affinity
mm=pcbnew.ToMM; MM=pcbnew.FromMM
b=pcbnew.LoadBoard(sys.argv[1])
H,W,T=1.0,0.8,0.15          # 字高/字宽/线宽
PADCL=0.18; EDGE=0.3; GAP=0.12
VP=lambda x,y: pcbnew.VECTOR2I(MM(x),MM(y))
def bbox2box(bb,g=0): return box(mm(bb.GetLeft())-g,mm(bb.GetTop())-g,mm(bb.GetRight())+g,mm(bb.GetBottom())+g)
# 板框（圆角矩形 33x14.5 R2，原点 100,100）
board=box(100,100,133,114.5).buffer(-2).buffer(2,resolution=32)
inner=board.buffer(-EDGE)
FS,BS,FF=b.GetLayerID('F.Silkscreen'),b.GetLayerID('B.Silkscreen'),b.GetLayerID('F.Fab')
def padshape(p,g):
    bb=p.GetBoundingBox(); return bbox2box(bb,g)
obs={FS:[],BS:[]}      # 硬障碍：焊盘开窗、已有丝印
body={FS:[],BS:[]}     # 元件本体（courtyard）
for f in b.GetFootprints():
    side=BS if f.IsFlipped() else FS
    for p in f.Pads():
        if p.IsOnLayer(pcbnew.F_Mask): obs[FS].append(padshape(p,PADCL))
        if p.IsOnLayer(pcbnew.B_Mask): obs[BS].append(padshape(p,PADCL))
    cy=[g for g in f.GraphicalItems() if g.GetLayerName() in('F.Courtyard','B.Courtyard')]
    if cy:
        bb=cy[0].GetBoundingBox()
        for g in cy[1:]: bb.Merge(g.GetBoundingBox())
        body[side].append((f.GetReference(),bbox2box(bb,-0.02)))
    else:
        bb=None
        for p in f.Pads():
            if bb is None: bb=p.GetBoundingBox()
            else: bb.Merge(p.GetBoundingBox())
        body[side].append((f.GetReference(),bbox2box(bb,0.05)))
    # 封装自带丝印：加粗到 0.15；删掉压焊盘/出板边/互相重叠的几段
    ref=f.GetReference()
    for g in f.GraphicalItems():
        if g.GetLayer() in (FS,BS) and g.GetClass()!='FP_TEXT':
            bb=g.GetBoundingBox(); L,Tp,R,B=[mm(v)-100 for v in (bb.GetLeft(),bb.GetTop(),bb.GetRight(),bb.GetBottom())]
            if (ref=='U4' and g.GetShape()==pcbnew.SHAPE_T_POLY) or (ref=='C13' and L>30.0) or ref=='D1':
                g.SetLayer(FF); continue        # 挪到 F.Fab 不印： U4 三角压 L1 焊盘；C13 右线压 D3 圆点；D1 框线贴板角（改用圆点标阴极）
            if 0<mm(g.GetWidth())<T: g.SetWidth(MM(T))
            obs[g.GetLayer()].append(bbox2box(g.GetBoundingBox(),GAP))
def textbox(cx,cy,n,rot,w=W):
    wd=n*w*0.93+0.05; ht=H+0.1      # KiCad 线字体字符步进约 0.93*字宽
    bx=box(cx-wd/2,cy-ht/2,cx+wd/2,cy+ht/2)
    return affinity.rotate(bx,rot,origin=(cx,cy)) if rot else bx
def free(shape,layer,own=None,allow_body=False):
    if not inner.contains(shape): return False
    for o in obs[layer]:
        if o.intersects(shape): return False
    if not allow_body:
        for r,o in body[layer]:
            if o.intersects(shape): return False
    return True
def style(t,layer,rot=0,w=W):
    t.SetLayer(layer); t.SetVisible(True)
    t.SetTextSize(pcbnew.VECTOR2I(MM(w),MM(H))); t.SetTextThickness(MM(T))
    t.SetTextAngle(pcbnew.EDA_ANGLE(rot,pcbnew.DEGREES_T)); t.SetKeepUpright(True)
    t.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_CENTER); t.SetVertJustify(pcbnew.GR_TEXT_V_ALIGN_CENTER)
    if layer==BS: t.SetMirrored(True)
bodyd=dict(body[FS])
# ---------- 1 脚标记（U1 模块、J4 FPC 座）----------
NOM={'U4':box(111,104.8,115,108.8),'D1':box(130.9,112.4,131.7,113.6)}   # 实际本体，库里 courtyard 偏大
for ref in ('U1','J4','U4','D1'):   # 圆点 = 1 脚（D1 为阴极）
    f=b.FindFootprintByReference(ref); p=[p for p in f.Pads() if p.GetNumber()=='1'][0]
    pp=p.GetPosition(); px,py=mm(pp.x),mm(pp.y); done=False
    for d in [0.45+i*0.05 for i in range(22)]:
        for a in range(0,360,5):
            qx,qy=px+d*math.cos(math.radians(a)),py+d*math.sin(math.radians(a))
            s=Point(qx,qy).buffer(0.26)
            if free(s,FS) or (ref in NOM and free(s,FS,allow_body=True) and not NOM[ref].intersects(s)):
                c=pcbnew.PCB_SHAPE(b); c.SetShape(pcbnew.SHAPE_T_CIRCLE); c.SetLayer(FS); c.SetFilled(True); c.SetWidth(MM(T))
                c.SetStart(VP(qx,qy)); c.SetEnd(VP(qx+0.15,qy)); b.Add(c); obs[FS].append(s.buffer(GAP)); done=True
                print('pin1',ref,'pad',round(px-100,2),round(py-100,2),'dot',round(qx-100,2),round(qy-100,2)); break
        if done: break
    if not done: print('pin1',ref,'NOT PLACED')
# ---------- 顶面位号 ----------
bodyd=dict(body[FS])
prio=lambda r:(0 if r[0] in 'UJ' else 1 if r[0] in 'DQYL' else 2, r)
top=sorted([f for f in b.GetFootprints() if not f.IsFlipped()],key=lambda f:prio(f.GetReference()))
shown=[]; hidden=[]
for f in top:
    ref=f.GetReference(); t=f.Reference(); bx=bodyd[ref]; x0,y0,x1,y1=bx.bounds; cx,cy=(x0+x1)/2,(y0+y1)/2
    best=None
    for d in [i*0.1 for i in range(0,7)]:
        for rot in (0,90):
            n=len(ref); wd=n*W*0.93+0.05; ht=H+0.1
            hw,hh=(wd/2,ht/2) if rot==0 else (ht/2,wd/2)
            cands=[]
            for k in [i*0.2 for i in range(-12,13)]:
                cands+=[(cx+k,y0-GAP-hh-d),(cx+k,y1+GAP+hh+d),(x0-GAP-hw-d,cy+k),(x1+GAP+hw+d,cy+k)]
            cands.sort(key=lambda p:(p[0]-cx)**2+(p[1]-cy)**2)
            for px,py in cands:
                s=textbox(px,py,n,rot)
                if free(s,FS) and all(o.distance(s)>bx.distance(s)+0.1 for r,o in body[FS] if r!=ref):
                    best=(px,py,rot,s); break
            if best: break
        if best: break
    if best:
        px,py,rot,s=best; style(t,FS,rot-f.GetOrientationDegrees()); t.SetPosition(VP(px,py)); obs[FS].append(s.buffer(GAP)); shown.append(ref)
    else:
        # 放不下：位号改到 F.Fab（装配图用），不印在板上
        t.SetLayer(FF); t.SetVisible(True); t.SetTextSize(pcbnew.VECTOR2I(MM(0.4),MM(0.4))); t.SetTextThickness(MM(0.06))
        t.SetPosition(VP(cx,cy)); hidden.append(ref)
# 底面封装位号全部不印（J2 用板级文字另标）
for f in b.GetFootprints():
    if f.IsFlipped():
        t=f.Reference(); t.SetLayer(b.GetLayerID('B.Fab')); t.SetVisible(True); t.SetTextSize(pcbnew.VECTOR2I(MM(0.4),MM(0.4))); t.SetTextThickness(MM(0.06))
# 型号与 BOM 对齐
b.FindFootprintByReference('Q1').SetValue('PMZ290UNE2YL'); b.FindFootprintByReference('D1').SetValue('RB521S30T1G')
# ---------- 底面文字 ----------
for d in list(b.GetDrawings()):
    if d.GetClass()=='PCB_TEXT' and d.GetLayer()==BS: b.Remove(d)
def btext(s,x,y,rot=0,w=W):
    t=pcbnew.PCB_TEXT(b); t.SetText(s); style(t,BS,rot,w); t.SetPosition(VP(100+x,100+y)); b.Add(t)
    sh=textbox(100+x,100+y,len(s),rot,w)
    ok=free(sh,BS,allow_body=True); obs[BS].append(sh.buffer(GAP)); print('btext',s,x,y,'ok' if ok else 'COLLIDE')
tp=[('DIO','CLK','RST','VIO','GND','BTN'),('BAT','VBUS','TX','RX','3V0','GND')]
for i in range(6):
    btext(tp[0][i],9.0+2.54*i,4.50,w=0.7)
    btext(tp[1][i],9.0+2.54*i,10.00,w=0.7 if len(tp[1][i])<4 else 0.62)
for s,x,y in (('B-',28.9,4.55),('M-',31.3,4.55),('B+',28.9,9.95),('M+',31.3,9.95)): btext(s,x,y)
btext('J2',12.9,13.6)
btext('SWIM v0.9.1',4.6,12.6)
btext('2026-11',4.6,1.9)
print('shown',len(shown),shown); print('hidden',len(hidden),hidden)
pcbnew.ZONE_FILLER(b).Fill(b.Zones())
b.Save(sys.argv[2])
