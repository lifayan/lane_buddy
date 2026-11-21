"""Draw routing / placement pictures from a KiCad board. usage: render.py <board> <outdir> [before_board]"""
import pcbnew,sys,os,matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.patches import Rectangle,Circle
plt.rcParams['font.sans-serif']=['WenQuanYi Zen Hei']; plt.rcParams['axes.unicode_minus']=False
mm=pcbnew.ToMM
COL={pcbnew.F_Cu:'#e03131',pcbnew.In2_Cu:'#2f9e44',pcbnew.B_Cu:'#1c7ed6'}
NAME={pcbnew.F_Cu:'顶层 F',pcbnew.In2_Cu:'内层 2',pcbnew.B_Cu:'底层 B'}
def draw(ax,b,layers,box=None,labels=True,nets=False,ncols=1):
    X0,Y0,X1,Y1=box or (99.5,99.5,133.5,115)
    inb=lambda x,y:X0<x<X1 and Y0<y<Y1
    k=ax.figure.get_size_inches()[0]*72*0.85/ncols/(X1-X0)
    lw=lambda w:w*k
    for f in b.GetFootprints():
        for p in f.Pads():
            bb=p.GetBoundingBox(); L=[l for l in layers if p.IsOnLayer(l)]
            if not L: continue
            c=COL[L[0]]
            if p.GetShape()==pcbnew.PAD_SHAPE_CIRCLE:
                ax.add_patch(Circle((mm(p.GetPosition().x),mm(p.GetPosition().y)),mm(p.GetSize().x)/2,fc=c,alpha=.25,ec=c,lw=.5))
            else: ax.add_patch(Rectangle((mm(bb.GetLeft()),mm(bb.GetTop())),mm(bb.GetWidth()),mm(bb.GetHeight()),fc=c,alpha=.25,ec=c,lw=.5))
            if nets and p.GetNetname() and inb(mm(p.GetPosition().x),mm(p.GetPosition().y)): ax.text(mm(p.GetPosition().x),mm(p.GetPosition().y),p.GetNetname(),fontsize=4.5,ha='center',va='center',color='#222')
        if labels and inb(mm(f.GetPosition().x),mm(f.GetPosition().y)) and any(f.IsFlipped()==(l==pcbnew.B_Cu) for l in layers if l!=pcbnew.In2_Cu):
            ax.text(mm(f.GetPosition().x),mm(f.GetPosition().y),f.GetReference(),fontsize=6 if not box else 10,ha='center',va='center',color='#000',weight='bold',alpha=.8)
    for t in b.GetTracks():
        if t.GetClass()=='PCB_VIA':
            ax.add_patch(Circle((mm(t.GetPosition().x),mm(t.GetPosition().y)),0.2,fc='#ced4da',ec='k',lw=.4,zorder=2)); continue
        if t.GetLayer() in layers:
            ax.plot([mm(t.GetStart().x),mm(t.GetEnd().x)],[mm(t.GetStart().y),mm(t.GetEnd().y)],color=COL[t.GetLayer()],lw=max(lw(mm(t.GetWidth())),.4),solid_capstyle='round',alpha=.75,zorder=3)
    x0,y0,x1,y1=box or (99.5,99.5,133.5,115)
    ax.set_xlim(x0,x1); ax.set_ylim(y1,y0); ax.set_aspect('equal'); ax.tick_params(labelsize=6)
    if not box: ax.add_patch(Rectangle((100,100),33,14.5,fill=False,ec='k',lw=1))
b=pcbnew.LoadBoard(sys.argv[1]); out=sys.argv[2]; os.makedirs(out,exist_ok=True)
for name,layers in [('route_all',[pcbnew.F_Cu,pcbnew.In2_Cu,pcbnew.B_Cu]),('route_F',[pcbnew.F_Cu]),('route_I2',[pcbnew.In2_Cu]),('route_B',[pcbnew.B_Cu])]:
    fig,ax=plt.subplots(figsize=(17,8),dpi=110); draw(ax,b,layers)
    ax.set_title('走线图 '+' + '.join(NAME[l] for l in layers)+'（从顶面看；红 = 顶层，绿 = 内层 2，蓝 = 底层，灰圆 = 过孔）',fontsize=11)
    fig.tight_layout(); fig.savefig(os.path.join(out,name+'.png')); plt.close(fig)
if len(sys.argv)>3:
    b0=pcbnew.LoadBoard(sys.argv[3])
    for name,box,ttl in [('改动对比_电源区',(121.5,99.8,133.2,110),'U2 降压区：C8 挪到 L3 旁、C9 换到原 C8 位置、L3 和 C16 调头、BUCK1 开关线加宽'),('改动对比_FLASH_WP',(104.5,104.3,116.5,113.5),'U4 左侧：FLASH_WP 改短，SWDCLK 改走底层')]:
        fig,axs=plt.subplots(1,2,figsize=(18,8.5),dpi=110)
        for ax,bb,t in zip(axs,(b0,b),('改之前 v0.9','改之后 v0.9.1')):
            draw(ax,bb,[pcbnew.F_Cu,pcbnew.In2_Cu,pcbnew.B_Cu],box,nets=True,ncols=2); ax.set_title(t,fontsize=12)
        fig.suptitle(ttl+'\n红 = 顶层，绿 = 内层 2，蓝 = 底层，灰圆 = 过孔',fontsize=12); fig.savefig(os.path.join(out,name+'.png')); plt.close(fig)
