"""装配位号图：板上印不下的位号在这里查。usage: assy.py board out.png"""
import pcbnew,sys,matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.patches import Rectangle,FancyBboxPatch
plt.rcParams['font.sans-serif']=['WenQuanYi Zen Hei']; plt.rcParams['axes.unicode_minus']=False
mm=pcbnew.ToMM; b=pcbnew.LoadBoard(sys.argv[1])
fig,axs=plt.subplots(2,1,figsize=(20,19))
for ax,flip,title in ((axs[0],False,'主板 v0.9.1 装配位号图 · 顶面（元件面）  蓝色 = 板上印了位号，橙色 = 板上没印（位置不够），只在本图上'),(axs[1],True,'底面（从底面看，已镜像）  测试点和手焊焊盘')):
    ax.add_patch(FancyBboxPatch((102,102),29,10.5,boxstyle='round,pad=0,rounding_size=2',mutation_scale=1,fc='#f1f8f1',ec='k',lw=1.5)) if False else None
    ax.add_patch(FancyBboxPatch((100,100),33,14.5,boxstyle='round,pad=0,rounding_size=2',fc='#f3f9f3',ec='k',lw=1.5))
    for f in b.GetFootprints():
        if f.IsFlipped()!=flip: continue
        onsilk=f.Reference().GetLayerName() in ('F.Silkscreen','B.Silkscreen')
        c='#1c7ed6' if onsilk else '#e8590c'
        bb=None
        for p in f.Pads():
            pb=p.GetBoundingBox(); ax.add_patch(Rectangle((mm(pb.GetLeft()),mm(pb.GetTop())),mm(pb.GetWidth()),mm(pb.GetHeight()),fc='#adb5bd',ec='none',alpha=.6))
            if bb is None: bb=p.GetBoundingBox()
            else: bb.Merge(pb)
        ax.add_patch(Rectangle((mm(bb.GetLeft())-.05,mm(bb.GetTop())-.05),mm(bb.GetWidth())+.1,mm(bb.GetHeight())+.1,fc='none',ec=c,lw=1))
        w,h=mm(bb.GetWidth()),mm(bb.GetHeight()); ref=f.GetReference(); cx,cy=mm(bb.GetCenter().x),mm(bb.GetCenter().y)
        big=min(w,h)>2.5
        rot=90 if h>w*1.2 and not big else 0
        fs=16 if big else max(8,min(11,(max(w,h))/len(ref)*13))
        ax.text(cx,cy,ref if not flip else (ref+'\n'+f.GetValue() if ref.startswith('TP') else ref),fontsize=fs if not flip else 8,rotation=rot,ha='center',va='center',color=c,weight='bold',linespacing=.9)
    ax.set_xlim(99.5,133.5) if not flip else ax.set_xlim(133.5,99.5)
    ax.set_ylim(115,99.5); ax.set_aspect('equal'); ax.axis('off'); ax.set_title(title,fontsize=15)
fig.tight_layout(); fig.savefig(sys.argv[2],dpi=110)
