#!/usr/bin/env python3
"""User-local deployment and explicit Rime page-size preferences; no user database edits."""
import datetime
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time
import tempfile
import re
import configparser
import base64
import fcntl
import contextlib
import functools
import threading
import unicodedata

_settings_mutex=threading.RLock()
_settings_active=set()
@contextlib.contextmanager
def settings_lock(config_home):
    root=Path(config_home).resolve()/'fcitx';root.mkdir(parents=True,exist_ok=True)
    with _settings_mutex:
        if root in _settings_active:
            yield
            return
        with (root/'.liquid-settings.lock').open('a') as lock:
            fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
            _settings_active.add(root)
            try:yield
            finally:_settings_active.remove(root)

def locked_preference(function):
    @functools.wraps(function)
    def wrapped(value,config_home=None):
        config_home=config_home or CONFIG_HOME
        with settings_lock(config_home):
            _recover_settings_transaction(config_home)
            return function(value,config_home)
    return wrapped

def _atomic_bytes(path, value):
    path=Path(path);path.parent.mkdir(parents=True,exist_ok=True)
    if value is None:
        if path.exists():path.unlink()
        return
    fd,temporary=tempfile.mkstemp(prefix='.liquid-transaction-',dir=str(path.parent))
    try:
        with os.fdopen(fd,'wb') as output:output.write(value);output.flush();os.fsync(output.fileno())
        os.replace(temporary,path)
    finally:
        if os.path.exists(temporary):os.unlink(temporary)

def recover_settings_transaction(config_home):
    with settings_lock(config_home):_recover_settings_transaction(config_home)

SETTINGS_FILES = ('rime/default.custom.yaml', 'rime/rime_ice.custom.yaml', 'liquid-panel.conf')
PINNED_FILE = 'rime/liquid_pinned.txt'
PINNED_TRANSLATOR = 'table_translator@liquid_pinned'
SORT_MODES = ('smart', 'frequency', 'fixed')


def _read_bytes(path):
    return path.read_bytes() if path.exists() else None


def _recover_settings_transaction(config_home):
    root=Path(config_home)/'fcitx';journal=root/'.liquid-settings-transaction.json'
    if not journal.exists():return
    data=json.loads(journal.read_text())
    if set(data) not in (set(SETTINGS_FILES), set(SETTINGS_FILES) | {PINNED_FILE}):
        raise ValueError('配置恢复记录无效，请保留记录并检查')
    restore = {}
    for relative,item in data.items():
        path=root/relative;current=_read_bytes(path)
        before=None if item['before'] is None else base64.b64decode(item['before'])
        after=None if item['after'] is None else base64.b64decode(item['after'])
        if current not in (before,after):raise ValueError('保存期间配置被其他程序修改，已保留恢复记录')
        if current!=before:restore[path]=before
    for path,before in restore.items():
        _atomic_bytes(path,before)
    journal.unlink()


def apply_settings_transaction(payload, config_home=None):
    config_home=Path(config_home or CONFIG_HOME);root=config_home/'fcitx'
    if not isinstance(payload, dict) or type(payload.get('pinyin')) is not bool or type(payload.get('pageSize')) is not int or not 1<=payload['pageSize']<=10:raise ValueError('无效的候选设置')
    appearance=payload.get('appearance')
    if not isinstance(appearance,str) or not appearance or len(appearance)>65536:raise ValueError('外观配置无效')
    parser=configparser.ConfigParser(interpolation=None);parser.read_string(appearance)
    sort_mode = payload.get('sortMode')
    if 'sortMode' in payload and sort_mode not in SORT_MODES:
        raise ValueError('无效的候选排序模式')
    rules = _parse_pinned_rules(payload['pinnedRules']) if 'pinnedRules' in payload else None
    schema = root/'rime/rime_ice.schema.yaml'
    names = (*SETTINGS_FILES, PINNED_FILE) if rules is not None else SETTINGS_FILES
    with settings_lock(config_home):
        _recover_settings_transaction(config_home)
        before = {name: _read_bytes(root/name) for name in names}
        include_pinyin = schema.exists() or before['rime/rime_ice.custom.yaml'] is not None
        # Stage and validate all changes before touching any live settings file.
        with tempfile.TemporaryDirectory(prefix='liquid-preferences-') as temporary:
            stage=Path(temporary)
            for name,value in before.items():
                if value is not None:_atomic_bytes(stage/'fcitx'/name,value)
            import io
            with contextlib.redirect_stdout(io.StringIO()):
                set_rime_page_size(payload['pageSize'],stage)
                if include_pinyin:
                    set_rime_pinyin(payload['pinyin'],stage)
            staged = stage/'fcitx'
            if sort_mode is not None or rules is not None:
                _stage_rime_ordering(staged/'rime/rime_ice.custom.yaml', schema, sort_mode, rules)
            after = {name: _read_bytes(staged/name) for name in names}
            if rules is not None:
                after[PINNED_FILE] = _pinned_table(rules) if rules else None
            after['liquid-panel.conf']=appearance.encode('utf-8')
        if any(_read_bytes(root/name)!=before[name] for name in names):raise ValueError('配置已被其他程序修改，请刷新后再保存')
        journal=root/'.liquid-settings-transaction.json'
        record={name:{'before':None if before[name] is None else base64.b64encode(before[name]).decode(),'after':None if after[name] is None else base64.b64encode(after[name]).decode()} for name in names}
        backup=root/'liquid-settings-backups'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f')
        for name,value in before.items():
            if value is not None:_atomic_bytes(backup/name,value)
        _atomic_bytes(journal,json.dumps(record).encode())
        try:
            for name in names:
                if before[name]!=after[name]:_atomic_bytes(root/name,after[name])
            journal.unlink()
        except Exception:
            recover_settings_transaction(config_home)
            raise
        return {'changed':any(before[name]!=after[name] for name in names if name.startswith('rime/'))}

ROOT = Path(__file__).resolve().parent
BINARY = ROOT / 'build/fcitx-liquid-panel'
CONFIG_HOME = Path(os.environ.get('XDG_CONFIG_HOME', Path.home() / '.config'))
DATA_HOME = Path(os.environ.get('XDG_DATA_HOME', Path.home() / '.local/share'))
AUTOSTART = CONFIG_HOME / 'autostart/fcitx-liquid-panel.desktop'
USER_CONFIG = CONFIG_HOME / 'fcitx/liquid-panel.conf'
CONFIG_TEMPLATE = ROOT / 'liquid-panel.conf.example'
STATE = Path.home() / '.local/state/fcitx-liquid-panel'

def _parse_pinned_rules(text):
    if not isinstance(text, str) or len(text) > 65536:
        raise ValueError('置顶规则必须是文本，且不能超过 65536 字符')
    rules = {}
    for line_no, raw in enumerate(text.replace('\r\n', '\n').split('\n'), 1):
        line = raw.strip(' ')
        if any(c != '\t' and unicodedata.category(c).startswith('C') for c in line):
            raise ValueError(f'置顶规则第 {line_no} 行包含控制字符')
        line = re.split(r'(?:^|[ \t]+)#', line, maxsplit=1)[0]
        if not line.strip('\t '):
            continue
        match = re.fullmatch(r'([^\s=:,，#]+) *[=:\t] *([^=:\t]+)', line)
        words = re.split(r' *, *| *， *| +', match[2]) if match else []
        if not words or any(not word or any(c.isspace() for c in word) or word.startswith('#') for word in words):
            raise ValueError(f'置顶规则第 {line_no} 行格式无效，请使用：youxi=游戏 有戏')
        candidates = rules.setdefault(match[1], {})
        candidates.update(dict.fromkeys(words))
        if len(rules) > 512 or len(candidates) > 128:
            raise ValueError('置顶规则最多支持 512 个编码，每个编码最多 128 个候选词')
    return rules


def _pinned_table(rules):
    header = '# Rime table\n# coding: utf-8\n#@/db_name\tliquid_pinned.txt\n#@/db_type\ttabledb\n'
    return (header + ''.join(f'{word}\t{code}\t{10000-index}\n'
            for code, words in rules.items() for index, word in enumerate(words))).encode('utf-8')


def _rime_patch(target):
    import yaml
    data = yaml.safe_load(target.read_text(encoding='utf-8')) if target.exists() else None
    if data is None:
        data = {}
    if (not isinstance(data, dict) or not isinstance(data.get('patch', {}), dict)
            or any(not isinstance(key, str) for key in data.get('patch', {}))):
        raise ValueError('Rime 方案 patch 不是映射，未写入')
    return data


def _configure_pinned_translator(patch, schema, enabled):
    import yaml
    flat = 'engine/translators'
    engine = patch.get('engine', {})
    if not isinstance(engine, dict):
        if not enabled:
            engine = {}
        else:
            raise ValueError('无法识别 Rime 翻译器列表，未写入置顶规则')
    # Remove only our own translator and settings, not the user's other patches.
    for key in list(patch):
        if key == 'liquid_pinned' or key.startswith('liquid_pinned/') or (
                key.startswith(flat + '/@') and patch[key] == PINNED_TRANSLATOR):
            del patch[key]
    for parent, key in ((patch, flat), (engine, 'translators')):
        if isinstance(parent.get(key), list):
            parent[key] = [entry for entry in parent[key] if entry != PINNED_TRANSLATOR]
    if not enabled:
        return

    translators = patch.get(flat, engine.get('translators'))
    inherited = flat not in patch and 'translators' not in engine
    if inherited:
        if not schema.is_file():
            schema = Path('/usr/share/rime-data/rime_ice.schema.yaml')
        if schema.is_file():
            # Rime accepts literal tabs in other rime_ice fields (e.g. pin_cand).
            # PyYAML does not; normalize only this read-only view of the schema.
            base = yaml.safe_load(schema.read_text(encoding='utf-8').replace('\t', ' '))
            base_engine = base.get('engine') if isinstance(base, dict) else None
            if isinstance(base_engine, dict):
                translators = base_engine.get('translators')
    if not isinstance(translators, list) or any(key.startswith(flat + '/') for key in patch):
        raise ValueError('无法安全插入 Rime 置顶翻译器，请检查方案的 engine/translators 配置')
    custom_phrase = 'table_translator@custom_phrase'
    index = translators.index(custom_phrase) if custom_phrase in translators else len(translators)
    if inherited:
        # Do not snapshot the default translator list into the user's patch.
        position = f'@before {index}' if index < len(translators) else '@next'
        patch[f'{flat}/{position}'] = PINNED_TRANSLATOR
    else:
        translators.insert(index, PINNED_TRANSLATOR)
    patch['liquid_pinned'] = {'dictionary': '', 'user_dict': 'liquid_pinned', 'db_class': 'stabledb',
                              'enable_completion': False, 'enable_sentence': False, 'initial_quality': 200}


def _stage_rime_ordering(target, schema, sort_mode, rules):
    import copy, yaml
    data = _rime_patch(target)
    original = copy.deepcopy(data)
    patch = data.setdefault('patch', {})
    if sort_mode is not None:
        values = {'enable_user_dict': sort_mode != 'fixed', 'contextual_suggestions': sort_mode == 'smart',
                  'encode_commit_history': sort_mode == 'smart'}
        for key, value in values.items():
            if key == 'encode_commit_history' and sort_mode == 'fixed':
                continue
            nested = patch.get('translator', {})
            if not isinstance(nested, dict):
                raise ValueError('现有 translator 不是映射，未写入')
            if key in nested:
                nested[key] = value
            patch['translator/' + key] = value
    if rules is not None:
        _configure_pinned_translator(patch, schema, bool(rules))
    if data != original and (patch or target.exists()):
        _atomic_bytes(target, yaml.safe_dump(data, allow_unicode=True, sort_keys=False).encode('utf-8'))


def read_rime_ordering(config_home=CONFIG_HOME):
    root = Path(config_home)/'fcitx'
    with settings_lock(config_home):
        _recover_settings_transaction(config_home)
        patch = _rime_patch(root/'rime/rime_ice.custom.yaml').get('patch', {})
        translator = patch.get('translator', {})
        if not isinstance(translator, dict):
            raise ValueError('现有 translator 不是映射，无法读取候选排序')
        def option(name):
            return patch.get('translator/' + name, translator.get(name, True))
        mode = ('fixed' if option('enable_user_dict') is False else
                'frequency' if option('contextual_suggestions') is False else 'smart')
        rules = {}
        table = root/PINNED_FILE
        if table.exists():
            for line in table.read_text(encoding='utf-8').splitlines():
                if not line or line.startswith('#'):
                    continue
                word, code, weight = line.split('\t')
                rules.setdefault(code, []).append((int(weight), word))
        return {'sortMode': mode, 'pinnedRules': '\n'.join(
            code + '=' + ' '.join(word for _, word in sorted(entries, key=lambda entry: -entry[0]))
            for code, entries in rules.items())}


def install_settings_entry():
    entry = DATA_HOME / 'applications/fcitx-liquid-settings.desktop'
    entry.parent.mkdir(parents=True, exist_ok=True)
    entry.write_text('[Desktop Entry]\nType=Application\nName=RIME液态输入法设置\n'
                     'Comment=字体、颜色、玻璃效果与实时预览\n'
                     f'Exec=/usr/bin/python3 "{ROOT / "manage.py"}" settings\n'
                     f'Icon={ROOT / "assets/tray/settings.png"}\nTerminal=false\nCategories=Settings;\n'
                     'X-UKUI-FcitxLiquid=true\n'+('NoDisplay=true\nX-Kylin-Lqui-Settings-Alias=true\n' if (Path.home()/'.local/bin/kylin-lqui-settings').is_file() else ''))

def install_branding():
    """User-local Fcitx metadata override. Keep the system addon and IM id intact."""
    source = Path('/usr/share/fcitx/inputmethod/rime.conf')
    target = CONFIG_HOME / 'fcitx/inputmethod/rime.conf'
    if source.exists():
        original = target.read_text() if target.exists() else source.read_text()
        # Keep localized fields distinct while using the same product name.
        updated = re.sub(r'(?m)^(Name(?:\[[^\]]+\])?)=.*$', lambda m: m.group(1)+'=RIME液态输入法', original)
        updated = re.sub(r'(?m)^IconName=.*$', 'IconName=rime-liquid', updated)
        if updated != original or not target.exists():
            target.parent.mkdir(parents=True,exist_ok=True)
            if target.exists():
                backup=target.with_name('rime.conf.before-liquid')
                if not backup.exists():shutil.copy2(target,backup)
            target.write_text(updated)
    icon = ROOT / 'assets/tray/settings.png'
    if icon.exists():
        target_icon=DATA_HOME/'icons/hicolor/512x512/apps/rime-liquid.png'
        target_icon.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(icon,target_icon)
    install_settings_entry()
    if AUTOSTART.exists() and 'X-UKUI-FcitxLiquid=true' in AUTOSTART.read_text():
        text=AUTOSTART.read_text()
        AUTOSTART.write_text(re.sub(r'(?m)^Name=.*$', 'Name=RIME液态输入法',text))

@locked_preference
def set_rime_page_size(count, config_home=CONFIG_HOME):
    """Change the real Rime page size, retaining every unrelated patch key."""
    import yaml
    count=int(count)
    if not 1 <= count <= 10:raise ValueError('候选数量必须为 1–10')
    target=Path(config_home)/'fcitx/rime/default.custom.yaml'
    original=target.read_text() if target.exists() else ''
    data=yaml.safe_load(original) or {}
    if not isinstance(data,dict):raise ValueError('Rime 配置必须为 YAML 映射，未写入任何内容')
    patch=data.setdefault('patch',{})
    if not isinstance(patch,dict):raise ValueError('现有 patch 不是映射，未写入任何内容')
    nested=patch.get('menu',{})
    if not isinstance(nested,dict):raise ValueError('现有 menu 不是映射，未写入任何内容')
    current=patch.get('menu/page_size',nested.get('page_size'))
    if current==count:
        print('Rime page size unchanged:',count);return
    patch['menu/page_size']=count
    if 'page_size' in nested:nested['page_size']=count
    # Preserve comments/format for the usual single flat preference. Fall back
    # to a safe YAML round trip for nested configurations and new patch keys.
    pattern=r'(?m)^(\s+menu/page_size:\s*)\d+(\s*(?:#.*)?)$'
    if len(re.findall(pattern,original))==1 and not nested and 'menu/page_size' in (yaml.safe_load(original) or {}).get('patch',{}):
        updated=re.sub(pattern,lambda m:m.group(1)+str(count)+m.group(2),original)
    else:updated=yaml.safe_dump(data,allow_unicode=True,sort_keys=False)
    if yaml.safe_load(updated)!=data:updated=yaml.safe_dump(data,allow_unicode=True,sort_keys=False)
    # Back up only when a change is necessary. Write and replace atomically.
    target.parent.mkdir(parents=True,exist_ok=True)
    if target.exists():
        backup=target.parent/'liquid-settings-backups'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f.yaml')
        backup.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(target,backup)
    fd,temporary=tempfile.mkstemp(prefix='.liquid-page-',dir=str(target.parent))
    try:
        with os.fdopen(fd,'w') as output:output.write(updated)
        os.replace(temporary,target)
    finally:
        if os.path.exists(temporary):os.unlink(temporary)
    print('Rime page size:',count)

def ensure_config():
    with settings_lock(CONFIG_HOME):
        _recover_settings_transaction(CONFIG_HOME)
        _ensure_config_locked()

def _ensure_config_locked():
    USER_CONFIG.parent.mkdir(parents=True, exist_ok=True)
    if not USER_CONFIG.exists():
        if not CONFIG_TEMPLATE.is_file():
            raise RuntimeError('Missing configuration template: ' + str(CONFIG_TEMPLATE))
        shutil.copy2(CONFIG_TEMPLATE, USER_CONFIG)
        print('Created:', USER_CONFIG)

@locked_preference
def set_rime_pinyin(enabled, config_home=CONFIG_HOME):
    """Expose the engine's own dictionary pronunciation; retain compatibility fixes."""
    import copy, yaml
    target=Path(config_home)/'fcitx/rime/rime_ice.custom.yaml'
    original=target.read_text() if target.exists() else ''
    data=yaml.safe_load(original) or {}
    if not isinstance(data,dict):raise ValueError('Rime 方案配置不是映射，未写入')
    before_data=copy.deepcopy(data)
    patch=data.setdefault('patch',{})
    if not isinstance(patch,dict):raise ValueError('现有方案 patch 不是映射，未写入')
    nested=patch.get('translator',{})
    if not isinstance(nested,dict):raise ValueError('现有 translator 不是映射，未写入')
    formats=['xform/^/［/','xform/$/］/'] if enabled else ['xform/.+//']
    patch['translator/always_show_comments']=bool(enabled)
    patch['translator/comment_format']=formats
    if 'always_show_comments' in nested:nested['always_show_comments']=bool(enabled)
    if 'comment_format' in nested:nested['comment_format']=formats
    if data==before_data:return False
    updated=yaml.safe_dump(data,allow_unicode=True,sort_keys=False)
    target.parent.mkdir(parents=True,exist_ok=True)
    if target.exists():
        backup=target.parent/'liquid-settings-backups'/('rime_ice-'+datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f.yaml'))
        backup.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(target,backup)
    fd,temporary=tempfile.mkstemp(prefix='.liquid-pinyin-',dir=str(target.parent))
    try:
        with os.fdopen(fd,'w') as output:output.write(updated)
        os.replace(temporary,target)
    finally:
        if os.path.exists(temporary):os.unlink(temporary)
    return True

def sync_rime_pinyin():
    with settings_lock(CONFIG_HOME):_sync_rime_pinyin_locked()

def _sync_rime_pinyin_locked():
    recover_settings_transaction(CONFIG_HOME)
    if not (CONFIG_HOME/'fcitx/rime/rime_ice.schema.yaml').exists():return
    settings=configparser.RawConfigParser();settings.read(str(USER_CONFIG),encoding='utf-8')
    enabled=settings.getboolean('Interface','ShowCandidatePinyin',fallback=True)
    if set_rime_pinyin(enabled):
        result=call('org.kde.impanel','/org/ukui/FcitxLiquid','org.ukui.FcitxLiquid.ReloadRime')
        if result.returncode:raise RuntimeError('拼音设置已保存，Rime 重新部署请求失败：'+result.stderr)

def call(dest, path, method, *args):
    return subprocess.run(['gdbus', 'call', '--session', '--dest', dest,
                           '--object-path', path, '--method', method, *args],
                          text=True, capture_output=True, timeout=6)

def status():
    return call('org.kde.impanel', '/org/ukui/FcitxLiquid', 'org.ukui.FcitxLiquid.Status')

def ui():
    return call('org.fcitx.Fcitx', '/inputmethod', 'org.fcitx.Fcitx.InputMethod.GetCurrentUI')

def stop():
    if status().returncode == 0:
        result = call('org.kde.impanel', '/org/ukui/FcitxLiquid', 'org.ukui.FcitxLiquid.Quit')
        if result.returncode:
            raise RuntimeError(result.stderr)
        for _ in range(30):
            owner = call('org.freedesktop.DBus', '/org/freedesktop/DBus',
                         'org.freedesktop.DBus.NameHasOwner', 'org.kde.impanel')
            # The control object can disappear before the process releases
            # its bus name; wait for that release before starting a new panel.
            if owner.returncode == 0 and 'false' in owner.stdout:
                break
            time.sleep(.1)
        else:
            raise RuntimeError('Panel did not exit')
    print('Fcitx UI:', ui().stdout.strip())

FCITX_USER_UNIT = CONFIG_HOME / 'systemd/user/fcitx-liquid-panel.service'


def session_template(filename):
    # Installed releases carry an immutable copy of the integration templates.
    directory = ROOT / 'systemd'
    if not directory.is_dir():
        directory = ROOT.parent / 'ukui-liquid-desktop/integration/systemd'
    return (directory / filename).read_bytes()


def ensure_systemd_unit():
    content = session_template(FCITX_USER_UNIT.name)
    if FCITX_USER_UNIT.is_symlink():
        raise RuntimeError('拒绝覆盖链接形式的用户单元')
    # apply must not downgrade a newer integration unit or erase local edits.
    # Only the versioned systemd installer upgrades an existing unit.
    if FCITX_USER_UNIT.exists():
        if b'Kylin-LQUI Fcitx Liquid Candidate Panel' not in FCITX_USER_UNIT.read_bytes():
            raise RuntimeError('已有非托管输入法服务，未覆盖')
    else:
        _atomic_bytes(FCITX_USER_UNIT, content)
        subprocess.run(['systemctl', '--user', 'daemon-reload'], check=True)
    subprocess.run(['systemctl', '--user', 'enable', FCITX_USER_UNIT.name], check=True)


def start():
    install_branding()
    ensure_config()
    if status().returncode == 0:
        sync_rime_pinyin()
        print('Liquid panel is already running')
        return
    if not BINARY.is_file():
        raise RuntimeError('Build fcitx-liquid-panel first')
    owner = call('org.freedesktop.DBus', '/org/freedesktop/DBus',
                 'org.freedesktop.DBus.NameHasOwner', 'org.kde.impanel')
    if 'true' in owner.stdout:
        raise RuntimeError('Another input panel owns org.kde.impanel; leaving it untouched')
    installed = Path.home() / '.local/lib/fcitx-liquid-panel/current/build/fcitx-liquid-panel'
    if installed.is_file() and FCITX_USER_UNIT.exists():
        subprocess.run(['systemctl', '--user', 'start', 'fcitx-liquid-panel.service'], check=False)
        for _ in range(50):
            if status().returncode == 0:
                sync_rime_pinyin()
                print('Liquid panel started via systemd --user')
                print('Fcitx UI:', ui().stdout.strip())
                return
            time.sleep(.1)
        raise RuntimeError('Panel startup timed out')
    env = os.environ.copy()
    env['QT_QPA_PLATFORM'] = 'xcb'
    env['QT_QPA_PLATFORMTHEME'] = ''
    env['QT_STYLE_OVERRIDE'] = 'Fusion'
    STATE.mkdir(parents=True, exist_ok=True)
    with (STATE / 'panel.log').open('ab') as log:
        child = subprocess.Popen([str(BINARY)], stdin=subprocess.DEVNULL, stdout=log,
                                 stderr=log, env=env, start_new_session=True, cwd=ROOT)
    for _ in range(50):
        if child.poll() is not None:
            raise RuntimeError('Panel startup failed; see ' + str(STATE / 'panel.log'))
        if status().returncode == 0:
            sync_rime_pinyin()
            print('Liquid panel started:', child.pid)
            print('Fcitx UI:', ui().stdout.strip())
            return
        time.sleep(.1)
    raise RuntimeError('Panel startup timed out')

def apply():
    if AUTOSTART.is_symlink() or (AUTOSTART.exists() and 'X-UKUI-FcitxLiquid=true' not in AUTOSTART.read_text()):
        raise RuntimeError('已有非托管自启动条目，未覆盖')
    # Preserve a reviewable baseline, but restoration never overwrites user data.
    backup = ROOT / 'backups' / datetime.datetime.now().strftime('%Y%m%d-%H%M%S')
    backup.mkdir(parents=True)
    base = Path.home() / '.config/fcitx'
    for relative in ['config', 'profile', 'conf/fcitx-classic-ui.config']:
        src = base / relative
        if src.is_file():
            dst = backup / relative
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, dst)
    (backup / 'before.json').write_text(json.dumps({'ui': ui().stdout.strip()}, ensure_ascii=False, indent=2))
    ensure_systemd_unit()
    start()
    # Wait for the live protocol handshake before persisting login startup.
    for _ in range(40):
        if 'fcitx-kimpanel-ui' in ui().stdout:
            break
        time.sleep(.1)
    else:
        stop()
        raise RuntimeError('Fcitx did not switch to Kimpanel; startup was not installed')
    AUTOSTART.parent.mkdir(parents=True, exist_ok=True)
    _atomic_bytes(AUTOSTART, session_template('fcitx-liquid-panel-user.desktop'))
    install_settings_entry()
    print('Installed:', AUTOSTART)
    print('Baseline:', backup)

def settings():
    install_settings_entry()
    start()
    result = call('org.kde.impanel', '/org/ukui/FcitxLiquid', 'org.ukui.FcitxLiquid.ShowSettings')
    if result.returncode:
        raise RuntimeError(result.stderr)

def restart():
    stop()
    start()

def restore():
    if AUTOSTART.is_symlink() or (AUTOSTART.exists() and 'X-UKUI-FcitxLiquid=true' not in AUTOSTART.read_text()):
        raise RuntimeError('Autostart entry is not ours; refusing to remove it')
    if FCITX_USER_UNIT.is_file() and 'Kylin-LQUI Fcitx Liquid Candidate Panel' in FCITX_USER_UNIT.read_text():
        subprocess.run(['systemctl', '--user', 'disable', '--now', FCITX_USER_UNIT.name], check=True)
    if AUTOSTART.exists():
        AUTOSTART.unlink()
    stop()
    print('Restored the existing classic skin; Rime data was not changed')

if __name__ == '__main__':
    mode = sys.argv[1] if len(sys.argv) > 1 else 'status'
    try:
        if mode == 'status':
            result = status()
            print(result.stdout.strip() if result.returncode == 0 else 'Liquid panel is stopped')
            print('Fcitx UI:', ui().stdout.strip())
        elif mode == 'rime-ordering':
            print(json.dumps(read_rime_ordering(), ensure_ascii=False))
        elif mode == 'rime-page-size':
            set_rime_page_size(sys.argv[2])
        elif mode == 'rime-pinyin':
            if sys.argv[2] not in ('true','false'):raise ValueError('拼音显示应为 true 或 false')
            print(json.dumps({'changed':set_rime_pinyin(sys.argv[2]=='true')}))
        elif mode == 'save-settings':
            print(json.dumps(apply_settings_transaction(json.load(sys.stdin))))
        elif mode == 'branding':
            install_branding()
        elif mode in ('apply', 'start', 'stop', 'restart', 'restore', 'settings'):
            globals()[mode]()
        else:
            raise RuntimeError('Use apply, start, stop, restart, restore, settings, branding or status')
    except Exception as error:
        if isinstance(error, (RuntimeError, ValueError, TypeError, IndexError, OSError, subprocess.SubprocessError)) or type(error).__module__.startswith('yaml'):
            print(str(error), file=sys.stderr)
            sys.exit(1)
        raise
