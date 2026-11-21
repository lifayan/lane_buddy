import pcbnew,sys,math,warnings
warnings.filterwarnings('ignore')
from shapely.geometry import Polygon,LineString,box
mm=pcbnew.ToMM
def load(path):
    b=pcbnew.LoadBoard(path); res=[]
    for z in b.Zones():
        if z.GetIsRuleArea() or not z.IsOnLayer(pcbnew.In1_Cu): continue
        ps=z.GetFilledPolysList(pcbnew.In1_Cu)
        for i in range(ps.OutlineCount()):
            o=ps.Outline(i); ext=[(mm(o.CPoint(k).x),mm(o.CPoint(k).y)) for k in range(o.PointCount())]
            holes=[]
            for h in range(ps.HoleCount(i)):
                hh=ps.Hole(i,h); holes.append([(mm(hh.CPoint(k).x),mm(hh.CPoint(k).y)) for k in range(hh.PointCount())])
            import shapely
            from shapely.ops import unary_union
            g=shapely.make_valid(Polygon(ext,holes)); g=unary_union([x for x in getattr(g,'geoms',[g]) if x.geom_type in('Polygon','MultiPolygon')]).buffer(1e-4).buffer(-1e-4)
            res.extend(list(getattr(g,'geoms',[g])))
    return b,res
for path,name in ((sys.argv[1],'v0.9'),(sys.argv[2],'v0.9.1')):
    b,polys=load(path)
    print('==',name,'In1 GND islands:',len(polys),'areas',[round(p.area,1) for p in polys],'board area ~',round(33*14.5-(4-math.pi)*4,1))
    main=max(polys,key=lambda p:p.area)
    hs=[Polygon(h) for h in main.interiors]
    single=math.pi*0.35**2
    big=sorted([h for h in hs if h.area>single*1.6],key=lambda h:-h.area)
    print('  holes',len(hs),'single-via antipad area',round(single,3),'merged holes (>1.6x):',len(big))
    for h in big[:12]:
        x0,y0,x1,y1=h.bounds; mr=h.minimum_rotated_rectangle; c=list(mr.exterior.coords); e=sorted([math.dist(c[0],c[1]),math.dist(c[1],c[2])])
        # tracks on F / In2 crossing this hole (their return path is cut)
        cross=set()
        for t in b.GetTracks():
            if t.GetClass()=='PCB_TRACK' and t.GetLayer() in (pcbnew.F_Cu,pcbnew.In2_Cu):
                ln=LineString([(mm(t.GetStart().x),mm(t.GetStart().y)),(mm(t.GetEnd().x),mm(t.GetEnd().y))])
                if ln.length>0 and ln.intersects(h) and ln.intersection(h).length>0.5: cross.add(t.GetNetname())
        print('   slot %.2f x %.2f mm at X %.1f..%.1f Y %.1f..%.1f (KiCad-100), area %.2f, long tracks over it: %s'%(e[1],e[0],x0-100,x1-100,y0-100,y1-100,h.area,sorted(cross)))
    # copper coverage under key areas
    for nm,bx in (('buck U2/L2/L3/C16',(125.5,100.4,130.6,105)),('crystal Y1',(105.6,101.8,108.0,103.3)),('module pads',(103,103.8,108.4,110.7)),('IMU U3',(115.3,100.7,118.5,103.3)),('flash U4',(110.9,104.7,115.1,108.9))):
        r=box(*bx); print('  plane coverage under',nm,': %.0f%%'%(100*main.intersection(r).area/r.area))
