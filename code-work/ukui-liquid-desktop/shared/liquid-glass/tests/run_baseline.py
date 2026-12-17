#!/usr/bin/python3
"""Use the real display only for the GL context. Synthetic 1920x1080 scene, no desktop capture."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
from statistics import median
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe',type=Path)
    parser.add_argument('output',type=Path)
    parser.add_argument('--runs',type=int,default=5)
    args = parser.parse_args()
    if not 3 <= args.runs <= 30:
        parser.error('use 3-30 runs')
    exe = args.exe.resolve()
    args.output.mkdir(parents=True,exist_ok=False)
    report = dict(machine=platform.machine(), kernel=platform.release(), scene='1920x1080, 960x540 card, DPR 1',
                  binarySha256=hashlib.sha256(exe.read_bytes()).hexdigest(), samples=args.runs,
                  notes='Fresh processes; process CPU time for synthetic scene, not whole desktop. No shader cache purge.')
    data = {'cpu':[], 'gpu':[]}
    for i in range(args.runs):
        for mode in (('gpu','cpu') if i%2 else ('cpu','gpu')):
            folder = (args.output/str(i+1)).resolve()
            folder.mkdir(exist_ok=True)
            env = dict(os.environ,LQUI_V6_BENCH_DIR=str(folder),QT_SCALE_FACTOR='1',QT_AUTO_SCREEN_SCALE_FACTOR='0')
            cmd = [str(exe),'--motion'] + (['--cpu'] if mode=='cpu' else [])
            with (folder/(mode+'.log')).open('w') as log:
                subprocess.run(cmd,env=env,check=True,stdout=log,stderr=log,timeout=90)
            sample = json.loads((folder/('lqui-v6-'+mode+'.json')).read_text())
            if sample['usedGpu'] != (mode=='gpu') or sample['sdfMismatches']:
                raise RuntimeError('wrong backend or changing geometry')
            data[mode].append({**sample,**sample['motion']})
    for key,samples in data.items():
        report[key] = {field:median(x[field] for x in samples) for field in (
            'firstBakeMs','repeatMeanMs','shapeFieldBrute48Ms','shapeFieldPrunedMs',
            'idleCpuMsPerSecond','scrollWallMs','scrollCpuMs','scrollFrames')}
    (args.output/'baseline.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))


if __name__ == '__main__': main()
