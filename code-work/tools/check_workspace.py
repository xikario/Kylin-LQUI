#!/usr/bin/python3
"""Check active sources only, not old releases, SDKs or adjacent experiments."""
import argparse
import ast
import json
import os
from pathlib import Path
import subprocess
import sys

WORKSPACE = Path(__file__).resolve().parents[2]
MAIN = WORKSPACE / 'code-work/ukui-liquid-desktop'
COMPONENTS = ('code-work/ukui-liquid-desktop', 'code-work/ai-space')
ACTIVE = (*COMPONENTS, 'code-work/fcitx-liquid-panel', 'code-work/liquid-cli',
          'code-work/shared', 'code-work/tools', 'peony-manager')
SKIP = {'.git', '.deps', '.local-deps', '__pycache__', 'Testing', 'artifacts', 'test-results',
        'releases', 'backups', 'node_modules', '.venv', 'reports', 'CMakeFiles'}


def sources():
    yield WORKSPACE / 'framework.py'
    for tree in ACTIVE:
        for directory, dirs, files in os.walk(WORKSPACE / tree):
            dirs[:] = [d for d in dirs if d not in SKIP and not d.startswith('build')]
            for filename in files:
                if filename.endswith('.py'):
                    yield Path(directory) / filename


def head(directory):
    if not (directory/'.git').exists():
        raise RuntimeError('Not a checkout: '+str(directory))
    return subprocess.check_output(['git','-C',str(directory),'rev-parse','HEAD'], text=True).strip()


def component_revisions():
    """Development uses nested commits; a published single checkout uses Git trees."""
    nested = [(WORKSPACE / name / '.git').exists() for name in COMPONENTS]
    if all(nested):
        # Never overlay separate archives onto component trees already in HEAD.
        if tracked_components():
            raise RuntimeError('Mixed workspace: both embedded and separate component sources')
        return {name: head(WORKSPACE / name) for name in COMPONENTS}
    if any(nested) or set(tracked_components()) != set(COMPONENTS):
        raise RuntimeError('Incomplete checkout: expected both component repositories or both tracked trees')
    return {name: 'tree:' + subprocess.check_output(
        ['git', '-C', str(WORKSPACE), 'rev-parse', 'HEAD:' + name], text=True
    ).strip() for name in COMPONENTS}


def tracked_components():
    return subprocess.check_output(
        ['git', '-C', str(WORKSPACE), 'ls-tree', '-d', '--name-only', 'HEAD', '--', *COMPONENTS],
        text=True,
    ).splitlines()


def check(locked=False):
    errors = []
    manifest = MAIN / 'integration/components.json'
    try:
        components = json.loads(manifest.read_text())['components']
    except FileNotFoundError:
        errors.append('Missing manifest: ' + os.path.relpath(manifest, WORKSPACE))
        components = []
    for component in components:
        path = component.get('source')
        if path and not (MAIN/path).exists():
            errors.append('Missing source: '+component['id'])
    for name in ACTIVE:
        if not (WORKSPACE / name).is_dir():
            errors.append('Missing tree: '+name)
    count = 0
    for path in sources():
        try:
            ast.parse(path.read_text(), filename=str(path))
            count += 1
        except (OSError, SyntaxError, UnicodeError) as error:
            errors.append(f'{path.relative_to(WORKSPACE)}: {error}')
    if locked:
        try:
            lock = json.loads((WORKSPACE / 'sources.lock.json').read_text())
            revisions = component_revisions()
            if not isinstance(lock, dict):
                raise ValueError('Invalid component lock')
            for name, revision in revisions.items():
                if revision != lock.get(name):
                    errors.append('Unpinned revision: ' + name)
        except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
            errors.append(str(error))
    return dict(ok=not errors, errors=errors, pythonFiles=count, workspace=str(WORKSPACE),
                codeWork=str(WORKSPACE/'code-work'))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--locked', action='store_true')
    report = check(parser.parse_args().locked)
    print(json.dumps(report, ensure_ascii=False, indent=2))
    sys.exit(not report['ok'])
