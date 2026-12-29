# Figures of the paper, from the files in results/ (matplotlib)
import json,sys,os,matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
R=sys.argv[1]; O=sys.argv[2]; INK='#191919'; SEC='#666666'; B,OR,AQ='#257de0','#f47230','#00b894'; GR='#b8b8b8'
plt.rcParams.update({'font.family':'serif','font.serif':['Latin Modern Roman','CMU Serif','DejaVu Serif'],'font.size':9,'axes.edgecolor':GR,'axes.labelcolor':SEC,'xtick.color':SEC,'ytick.color':SEC,'text.color':INK,'axes.spines.top':False,'axes.spines.right':False})
rows=lambda f:[l.split() for l in open(f'{R}/{f}') if l.strip()][1:]
z={r[0]:int(r[7]) for r in rows('silesia_competitors.txt')}; n={r[0]:int(r[2]) for r in rows('silesia_nib_v1_3.txt')}
save=lambda f,k:(f.tight_layout(),f.savefig(f'{O}/{k}.pdf'),f.savefig(f'{O}/{k}.png',dpi=200),plt.close(f))
# 1 evolution
v=[(r[0],int(r[1])) for r in rows('version_history.txt')]; Z=sum(z.values())/1e6
f,a=plt.subplots(figsize=(6.2,2.6)); a.plot(range(len(v)),[x/1e6 for _,x in v],color=B,lw=2,marker='o',ms=7); a.axhline(Z,color=OR,lw=1.6,ls='--'); a.text(len(v)-1.3,Z+.12,f'ZPAQ -m5: {Z:.2f}',va='bottom',ha='center',fontsize=9)
for i,(k,x) in enumerate(v): a.annotate(f'{x/1e6:.2f}',(i,x/1e6),xytext=(0,8 if i==0 else -15),textcoords='offset points',ha='center')
a.set_xticks(range(len(v)),['NIB '+k for k,_ in v]); a.set_xlim(-.25,len(v)-.75); a.set_ylim(35.4,43.2); a.set_ylabel('Silesia total (MB)'); a.grid(axis='y',color='#ececec',lw=.7); a.set_axisbelow(True); save(f,'fig1_history')
# 2 per file
d=sorted(((100*(n[k]/z[k]-1),k) for k in z),reverse=True); f,a=plt.subplots(figsize=(6.2,3.4)); a.barh([k for _,k in d],[x for x,_ in d],height=.62,color=[B if x<0 else OR for x,_ in d]); a.axvline(0,color=SEC,lw=.8)
for i,(x,_) in enumerate(d): a.text(x+(-.15 if x<0 else .15),i,f'{x:+.1f}'.replace('-','\u2212') if abs(x)>.05 else 'tie',va='center',ha='right' if x<0 else 'left',fontsize=8.5)
a.set_xlim(-22,1.5); a.set_xlabel('Size of NIB relative to ZPAQ -m5 (%).  Left: NIB is smaller'); a.tick_params(axis='y',length=0,colors=INK); a.spines['left'].set_visible(False); save(f,'fig2_per_file')
# 3 paq8px
p=rows('paq8px.txt'); f,a=plt.subplots(figsize=(6.2,2.7)); w=.25
for j,(c,l) in enumerate(((GR,'ZPAQ -m5'),(B,'NIB 1.3'),(OR,'paq8px -8'))):
    y=[100*int(r[2+j])/int(r[2]) for r in p]; b=a.bar([i+(j-1)*(w+.02) for i in range(len(p))],y,w,color=c,label=l); [a.text(q.get_x()+w/2,h+1.5,f'{h:.0f}',ha='center',fontsize=8.5) for q,h in zip(b,y)]
a.set_xticks(range(len(p)),[r[0].replace('_',' ') for r in p]); a.tick_params(axis='x',length=0,colors=INK); a.set_ylim(0,128); a.set_yticks([0,50,100]); a.set_ylabel('Size (ZPAQ = 100)'); a.legend(frameon=False,ncol=3,loc='upper center',fontsize=9); save(f,'fig3_paq8px')
# 4 cartridges
c=json.load(open(f'{R}/short_texts.json')); S=[1024,4096,16384,65536]; f,a=plt.subplots(figsize=(6.2,3))
for k,l,co,ls in (('xz','xz, no cartridge',GR,'-'),('NIB frio','NIB, no cartridge',B,'--'),('zstd cartucho','Zstandard, same prior data',OR,'-'),('NIB cartucho','NIB with cartridge',B,'-')):
    y=[100*c[f'{k}|{s}']/s/20 for s in S]; a.plot(range(4),y,color=co,lw=2,ls=ls,marker='o',ms=6); a.text(3.1,y[-1]+(1.2 if k=='NIB frio' else -.9 if k=='zstd cartucho' else 0),l,va='center'); a.annotate(f'{y[0]:.1f}',(0,y[0]),xytext=(0,7),textcoords='offset points',ha='center',fontsize=8.5)
a.set_xticks(range(4),['1','4','16','64']); a.set_xlabel('Length of the text (KiB)'); a.set_ylabel('Compressed size (% of original)'); a.set_xlim(-.2,4.6); a.set_ylim(0,72); a.grid(axis='y',color='#ececec',lw=.7); a.set_axisbelow(True); save(f,'fig4_cartridges')

# 5 JPEG
q=[r for r in rows('jpeg_unseen.txt') if r[0]!='TOTAL']; q.sort(key=lambda r:float(r[2])); f,a=plt.subplots(figsize=(6.2,4)); h=.38
for j,(c,l,k) in enumerate(((B,'NIB 1.3',2),(OR,'paq8px -5',4))): a.barh([i+(.5-j)*(h+.03) for i in range(len(q))],[float(r[k]) for r in q],height=h,color=c,label=l)
for i,r in enumerate(q): a.text(float(r[4])+.4,i,f'{float(r[2]):.0f} / {float(r[4]):.0f}',va='center',fontsize=8)
a.set_yticks(range(len(q)),[r[0].replace('_',' ') for r in q],fontsize=8); a.tick_params(axis='y',length=0,colors=INK); a.set_xlim(0,37); a.set_xlabel('Reduction of the JPEG file (%)'); a.legend(frameon=False,loc='lower right',fontsize=9); save(f,'fig5_jpeg')
