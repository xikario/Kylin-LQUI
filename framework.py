#!/usr/bin/python3
"""Single Kylin-LQUI development entry. No command starts or replaces a desktop."""
import argparse
import json
import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parent
CODE = ROOT/'code-work'
INTEGRATION = CODE/'ukui-liquid-desktop/integration'


def run(script, *args):
    os.execv('/usr/bin/python3', ['/usr/bin/python3', '-B', str(script), *args])


def login_report():
    state = Path(os.environ.get('XDG_STATE_HOME', Path.home()/'.local/state'))
    folder = state/'ukui-liquid-desktop/login-checks'
    entries = [json.loads(p.read_text()) for p in folder.glob('*.json')]
    entries.sort(key=lambda item:item['when'])
    good = []
    for item in entries:
        if item['ok']:
            good.append(item)
        else:
            good = []
    boots = len({item['boot'] for item in good})
    passed = boots >= 3 and len(good)>boots
    print(json.dumps(dict(logins=len(entries), consecutiveGood=len(good), distinctBoots=boots,
                          reloginObserved=len(good)>boots, accepted=passed,
                          last=entries[-1]['when'] if entries else None), indent=2))
    return 0 if passed else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest='action',required=True)
    for name in ('status','verify','health','logins','pin'):
        actions.add_parser(name)
    actions.add_parser('export').add_argument('directory')
    args = parser.parse_args()
    if args.action=='status': run(INTEGRATION/'desktop_status.py')
    if args.action=='health': run(INTEGRATION/'session/desktop_health.py','--wait','6')
    if args.action=='logins': return login_report()
    if args.action=='pin': run(CODE/'tools/source_release.py','--pin')
    if args.action=='export': run(CODE/'tools/source_release.py','--export',args.directory)
    sys.path.insert(0,str(CODE/'tools'))
    from check_workspace import check
    result = check(locked=(ROOT/'.git').exists())
    manifest = ROOT/'maintenance/source-migration-20261030.json'
    if manifest.is_file():
        rows = json.loads(manifest.read_text())['entries']
        result['compatibilityLinks'] = len(rows)
        for row in rows:
            old,new = Path(row['old']),Path(row['new'])
            if not old.is_symlink() or not new.is_dir() or old.resolve()!=new.resolve() or old.stat().st_ino!=new.stat().st_ino:
                result['errors'].append('迁移入口不匹配：'+str(old))
            if row.get('gitHead') not in (None,'unborn') and not (new/'.git').exists():
                result['errors'].append('Git 仓库无法读取：'+str(new))
        for sdk in ('ukui-qt5-sdk','x11-compat-sdk'):
            if not (ROOT/'dependencies'/sdk/'usr/include').is_dir():
                result['errors'].append('SDK 依赖缺失：'+sdk)
    result['ok'] = result['verified'] = not result['errors']
    print(json.dumps(result,ensure_ascii=False,indent=2))
    return int(not result['verified'])


if __name__ == '__main__':
    sys.dont_write_bytecode = True
    sys.exit(main())
