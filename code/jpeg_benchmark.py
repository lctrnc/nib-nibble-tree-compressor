import subprocess as S,os,glob
B='/home/claude/comp/nf13'; P='/tmp/paq8px/build/paq8px'; T=[0]*4
def rt(f):
    S.run([B,'c',f,'/tmp/q.n'],check=True); r=S.run([B,'d','/tmp/q.n','/tmp/q.o'],capture_output=True); return os.path.getsize('/tmp/q.n'), r.returncode==0 and open(f,'rb').read()==open('/tmp/q.o','rb').read()
for f in sorted(glob.glob('/home/claude/media/nuevas/*.jpg')):
    d=open(f,'rb').read()
    if d[:2]!=b'\xff\xd8': continue
    n=len(d); a,ok=rt(f); S.run(['rm','-f','/tmp/q.zpaq']); S.run(f'zpaq a /tmp/q.zpaq "{f}" -m5 -t1',shell=True,capture_output=True); z=os.path.getsize('/tmp/q.zpaq'); S.run([P,'-5',f,'/tmp/q.p8'],capture_output=True); p=os.path.getsize('/tmp/q.p8')
    j=open('/tmp/q.n','rb').read()[12+4+6]&32; T=[x+y for x,y in zip(T,(n,a,z,p))]
    print(f"{os.path.basename(f):32s}{n:9d} NIB {100*(a/n-1):+.1f}% {'OK' if ok else 'MAL'} {'jpeg' if j else 'general'} zpaq {100*(z/n-1):+.1f}% paq8px {100*(p/n-1):+.1f}%",flush=True)
print('TOTAL',T,*[f'{100*(x/T[0]-1):+.2f}%' for x in T[1:]])
