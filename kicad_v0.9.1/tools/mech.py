import pcbnew,numpy as np,trimesh,warnings,sys
warnings.filterwarnings('ignore')
mm=pcbnew.ToMM
E='/mnt/project-files/测试版设计/外壳/夏普屏测试壳_s5d/'
sh=trimesh.load(E+'外壳.stl'); cv=trimesh.load(E+'盖板.stl')
print('shell watertight',sh.is_watertight,'cover watertight',cv.is_watertight,'shell bounds',sh.bounds.round(2).tolist(),'cover',cv.bounds.round(2).tolist())
H={'C_0201_0603Metric':0.33,'R_0201_0603Metric':0.26,'C_0402_1005Metric':0.55,'R_0402_1005Metric':0.40,'C_0603_1608Metric':0.90,'L_0603_1608Metric':0.95,
   'L_Murata_DFE201610P':1.0,'D_SOD-523':0.65,'D_SOD-882':0.50,'LED_0402_1005Metric':0.45,'SOT-883':0.50,'Hirose_FH34SRJ-10S-0.5SH':1.0,
   'Raytac_AN54LV-15':1.5,'QFN-32-1EP_5x5mm_P0.5mm_EP3.45x3.45mm':0.85,'LGA-14_3x2.5mm_P0.5mm_LayoutBorder3x4y':0.86,'WSON-8-1EP_4x4mm_P0.8mm_EP2.6x3mm':0.60,
   'Crystal_SMD_2012-2Pin_2.0x1.2mm':0.60}
ZT=5.9
def comps(path):
    b=pcbnew.LoadBoard(path); out={}
    for f in b.GetFootprints():
        if f.IsFlipped(): continue
        n=str(f.GetFPID().GetLibItemName())
        if f.GetValue()=='DNP': continue
        bb=f.GetCourtyard(pcbnew.F_CrtYd).BBox()
        if bb.GetWidth()==0:
            bb=f.GetBoundingBox(False,False)
        m=0.15 if n!='Raytac_AN54LV-15' else 0.0   # courtyard is ~0.15-0.25 outside the body
        x0,x1=mm(bb.GetLeft())-116.5+m,mm(bb.GetRight())-116.5-m; y0,y1=107.25-mm(bb.GetBottom())+m,107.25-mm(bb.GetTop())-m
        out[f.GetReference()]=(x0,x1,y0,y1,ZT,ZT+H[n],n)
    return out
from shapely.geometry import box as sbox
from shapely.ops import unary_union
_cache={}
from shapely.geometry import LineString,Point
from shapely.ops import polygonize
def sect(mesh,z):
    k=(id(mesh),round(z,3))
    if k in _cache: return _cache[k]
    T=mesh.triangles; zz=T[:,:,2]-z
    m=(zz.min(1)<0)&(zz.max(1)>0); T=T[m]; zz=zz[m]
    segs=[]
    for t,d in zip(T,zz):
        pts=[]
        for i in range(3):
            j=(i+1)%3
            if (d[i]<0)!=(d[j]<0):
                f=d[i]/(d[i]-d[j]); pts.append((round(t[i,0]+f*(t[j,0]-t[i,0]),5),round(t[i,1]+f*(t[j,1]-t[i,1]),5)))
        if len(pts)==2 and pts[0]!=pts[1]: segs.append(pts)
    if not segs: _cache[k]=None; return None
    S=np.array(segs)
    faces=list(polygonize(unary_union([LineString(p) for p in segs])))
    keep=[]
    for f in faces:
        p=f.representative_point(); x,y=p.x,p.y+1.2345e-4
        y1=S[:,0,1]; y2=S[:,1,1]; x1=S[:,0,0]; x2=S[:,1,0]
        c=(y1>y)!=(y2>y); xi=x1[c]+(y-y1[c])*(x2[c]-x1[c])/(y2[c]-y1[c])
        if (xi>x).sum()%2==1: keep.append(f)
    _cache[k]=unary_union(keep) if keep else None
    return _cache[k]
def inter(mesh,bx,step=0.1):
    x0,x1,y0,y1,z0,z1=bx[:6]; r=sbox(x0,y0,x1,y1); v=0
    for z in np.arange(z0+step/2,z1,step):
        u=sect(mesh,z)
        if u is not None: v+=u.intersection(r).area*step
    return v
new=comps('prj/swim.kicad_pcb'); old=comps('/mnt/project-files/测试版设计/PCB/kicad_v0.9/swim.kicad_pcb')
extra={'PCB 33x14.5 (box, corners not rounded)':(-16.5+2,16.5-2,-7.25,7.25,5.3,5.9),'PCB ends':(-16.5,16.5,-7.25+2,7.25-2,5.3,5.9),'电池 401225':(-13.1,11.9,-6,6,1.2,5.2),'长条马达':(12.4,16.4,-5.5,5.5,1.05,4.05),
       '夏普屏玻璃':(-16.4,15.6,-7.0,7.0,7.5,8.355),'屏排线折弯':(15.6,16.45,-4.74,4.74,6.3,7.85),'J3/M1 焊点':(12.0,15.2,-1.7,1.7,4.6,5.3)}
print('--- interference with shell / cover (mm^3), v0.9.1')
tot=0
for k,bx in list(new.items())+list(extra.items()):
    a=inter(sh,bx); c=inter(cv,bx); tot+=a+c
    if a>1e-4 or c>1e-4: print('  HIT',k,round(a,4),round(c,4),[round(v,2) for v in bx[:6]])
print('total',round(tot,4))
print('--- clearance: boxes grown 0.15 in XY')
for k,bx in new.items():
    g=(bx[0]-.15,bx[1]+.15,bx[2]-.15,bx[3]+.15,bx[4],bx[5]); a=inter(sh,g)+inter(cv,g)
    if a>1e-4: print('  NEAR',k,round(a,4),[round(v,2) for v in bx[:6]])
print('--- tallest under screen (screen bottom Z7.5, limit 1.5):',sorted(((round(v[5]-ZT,2),k) for k,v in new.items()),reverse=True)[:5])
band=(7.25,16.5,-4.75,4.75)
print('--- parts in FPC band X7.25..16.5 |Y|<=4.75 (limit 0.9):')
for nm,cs in (('v0.9',old),('v0.9.1',new)):
    l=[(k,round(v[5]-ZT,2)) for k,v in cs.items() if v[1]>band[0] and v[0]<band[1] and v[3]>band[2] and v[2]<band[3]]
    print('  ',nm,sorted(l)); print('   over 0.9:',[x for x in l if x[1]>0.9])
print('--- parts reaching X>=15.6 inside the band (FPC fold zone):')
for nm,cs in (('v0.9',old),('v0.9.1',new)):
    print('  ',nm,sorted((k,[round(t,2) for t in v[:4]],round(v[5]-ZT,2)) for k,v in cs.items() if v[1]>15.6 and v[3]>-4.75 and v[2]<4.75))
print('--- moved parts:')
for k in ('C8','C9','C16','L3'): print('  ',k,'old',[round(t,2) for t in old[k][:4]],'new',[round(t,2) for t in new[k][:4]])
# distance of top parts to board edge (support / cover press area): min margin
print('--- parts within 0.6 of board edge:',[(k,round(min(v[0]+16.5,16.5-v[1],v[2]+7.25,7.25-v[3]),2)) for k,v in new.items() if min(v[0]+16.5,16.5-v[1],v[2]+7.25,7.25-v[3])<0.6])
print('   same for v0.9:',[(k,round(min(v[0]+16.5,16.5-v[1],v[2]+7.25,7.25-v[3]),2)) for k,v in old.items() if min(v[0]+16.5,16.5-v[1],v[2]+7.25,7.25-v[3])<0.6])
