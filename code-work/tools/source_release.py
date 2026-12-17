#!/usr/bin/python3
"""Pin component commits or export a re-buildable source tree without local runtime data."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tarfile
import tempfile

from check_workspace import COMPONENTS, WORKSPACE, head, check, component_revisions


def git(directory, *args):
    return subprocess.check_output(['git', '-C', str(directory), *args])


def require_clean(directory):
    # Unpublished notes at the root of the desktop checkout are not sources.
    args = ['status','--porcelain','-uall','--','.']
    if directory.name == 'ukui-liquid-desktop':
        args.extend([':(exclude)代码分析和液态图标.txt', ':(exclude)代码编写全过程.txt'])
    if git(directory, *args).strip():
        raise SystemExit('Commit active changes before pinning/exporting: '+str(directory))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument('--pin',action='store_true')
    group.add_argument('--export',type=Path,metavar='NEW_DIRECTORY')
    args = parser.parse_args()
    revisions = component_revisions()
    for name in COMPONENTS:
        require_clean(WORKSPACE/name)
    if args.pin:
        (WORKSPACE/'sources.lock.json').write_text(json.dumps(revisions,indent=2)+'\n')
        return
    require_clean(WORKSPACE)
    result = check(locked=True)
    if not result['ok']:
        raise SystemExit(result['errors'])
    revisions = {'.':head(WORKSPACE), **revisions}
    dest = args.export.resolve()
    dest.mkdir(mode=0o700, parents=True, exist_ok=False)
    with tarfile.open(dest/'Kylin-LQUI-source.tar.gz','w:gz') as combined:
        for name, revision in revisions.items():
            if revision.startswith('tree:'):
                continue  # Already part of the root commit in a single checkout.
            prefix = 'Kylin-LQUI/' if name == '.' else 'Kylin-LQUI/'+name+'/'
            with tempfile.TemporaryFile() as archive:
                subprocess.run(['git','-C',str(WORKSPACE/name),'archive','--prefix='+prefix,revision],
                               stdout=archive,check=True)
                archive.seek(0)
                with tarfile.open(fileobj=archive) as part:
                    for item in part:
                        combined.addfile(item, part.extractfile(item) if item.isfile() else None)
    (dest/'revisions.json').write_text(json.dumps(revisions,indent=2)+'\n')
    with (dest/'SHA256SUMS').open('w') as sums:
        for name in ('Kylin-LQUI-source.tar.gz','revisions.json'):
            sums.write(hashlib.sha256((dest/name).read_bytes()).hexdigest()+'  '+name+'\n')
    print(dest)


if __name__ == '__main__':
    main()
