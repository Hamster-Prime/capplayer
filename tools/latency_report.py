"""Summarize hand-marked high-speed camera observations. Offline; standard library."""
import argparse,csv,math,statistics
from collections import defaultdict
def summarize(rows, hz):
    if not math.isfinite(hz) or hz <= 0: raise ValueError('camera-fps must be positive')
    groups=defaultdict(list)
    for r in rows:
        mode=r['mode'].strip(); a,b=int(r['reference_index']),int(r['player_index'])
        if not mode or min(a,b)<0:raise ValueError('invalid mode or frame index')
        groups[mode].append((b-a)*1000/hz)
    return [(m,len(v),statistics.median(v),sorted(v)[math.ceil(.95*len(v))-1]) for m,v in groups.items()]
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('csv',help='mode,reference_index,player_index (camera frame indices)')
    p.add_argument('--camera-fps',type=float,required=True)
    a=p.parse_args()
    with open(a.csv,encoding='utf-8-sig',newline='') as f:
        rows=summarize(csv.DictReader(f),a.camera_fps)
    if not rows:p.error('no measured samples in CSV')
    print('mode,n,median_ms,p95_ms')
    for mode,n,median,p95 in rows:print(f'{mode},{n},{median:.3f},{p95:.3f}')
