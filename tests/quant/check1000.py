import csv, math, statistics, subprocess, sys, tempfile
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
from collections import defaultdict
exe=Path(sys.argv[1]).resolve()
names=['equal-weight','uniform','regime']
def trial(seed):
    with tempfile.TemporaryDirectory() as td:
        p=Path(td)/'out'
        subprocess.run([exe,'compare','--seed',str(seed),'--days','505','--assets','10','--strategies',','.join(names),'--fees','1000,0,0,0,0,0,0','--out',p],check=True,stdout=subprocess.DEVNULL,timeout=30)
        assert 'status=ok\n' in (p/'manifest.txt').read_text()
        mix=defaultdict(list)
        with (p/'experts.csv').open() as f:
            for r in csv.DictReader(f):
                mix[r['mode'],int(r['index'])].append(float(r['weight']))
        assert set(mix)=={(name,t) for name in names[1:] for t in range(63,505,21)}
        for (name,t),w in mix.items():
            assert len(w)==5 and min(w)>=0 and abs(sum(w)-1)<1e-12
            if name=='uniform': assert all(abs(x-.2)<1e-12 for x in w)
        means=[]
        for name in names:
            with (p/(name+'.csv')).open() as f:
                rows=list(csv.DictReader(f))
            assert [int(r['date']) for r in rows]==list(range(64,506))
            net=[]
            for a,b in zip(rows,rows[1:]):
                prev=int(a['equity_raw'])
                assert int(b['cash_raw'])>=0 and int(b['broker'])>=0
                x=float(b['net'])
                assert abs(x-(int(b['equity_raw'])/prev-1))<1e-12
                assert abs(float(b['gross'])-x-int(b['broker'])/prev)<1e-12
                net.append(x)
            means.append(10000*statistics.mean(net))
        return [seed,*means,means[2]-means[0],means[2]-means[1]]
def run(i):
    try: return trial(i)
    except Exception as e: return [i,'FAIL',repr(e)]
with open(sys.argv[2],'x',newline='') as f,ThreadPoolExecutor(4) as pool:
    out=csv.writer(f)
    out.writerow(['seed',*names,'vs_equal_bp','vs_uniform_bp'])
    for row in pool.map(run,range(780000,781000)): out.writerow(row)
