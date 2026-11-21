"""把孔/孔环碰到自己所连焊盘开窗的过孔挪开（顶面贴片焊盘），避免回流时焊锡流进孔里。
规则：过孔铜边离同网络顶面焊盘开窗 >=0.1mm；其余间距不低于板子的设计规则（铜 0.1、孔到异网络铜 0.2、孔到孔 0.25、板边 0.3）。
连到过孔上的线段端点跟着挪；过孔和焊盘之间补一段顶层短线。挪不动的原样保留并列出。
usage: viafix.py in.kicad_pcb out.kicad_pcb [目标间隙 0.1] [最大位移 0.7] [触发间隙 0.05]"""
import pcbnew,sys,math
from shapely.geometry import box,Point,LineString
MM=pcbnew.FromMM; mm=pcbnew.ToMM
b=pcbnew.LoadBoard(sys.argv[1])
R,H=0.2,0.1; CL=0.105; HCL=0.205; HH=0.255
GAP=float(sys.argv[3]) if len(sys.argv)>3 else 0.1      # 目标：过孔铜边离同网络焊盘开窗
RAD=float(sys.argv[4]) if len(sys.argv)>4 else 0.7      # 最大挪动距离
TH=float(sys.argv[5]) if len(sys.argv)>5 else 0.05      # 小于这个间隙的才挪
board=box(100,100,133,114.5).buffer(-2).buffer(2,resolution=32).buffer(-0.3-R)
LN={pcbnew.F_Cu:'F',pcbnew.In2_Cu:'I2',pcbnew.B_Cu:'B',pcbnew.In1_Cu:'I1'}
pads=[]
for f in b.GetFootprints():
    for p in f.Pads():
        ls={l for l in ('F','B') if p.IsOnLayer(pcbnew.F_Cu if l=='F' else pcbnew.B_Cu)}
        if not ls: continue
        bb=p.GetBoundingBox(); pads.append(dict(ref=f.GetReference(),num=p.GetNumber(),net=p.GetNetname(),ls=ls,box=box(mm(bb.GetLeft()),mm(bb.GetTop()),mm(bb.GetRight()),mm(bb.GetBottom()))))
keep=[]
for z in b.Zones():
    if z.GetIsRuleArea():
        bb=z.GetBoundingBox(); 
        if z.GetDoNotAllowVias() or z.GetDoNotAllowTracks(): keep.append(box(mm(bb.GetLeft())-0.3,mm(bb.GetTop())-0.3,mm(bb.GetRight())+0.3,mm(bb.GetBottom())+0.3))
trk=[];vias=[]
for t in b.GetTracks():
    if t.GetClass()=='PCB_VIA': vias.append(dict(o=t,net=t.GetNetname(),p=(mm(t.GetPosition().x),mm(t.GetPosition().y))))
    else: trk.append(dict(o=t,net=t.GetNetname(),l=LN[t.GetLayer()],a=(mm(t.GetStart().x),mm(t.GetStart().y)),b=(mm(t.GetEnd().x),mm(t.GetEnd().y)),w=mm(t.GetWidth())))
def seg_ok(net,l,a,c,w,skip=()):
    if math.dist(a,c)<1e-6: return True
    ln=LineString([a,c])
    for p in pads:
        if p['net']!=net and l in p['ls'] and p['box'].distance(ln)<w/2+CL: return False
    for t in trk:
        if t['net']!=net and t['l']==l and t not in skip and LineString([t['a'],t['b']]).distance(ln)<w/2+t['w']/2+CL: return False
    for v in vias:
        if v['net']!=net and v not in skip and Point(v['p']).distance(ln)<w/2+max(R+CL,H+HCL): return False
    for k in keep:
        if k.intersects(ln): return False
    return True
def via_ok(net,q,me):
    pt=Point(q)
    if not board.contains(pt): return False
    for k in keep:
        if k.contains(pt): return False
    for p in pads:
        d=p['box'].distance(pt)
        if p['net']!=net:
            if d<max(R+CL,H+HCL): return False
        elif 'F' in p['ls'] and d<R+GAP: return False
    for t in trk:
        if t['net']!=net and t['l'] in('F','I2','B') and LineString([t['a'],t['b']]).distance(pt)<t['w']/2+max(R+CL,H+HCL): return False
    for v in vias:
        if v is me: continue
        d=math.dist(v['p'],q)
        if d<2*H+HH: return False
        if v['net']!=net and d<R+max(R+CL,H+HCL): return False
    return True
def touching(v):
    out=[]
    for p in pads:
        if p['net']==v['net'] and 'F' in p['ls']:
            d=p['box'].distance(Point(v['p']))
            if d<R+TH: out.append((d,p))
    return out
# 这两个孔上的线端不在孔心，挪了会断线，保持原位
EXCL=[(105.475,109.775),(106.075,104.625)]
todo=[v for v in vias if touching(v) and not any(math.dist(v['p'],e)<0.03 for e in EXCL)]
print('需要挪的过孔',len(todo))
moved=[];stuck=[]
cand=sorted([(i*0.025,j*0.025) for i in range(-60,61) for j in range(-60,61) if 0<math.hypot(i,j)*0.025<=RAD],key=lambda d:math.hypot(*d))
for v in todo:
    tp=touching(v); old=v['p']; att=[t for t in trk if t['net']==v['net'] and (math.dist(t['a'],old)<0.02 or math.dist(t['b'],old)<0.02)]
    done=False
    for dx,dy in cand:
        q=(round(old[0]+dx,3),round(old[1]+dy,3))
        if not via_ok(v['net'],q,v): continue
        ok=True; new=[]
        for t in att:
            a,c=(q,t['b']) if math.dist(t['a'],old)<0.02 else (t['a'],q)
            if not seg_ok(t['net'],t['l'],a,c,t['w'],skip=(t,)): ok=False;break
            new.append((t,a,c))
        if not ok: continue
        # 到每个原来碰着的焊盘补一段顶层线（已有线连着就不补）
        add=[]
        for d,p in tp:
            inner=p['box'].buffer(-0.06) if min(p['box'].bounds[2]-p['box'].bounds[0],p['box'].bounds[3]-p['box'].bounds[1])>0.16 else p['box'].centroid
            if any(t['l']=='F' and (p['box'].contains(Point(a)) or p['box'].contains(Point(c))) for t,a,c in new): continue
            from shapely.ops import nearest_points
            e=nearest_points(inner,Point(q))[0]; e=(round(e.x,3),round(e.y,3))
            w=0.15 if v['net']=='GND' and min(p['box'].bounds[2]-p['box'].bounds[0],p['box'].bounds[3]-p['box'].bounds[1])>=0.25 else 0.1
            if not seg_ok(v['net'],'F',q,e,w): ok=False;break
            add.append((q,e,w))
        if not ok: continue
        v['o'].SetPosition(pcbnew.VECTOR2I(MM(q[0]),MM(q[1]))); v['p']=q
        for t,a,c in new:
            t['o'].SetStart(pcbnew.VECTOR2I(MM(a[0]),MM(a[1]))); t['o'].SetEnd(pcbnew.VECTOR2I(MM(c[0]),MM(c[1]))); t['a'],t['b']=a,c
        for a,e,w in add:
            n=pcbnew.PCB_TRACK(b); n.SetStart(pcbnew.VECTOR2I(MM(a[0]),MM(a[1]))); n.SetEnd(pcbnew.VECTOR2I(MM(e[0]),MM(e[1]))); n.SetWidth(MM(w)); n.SetLayer(pcbnew.F_Cu); n.SetNet(b.FindNet(v['net'])); b.Add(n)
            trk.append(dict(o=n,net=v['net'],l='F',a=a,b=e,w=w))
        moved.append((v['net'],old,q,[p['ref']+'-'+p['num'] for d,p in tp])); done=True; break
    if not done: stuck.append((v['net'],old,[p['ref']+'-'+p['num'] for d,p in tp]))
print('挪开',len(moved),'挪不动',len(stuck))
for m in moved: print('  moved',m[0],[round(x-100,3) for x in m[1]],'->',[round(x-100,3) for x in m[2]],m[3],'位移',round(math.dist(m[1],m[2]),3))
for s in stuck: print('  STUCK',s[0],[round(x-100,3) for x in s[1]],s[2])
pcbnew.SaveBoard(sys.argv[2],b)
b2=pcbnew.LoadBoard(sys.argv[2]); pcbnew.ZONE_FILLER(b2).Fill(b2.Zones()); pcbnew.SaveBoard(sys.argv[2],b2)
