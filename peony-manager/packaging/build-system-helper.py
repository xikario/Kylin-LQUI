#!/usr/bin/python3
"""Build a reviewable system package without executing a privileged installer."""
import argparse,os,shutil,subprocess,tempfile
from pathlib import Path

def build(output):
    root=Path(__file__).resolve().parents[1]
    arch=subprocess.check_output(['dpkg','--print-architecture'],text=True).strip()
    with tempfile.TemporaryDirectory(prefix='lqui-peony-package-') as temp:
        stage=Path(temp);payload=stage/'usr/share/kylin-lqui/peony-plugins';payload.mkdir(parents=True)
        sources={
            'libpeony-copy-path.so':root/'plugins/peony-copy-path/build/libpeony-copy-path.so',
            'libpeony-cli-panel.so':root/'plugins/peony-cli-panel/build/libpeony-cli-panel.so',
            'peony-cli-panel':root/'plugins/peony-cli-panel/build/peony-cli-panel',
        }
        for name,source in sources.items():
            candidates=[source,*source.rglob('*')] if source.is_dir() else [source]
            if any(p.is_symlink() or not (p.is_file() or p.is_dir()) for p in candidates):raise ValueError('Only regular package files are accepted')
            if source.is_dir():shutil.copytree(source,payload/name)
            else:shutil.copy2(source,payload/name)
        helper=stage/'usr/libexec/kylin-lqui/peony-manager-helper';helper.parent.mkdir(parents=True);shutil.copy2(root/'helpers/peony-manager-helper',helper)
        for path in stage.rglob('*'):
            path.chmod(0o755 if path.is_dir() or path.name in ('peony-cli-session','peony-manager-helper') else 0o644)
        control=stage/'DEBIAN';control.mkdir()
        (control/'control').write_text('Package: kylin-lqui-peony-helper\nVersion: 0.4.1\nArchitecture: '+arch+'\nMaintainer: Kylin-LQUI local build\nDepends: python3, policykit-1, coreutils, file\nDescription: Trusted Peony installer and versioned extension payload\n')
        output=Path(output).resolve();output.parent.mkdir(parents=True,exist_ok=True)
        subprocess.run(['dpkg-deb','--root-owner-group','--build',str(stage),str(output)],check=True)
        return output
if __name__=='__main__':
    parser=argparse.ArgumentParser();parser.add_argument('output');args=parser.parse_args();print(build(args.output))
