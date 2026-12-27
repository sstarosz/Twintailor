import subprocess,sys,os,re,time,json
build=sys.argv[1]; names=[l.strip() for l in open('trial-old.txt' if sys.argv[2]=='old' else 'trial-tests.txt',encoding='utf-8') if l.strip()]
N=subprocess.run(['ctest','--test-dir',build,'-C','Release','-N'],capture_output=True,text=True,encoding='utf-8',errors='replace').stdout
num={m[2].strip():m[1] for m in re.finditer(r'Test +#(\d+): (.*)',N)}
ids=[n for n in names if n in num]; print('found',len(ids),'of',len(names),'cores',os.cpu_count(),flush=True)
def listed(which):
    open('now.txt','w',encoding='utf-8',newline='\n').write('\n'.join(which)+'\n'); return os.path.abspath('now.txt')
def run(what,jobs,which,**env):
    f=os.path.abspath('stats.tsv'); open(f,'w').close()
    e=dict(os.environ,TRIAL_STATS=f,**env); t=time.time()
    r=subprocess.run(['ctest','--test-dir',build,'-C','Release','-j',str(jobs),'--timeout','900','--tests-from-file',listed(which)],capture_output=True,text=True,encoding='utf-8',errors='replace',env=e)
    w=time.time()-t; rows=[l.rstrip('\n').split('\t') for l in open(f,encoding='utf-8',errors='replace')]
    if not rows: print('RESULT',what,f'real {w:.0f} s',re.findall(r'\d+% tests passed.*',r.stdout),[(m[1][:60],float(m[2])) for m in re.finditer(r'Test +#\d+: (.*?) \.*\s+(?:Passed|\*\*\*Failed)\s+([\d.]+) sec',r.stdout)],flush=True); return
    s=lambda k:sum(float(x[k]) for x in rows)
    print(f'RESULT {what:14} jobs {jobs} real {w:6.0f} s  sum {s(0):6.0f}  cpu {s(1):6.0f}  in steps {s(2):6.0f}  steps {s(3):.0f}  Mparticle-steps {s(4)/1e6:.0f}  threads started {s(7):.0f}',re.findall(r'\d+% tests passed.*',r.stdout),flush=True)
    for x in rows: print('ROW',what,jobs,'\t'.join(x)[:900],flush=True)
if sys.argv[2]=='try':
    run('try',2,[n for n in num if n.startswith('sim:') and 'pleat' in n][:3]); sys.exit()
few=ids[4:20:4]
if sys.argv[2]=='old':
    run(sys.argv[3],4,ids)  # each core has one, no threads
    sys.exit()
if sys.argv[2]=='parts': run('parts',4,[n for n in num if n in set(ids)|set(l.strip() for l in open('trial-old.txt',encoding='utf-8'))],TRIAL_ONE='1')
run('alone, one',1,few,TRIAL_ONE='1'); run('alone, one',1,few,TRIAL_ONE='1')
