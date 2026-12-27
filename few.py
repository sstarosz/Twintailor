import subprocess,sys,os,time
n=[l.strip() for l in open('trial-tests.txt',encoding='utf-8') if l.strip()][4:20:4]
for again in range(2):
    t=time.time(); bad=0
    for x in n:
        x=x[5:] if x.startswith('sim: ') else x[4:]
        r=subprocess.run([sys.argv[1],x.replace(chr(92),chr(92)*2).replace(',',chr(92)+',').replace('[',chr(92)+'[')],env=dict(os.environ,TRIAL_ONE='1'),capture_output=True,text=True); bad+=r.returncode!=0; last=r.stdout.strip().splitlines()[-1:]
    print(f'RESULT exe alone, one thread: {time.time()-t:.0f} s, failed {bad}',last,flush=True)
