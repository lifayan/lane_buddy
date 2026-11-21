import pcbnew,sys,math,heapq,numpy as np
mm=pcbnew.ToMM
def route(board,netname,src,dst,box,G=0.025,w=0.1,cl=0.1,via_cost=2.0,layers=('F','I2','B'),eps=0.012):
    """src/dst: (x,y,layer). returns list of (layer,[pts]) and vias"""
    LAY={'F':pcbnew.F_Cu,'I2':pcbnew.In2_Cu,'B':pcbnew.B_Cu}
    x0,y0,x1,y1=box; nx=int(round((x1-x0)/G))+1; ny=int(round((y1-y0)/G))+1
    X,Y=np.meshgrid(x0+np.arange(nx)*G,y0+np.arange(ny)*G)
    occ={l:np.zeros((ny,nx),bool) for l in layers}; padocc=np.zeros((ny,nx),bool)
    def disk(m,cx,cy,r):
        i0=max(0,int((cx-r-x0)/G)-1);i1=min(nx,int((cx+r-x0)/G)+3);j0=max(0,int((cy-r-y0)/G)-1);j1=min(ny,int((cy+r-y0)/G)+3)
        if i0>=i1 or j0>=j1:return
        m[j0:j1,i0:i1]|=((X[j0:j1,i0:i1]-cx)**2+(Y[j0:j1,i0:i1]-cy)**2<=r*r)
    def rect(m,ax,ay,bx,by):
        i0=max(0,int(math.ceil((ax-x0)/G-1e-6)));i1=min(nx,int(math.floor((bx-x0)/G+1e-6))+1);j0=max(0,int(math.ceil((ay-y0)/G-1e-6)));j1=min(ny,int(math.floor((by-y0)/G+1e-6))+1)
        if i0<i1 and j0<j1: m[j0:j1,i0:i1]=True
    def capsule(m,ax,ay,bx,by,r):
        i0=max(0,int((min(ax,bx)-r-x0)/G)-1);i1=min(nx,int((max(ax,bx)+r-x0)/G)+3);j0=max(0,int((min(ay,by)-r-y0)/G)-1);j1=min(ny,int((max(ay,by)+r-y0)/G)+3)
        if i0>=i1 or j0>=j1:return
        xs=X[j0:j1,i0:i1];ys=Y[j0:j1,i0:i1];dx,dy=bx-ax,by-ay;L2=dx*dx+dy*dy
        t=np.clip(((xs-ax)*dx+(ys-ay)*dy)/L2,0,1) if L2>0 else 0
        m[j0:j1,i0:i1]|=((xs-ax-t*dx)**2+(ys-ay-t*dy)**2<=r*r)
    rT=cl+w/2+eps; rV=cl+0.2+eps
    occV=np.zeros((ny,nx),bool)
    for f in board.GetFootprints():
        for p in f.Pads():
            own=p.GetNetname()==netname
            bb=p.GetBoundingBox(); c=p.GetPosition()
            def put(m,r):
                if p.GetShape()==pcbnew.PAD_SHAPE_CIRCLE: disk(m,mm(c.x),mm(c.y),mm(p.GetSize().x)/2+r)
                else: rect(m,mm(bb.GetLeft())-r,mm(bb.GetTop())-r,mm(bb.GetRight())+r,mm(bb.GetBottom())+r)
            for l in layers:
                if not p.IsOnLayer(LAY[l]): continue
                if own: put(occV,0.075)
                else: put(occ[l],rT); put(occV,rV)
    for t in board.GetTracks():
        if t.GetNetname()==netname: continue
        if t.GetClass()=='PCB_VIA':
            x,y,r=mm(t.GetPosition().x),mm(t.GetPosition().y),mm(t.GetWidth())/2
            for l in layers: disk(occ[l],x,y,r+rT)
            disk(occV,x,y,r+rV)
        else:
            a_=(mm(t.GetStart().x),mm(t.GetStart().y),mm(t.GetEnd().x),mm(t.GetEnd().y)); r=mm(t.GetWidth())/2
            for l in layers:
                if t.GetLayer()==LAY[l]: capsule(occ[l],*a_,r+rT); capsule(occV,*a_,r+rV)
    for z in board.Zones():
        if z.GetIsRuleArea() and z.GetDoNotAllowTracks():
            bb=z.GetBoundingBox()
            for l in layers: rect(occ[l],mm(bb.GetLeft())-.2,mm(bb.GetTop())-.2,mm(bb.GetRight())+.2,mm(bb.GetBottom())+.2)
    tok={l:~occ[l] for l in layers}
    for f in board.GetFootprints():
        for p in f.Pads():
            if p.GetNetname()==netname:
                bb=p.GetBoundingBox()
                for l in layers:
                    if p.IsOnLayer(LAY[l]):
                        m=np.zeros((ny,nx),bool); rect(m,mm(bb.GetLeft())+w/2,mm(bb.GetTop())+w/2,mm(bb.GetRight())-w/2,mm(bb.GetBottom())-w/2); tok[l]|=m
    vok=~occV
    for l in layers: vok&=tok[l]
    ci=lambda x:int(round((x-x0)/G)); cj=lambda y:int(round((y-y0)/G))
    li={l:k for k,l in enumerate(layers)}
    s=(li[src[2]],cj(src[1]),ci(src[0])); d=(li[dst[2]],cj(dst[1]),ci(dst[0]))
    # allow start/end cells
    tokA=np.stack([tok[l] for l in layers]); tokA[s]=True; tokA[d]=True
    # free a small own-pad neighbourhood: cells inside own pads on that layer are ok
    moves=[(1,0,1),(-1,0,1),(0,1,1),(0,-1,1),(1,1,1.4142),(1,-1,1.4142),(-1,1,1.4142),(-1,-1,1.4142)]
    h=lambda n:(max(abs(n[1]-d[1]),abs(n[2]-d[2]))+0.4142*min(abs(n[1]-d[1]),abs(n[2]-d[2])))*G
    best={ (s,-1):0.0 }; pq=[(h(s),0.0,s,-1)]; prev={}
    turn=0.05
    while pq:
        f_,g,n,dr=heapq.heappop(pq)
        if best.get((n,dr),1e9)<g-1e-9: continue
        if n==d: break
        for k,(dj,di,c) in enumerate(moves):
            m=(n[0],n[1]+dj,n[2]+di)
            if not(0<=m[1]<ny and 0<=m[2]<nx) or not tokA[m]: continue
            g2=g+c*G+(turn if dr!=-1 and dr!=k else 0)
            if g2<best.get((m,k),1e9)-1e-9: best[(m,k)]=g2; prev[(m,k)]=(n,dr); heapq.heappush(pq,(g2+h(m),g2,m,k))
        if vok[n[1],n[2]]:
            for L in range(len(layers)):
                if L!=n[0]:
                    m=(L,n[1],n[2]); g2=g+via_cost
                    if g2<best.get((m,-1),1e9)-1e-9: best[(m,-1)]=g2; prev[(m,-1)]=(n,dr); heapq.heappush(pq,(g2+h(m),g2,m,-1))
    else: return None
    path=[]; cur=(n,dr)
    while cur in prev or cur==(s,-1):
        path.append(cur[0])
        if cur==(s,-1): break
        cur=prev[cur]
    path.reverse()
    out=[];vias=[];run=[path[0]]
    for a,b_ in zip(path,path[1:]):
        if a[0]!=b_[0]:
            out.append((layers[a[0]],run)); vias.append((x0+a[2]*G,y0+a[1]*G)); run=[b_]
        else: run.append(b_)
    out.append((layers[run[0][0]],run))
    res=[]
    for l,r in out:
        pts=[r[0]]
        for i in range(1,len(r)-1):
            if (r[i][1]-r[i-1][1],r[i][2]-r[i-1][2])!=(r[i+1][1]-r[i][1],r[i+1][2]-r[i][2]): pts.append(r[i])
        if len(r)>1: pts.append(r[-1])
        res.append((l,[(round(x0+p[2]*G,4),round(y0+p[1]*G,4)) for p in pts]))
    return res,vias,g
