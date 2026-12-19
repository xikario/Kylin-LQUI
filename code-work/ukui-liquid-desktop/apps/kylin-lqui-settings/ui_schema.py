"""Optional presentation metadata. Native runtime IDs remain the write protocol."""
from collections import Counter
from copy import deepcopy
import json
import math
import re
from html.parser import HTMLParser


class _HelpText(HTMLParser):
    def __init__(self):super().__init__(convert_charrefs=True);self.parts=[];self.hidden=0
    def handle_starttag(self,tag,attrs):
        if tag in ('script','style'):self.hidden+=1
        elif tag in ('br','p','div','li') and not self.hidden:self.parts.append('\n')
    def handle_endtag(self,tag):
        if tag in ('script','style'):self.hidden=max(0,self.hidden-1)
        elif tag in ('p','div','li') and not self.hidden:self.parts.append('\n')
    def handle_data(self,data):
        if not self.hidden:self.parts.append(data)


def plain_help(value):
    text=str(value or '')
    if not re.search(r'</?(?:b|br|p|div|span|strong|em|i|ul|li|a|script|style)(?:\s|/?>)',text,re.I):return text
    parser=_HelpText();parser.feed(text)
    return '\n'.join(line.strip() for line in ''.join(parser.parts).splitlines() if line.strip())


def navigation_pages(module,pages):
    """Known desktop subpages nest under their real, still-selectable page."""
    available={p['id'] for p in pages};parents={}
    for page in pages:
        key=page['id'];parent=''
        if module=='fences':
            if key.startswith('fence:') or page.get('group')=='分区':parent='layout'
            elif key in ('topbar','monitor','clock','activity','music','calendar','sync'):parent='widgets'
        parents[key]=parent if parent in available and parent!=key else ''
    ordered=[]
    for page in pages:
        if parents[page['id']]:continue
        children=[p for p in pages if parents[p['id']]==page['id']]
        ordered.append((page,'',bool(children)))
        ordered.extend((child,page['id'],False) for child in children)
    return ordered

ROLES = {'control', 'label', 'help', 'detail', 'warning', 'status', 'heading', 'preview', 'action'}
COMPONENTS = {'auto', 'file-picker', 'preview', 'plugin-row', 'guide-topic'}
KINDS = {'boolean', 'number', 'text', 'multiline', 'choice', 'tabs', 'list', 'action', 'toggle', 'note', 'heading', 'preview'}


def stable_key(module, page, field, fields, instance=0):
    name = field.get('name')
    if isinstance(name, str) and name and sum(f.get('name') == name for f in fields) == 1:
        ui = field.get('_ui', field.get('ui', {}))
        return (module, page, name, ui.get('entity', '') if isinstance(ui, dict) else '')
    return (module, page, '@instance:' + str(instance), str(field.get('id', '')))


def validate_ui_metadata(data):
    """Page errors disable all metadata; field errors affect only that field.

    Diagnostics contain fixed codes and indices, never values/labels/paths.
    """
    errors = []
    ui = data.get('ui')
    if not isinstance(ui, dict) or type(ui.get('version')) is not int or ui['version'] != 1:
        return False, [], [{'code': 'legacy-or-unsupported-version'}]
    groups = ui.get('groups', [])
    if not isinstance(groups, list):
        return False, [], [{'code': 'invalid-groups'}]
    keys = set()
    for group in groups:
        if (not isinstance(group, dict) or not isinstance(group.get('key'), str) or not group['key']
                or group['key'] in keys or not isinstance(group.get('title', ''), str)
                or type(group.get('order', 0)) is not int or type(group.get('columns', 1)) is not int
                or group.get('columns', 1) not in (1, 2)):
            return False, [], [{'code': 'invalid-or-duplicate-group'}]
        keys.add(group['key'])
    return True, groups, errors


def _field_ui(field, names, groups, index, errors):
    ui = field.get('ui', {})
    if not isinstance(ui, dict):
        errors.append({'code': 'invalid-field-ui', 'index': index})
        return {}
    result = {}
    for key in ('group', 'row', 'role', 'for', 'component', 'emphasis', 'entity', 'alt'):
        if key in ui:
            if not isinstance(ui[key], str):
                errors.append({'code': 'invalid-field-type', 'index': index})
                return {}
            result[key] = ui[key]
    if 'order' in ui:
        if type(ui['order']) is not int:
            errors.append({'code': 'invalid-order', 'index': index})
            return {}
        result['order'] = ui['order']
    if 'collapsible' in ui:
        if type(ui['collapsible']) is not bool:
            errors.append({'code': 'invalid-collapsible', 'index': index})
            return {}
        result['collapsible'] = ui['collapsible']
    if result.get('component', 'auto') not in COMPONENTS:
        result.pop('component', None)
    if result.get('role', 'control') not in ROLES:
        result.pop('role', None)
    if result.get('emphasis', 'normal') not in ('normal', 'primary', 'destructive'):
        result.pop('emphasis', None)
    if result.get('group') and result['group'] not in groups:
        errors.append({'code': 'missing-group', 'index': index})
        result.pop('group')
    owner = result.get('for')
    if owner:
        if names[owner] != 1:
            errors.append({'code': 'missing-or-ambiguous-owner', 'index': index})
            result.pop('for')
            result['collapsible'] = False
    condition = ui.get('visibleWhen')
    if condition is not None:
        if (isinstance(condition, dict) and isinstance(condition.get('name'), str)
                and names[condition['name']] == 1 and 'equals' in condition
                and type(condition['equals']) in (bool, int, str, float, type(None))
                and (type(condition['equals']) is not float or math.isfinite(condition['equals']))):
            result['visibleWhen'] = {'name': condition['name'], 'equals': condition['equals']}
        else:
            errors.append({'code': 'invalid-visible-condition', 'index': index})
    return result


def _native_captions(fields, module, page):
    """Repair legacy form exports, keeping every writable runtime ID intact."""
    if module == 'input':
        for f in fields:
            if f['kind'] == 'action' and f['name'].startswith('Colors/'):
                caption, separator, value = f.get('label', '').rpartition(' · ')
                if separator and re.fullmatch(r'#[a-fA-F0-9]{8}', value):
                    f['label'] = caption.replace('（支持透明度）', '')
                    f['help'] = '当前颜色 ' + value + '，可调整透明度。'
                    f['_swatch'] = value
        return
    if module not in ('fences', 'space', 'panel'):
        return
    tab = next((f for f in fields if f['kind'] == 'tabs'), {})
    index = tab.get('value')
    options = tab.get('options', [])
    section = options[index] if type(index) is int and 0 <= index < len(options) else ''
    labels = {
        'fenceTitleEdit': '分区名称', 'fenceOpacity': '分区不透明度',
        'musicDetectedClients': '正在运行的播放器', 'musicClientName': '显示名称',
        'musicClientService': 'MPRIS 服务名', 'musicClientProgram': '启动程序',
        'musicClientArguments': '启动参数', 'liquidPanelCenteredLength': '基础长度',
        'liquidDockMaximumLength': '延长上限',
    }
    duplicates = set()
    if module == 'fences' and page == 'music':
        for name, title in [('musicClientName', '显示名称'), ('musicClientService', 'MPRIS 名称'),
                            ('musicClientProgram', '启动程序'), ('musicClientArguments', '启动参数')]:
            if any(f['name'] == name for f in fields):
                duplicates.add(title)
    if module == 'space':
        # Older services send a horizontal layout's label after the editor.
        # Match the tab and type, never a numeric ID or field position.
        for f in fields:
            kind = f['kind']
            if f['name'] == 'settingsPageTitle' and kind == 'note':
                f['_absorbed'] = 'page-title'
            if f['name'] == 'primarySettingsButton':
                f['_ui']['row'] = 'space-save'
            if section == '更新策略':
                if kind == 'choice':
                    f['label'] = '更新方式'
                    duplicates.add('更新方式：')
                elif kind == 'number' and '分钟' in f.get('suffix', ''):
                    f['label'] = '定时更新间隔'
            elif section == '知识库':
                if kind == 'text' and f.get('readOnly'):
                    f['label'] = '知识库位置'
                    duplicates.add('保存位置：')
                elif kind == 'number' and f.get('min') in (0, 600):
                    f['label'] = '片段长度' if f['min'] == 600 else '上下文重叠'
                    duplicates.add(f['label'] + '：')
            elif section == '数据源' and kind == 'text':
                f['label'] = '数据源配置文件'
                duplicates.add('外部数据源：')
            elif section == 'Skill' and kind == 'text' and f.get('readOnly'):
                f['label'] = 'Skill 路径'
                f['help'] = ''
            elif section == '文件格式' and kind == 'note' and f.get('value') in ('索引格式白名单', '匹配文件显示格式'):
                f['kind'] = f['_role'] = 'heading'
            elif section == '外观' and kind == 'toggle':
                f['_themeOption'] = True
            if kind == 'note' and '太阳/月亮按钮' in str(f.get('value','')):
                f['value']='点击“保存设置”后，AI 空间将沿用所选主题。'
    for i, f in enumerate(fields):
        if f['name'] in labels:
            f['label'] = labels[f['name']]
        if f['name'] == 'fenceOpacity':
            f['suffix'] = '%'
        if (f['name'] == 'desktopFontColor' or (page.startswith('fence:') and f['kind'] == 'action')) and re.fullmatch(r'#[0-9a-fA-F]{6}', f.get('label', '')):
            f['_swatch'] = f['label']
            f['label'] = '文字颜色…'
        if f['kind'] == 'note' and str(f.get('value')) in duplicates:
            f['_absorbed'] = 'page-title'
        if f['kind'] == 'boolean' and f.get('label','').startswith('随 Fences 启动：'):
            f['label'] = '随 Fences 启动'
        if f['kind'] == 'number' and f['name'] in ('iconGlassStrength', 'liquidPanelCenteredLength', 'liquidDockMaximumLength'):
            f['suffix'] = '%'
            if i+1 < len(fields) and fields[i+1]['kind'] == 'note' and fields[i+1].get('value') == str(f.get('value'))+'%':
                fields[i+1]['_absorbed'] = 'page-title'
        if f['kind'] in ('number', 'text', 'choice'):
            f['label'] = f.get('label','').rstrip('：')


def normalize_page(data, module='', page='', instance=0):
    valid, definitions, errors = validate_ui_metadata(data)
    fields = deepcopy(data.get('fields', []))
    names = Counter(f.get('name') for f in fields if isinstance(f.get('name'), str) and f.get('name'))
    known_groups = {g['key'] for g in definitions}
    for index, field in enumerate(fields):
        field['help']=plain_help(field.get('help',''))
        if field.get('kind')=='preview' and field.get('previewRect'):
            field.setdefault('previewScale',1.0)
            if module=='fences' and page=='topbar':field['previewStatus']='示例读数'
        # Tooltip authors often repeat the already-visible field caption.
        lines=field['help'].splitlines()
        if len(lines)>1 and lines[0].strip()==str(field.get('label','')).strip():field['help']='\n'.join(lines[1:])
        if field.get('kind') in ('note','heading'):field['value']=plain_help(field.get('value',''))
        if not isinstance(field.get('name'),str):field['name']=''
        if not isinstance(field.get('kind'),str):field['kind']='unsupported'
        field['_ui'] = _field_ui(field, names, known_groups, index, errors) if valid else {}
        field['_index'] = index
        field['_stable'] = isinstance(field.get('name'), str) and bool(field['name']) and names[field['name']] == 1
        field['_key'] = stable_key(module, page, field, fields, instance)
        field['_role'] = field['_ui'].get('role') or {
            'note': 'help', 'heading': 'heading', 'preview': 'preview', 'action': 'action'
        }.get(field.get('kind'), 'control')
        if field.get('secret'):
            field['value'] = ''
            field['_ui'].pop('alt', None)
        field['_unsupported'] = field.get('kind') not in KINDS
    _native_captions(fields, module, page)
    # Only add a sheet when the provider does not already prompt natively.
    confirms = {
        'monitorVisualResetDefaults': '恢复样式、卡片尺寸、标题、字体、透明度和光感。保留采样、排序、自启动和位置。',
        'activitySamplingResetDefaults': '将开启应用记录和资源采样，间隔为 10 秒。保留现有历史和日志保留期限。',
        'fencesAppearanceResetDefaults': '关闭分区玻璃，恢复均衡通透度和标准动画。不会改变壁纸、文件或分区。',
        'desktopFontResetDefaults': '恢复桌面字体、字号、字重和颜色。保留各分区单独设置的字体。',
        'desktopGridResetDefaults': '恢复 18 × 11 网格和 100% 图标尺寸，保留文件与分区。',
        'restoreAppearanceDefaults': '立即恢复 AI 小站窗口、字号、翻译语言、常驻和休眠等日常选项。保留连接设置、模型和聊天记录。',
    }
    for field in fields:
        if field['kind'] == 'action' and field['name'] in confirms:
            field.setdefault('confirm', confirms[field['name']])
    normalized = {'fields': fields, 'metadata': valid, 'diagnostics': errors,
                  'layout': data.get('ui', {}).get('layout', 'grouped') if valid else 'grouped',
                  'definitions': definitions if valid else []}
    if normalized['layout'] not in ('grouped', 'plugin-list'):
        normalized['layout'] = 'grouped'
    normalized['groups'] = build_groups(normalized)
    if module=='ai' and page=='general':normalized['groups']=reply_profile_groups(normalized)
    if module=='panel' and page=='effects' and not valid:
        motion=window_effect_groups(fields)
        if motion:
            normalized['layout']='window-effects'
            normalized['groups']=motion
    return normalized


def window_effect_groups(fields):
    """Arrange the existing UKUI controls; their owners still validate every change."""
    named={f['name']:f for f in fields if f['_stable']}
    required={'liquidWindowMagicLamp':'boolean', 'liquidWindowMagicDuration':'number',
              'liquidWindowMagicReset':'action', 'liquidWindowMaximize':'boolean',
              'liquidWindowBackendInfo':'note', 'liquidWindowBackendTrial':'action',
              'liquidWindowBackendRestore':'action', 'liquidWindowEffectsStatus':'note'}
    if any(named.get(name,{}).get('kind')!=kind for name,kind in required.items()):
        return []
    remaining=[f for f in fields if f['name'] not in required]
    if any(f['kind']!='note' for f in remaining):
        return []

    def row(part,items):
        return {'key':part, 'effectPart':part, 'actions':False, 'entity':'', 'order':0,
                'fields':items, 'attachments':[]}

    rows=[row('minimize',[named['liquidWindowMagicLamp']]),
          row('duration',[named['liquidWindowMagicDuration'],named['liquidWindowMagicReset']]),
          row('maximize',[named['liquidWindowMaximize']]),
          row('feedback',[named['liquidWindowEffectsStatus']])]
    advanced=[named['liquidWindowBackendInfo'],*remaining,named['liquidWindowBackendTrial'],named['liquidWindowBackendRestore']]
    return [{'key':'motion','title':'','columns':1,'rows':rows,'sourceHeadings':[]},
            {'key':'backend','title':'','columns':1,'rows':[row('backend',advanced)],'sourceHeadings':[]}]


def reply_profile_groups(page):
    """Present the two known Codex profiles without changing native field ids."""
    groups=page['groups'];fields=page['fields'];by_name={f.get('name'):f for f in fields if f.get('_stable')}
    required={'settingDefaultReplyMode','settingModel','settingEffort','settingQuickModel','settingQuickEffort'}
    if len(groups)!=1 or groups[0]['sourceHeadings'] or not required.issubset(by_name):return groups
    choice=by_name['settingDefaultReplyMode']
    if choice['kind']!='choice' or choice.get('options')!=['普通思考','快问快答'] or choice.get('editable'):return groups
    ordinary={'settingModel','settingEffort','settingNormalFast','cliModelStatus'}
    quick={'settingQuickModel','settingQuickEffort','settingQuickFast','quickModelStatus'}
    shared={'cliModelReference','refreshModels'}
    default={'settingDefaultReplyMode','replyModeHelp'};rows=groups[0]['rows'];buckets={'normal':[],'quick':[],'default':[],'shared':[],'before':[],'after':[]};started=False
    for row in rows:
        names={f.get('name') for f in row['fields']}
        target='normal' if names<=ordinary else 'quick' if names<=quick else 'default' if names<=default else 'shared' if names<=shared else ''
        if target:started=True;buckets[target].append(row)
        else:buckets['after' if started else 'before'].append(row)
    if not all(buckets[k] for k in ('normal','quick','default')):return groups
    selector=next(r for r in buckets['default'] if choice in r['fields'])
    for row in buckets['default']:
        if row is selector:continue
        for field in row['fields']:
            field['_absorbed']='associated-description';field['_role']='help';selector['attachments'].append(field)
    buckets['default']=[selector]
    slots={'settingModel':0,'settingQuickModel':0,'settingEffort':1,'settingQuickEffort':1,'settingNormalFast':2,'settingQuickFast':2,'cliModelStatus':3,'quickModelStatus':3}
    for key in ('normal','quick'):
        for row in buckets[key]:row['profileSlot']=min(slots[f['name']] for f in row['fields'])
        buckets[key].sort(key=lambda row:row['profileSlot'])
    choice['_radio_choices']=True
    result=[]
    for key in ('before','default','normal','quick','shared','after'):
        if not buckets[key]:continue
        group={**groups[0],'key':'@reply:'+key,'rows':buckets[key],'sourceHeadings':[],'title':''}
        if key in ('normal','quick'):group['profileColumn']=0 if key=='normal' else 1
        result.append(group)
    return result


def build_groups(page):
    groups = [{**g, 'rows': [], 'sourceHeadings': []} for g in page['definitions']]
    by_group = {g['key']: g for g in groups}
    by_name = {f['name']: f for f in page['fields'] if f.get('_stable')}
    attachments = {}
    for field in page['fields']:
        owner = field['_ui'].get('for')
        if owner:
            target=by_name.get(owner);target_ui=target['_ui'] if target else {}
            ordinary=target and target['kind'] in {'boolean','number','text','multiline','choice','tabs','list','toggle'} and not target.get('secret') and not target_ui.get('entity') and not str(target.get('name','')).startswith('liquidMaterialPreset_')
            shared=target_ui.get('row') and any(other is not target and other['_ui'].get('row')==target_ui['row'] and other['_ui'].get('group')==target_ui.get('group') and not other['_ui'].get('for') for other in page['fields'])
            if not ordinary or shared or field['kind'] not in {'note','heading'} or field['_role'] not in {'label','help','detail'}:
                field['_ui'].pop('for',None);field['_ui']['collapsible']=False;page['diagnostics'].append({'code':'unsupported-description-owner','index':field['_index']});continue
            attachments.setdefault(owner, []).append(field)
            field['_absorbed'] = 'associated-description'
    legacy_group = None
    row_maps = {}
    for field in page['fields']:
        if field.get('_absorbed'):
            continue
        ui = field['_ui']
        if field.get('name') == 'pageHeading' and field.get('kind') == 'heading':
            field['_absorbed'] = 'page-title'
            continue
        group = by_group.get(ui.get('group'))
        if group is not None and field['_role'] == 'heading' and not ui.get('entity'):
            group['sourceHeadings'].append(field)
            field['_absorbed'] = 'group-title'
            continue
        if group is None:
            if legacy_group is None or (field.get('kind') == 'heading' and not ui):
                legacy_group = {'key': '@legacy:' + str(field['_index']),
                                'title': str(field.get('value', '')) if field.get('kind') == 'heading' else '',
                                'order': 100000 + field['_index'], 'columns': 1, 'rows': [], 'sourceHeadings': []}
                groups.append(legacy_group)
                if field.get('kind') == 'heading':
                    field['_absorbed'] = 'group-title'
                    legacy_group['sourceHeadings'].append(field)
                    continue
            group = legacy_group
        row_key = ui.get('entity') or ui.get('row')
        mapping = row_maps.setdefault(group['key'], {})
        if row_key and row_key in mapping:
            row = mapping[row_key]
        elif (field.get('kind') == 'action' or field.get('kind') == 'toggle' and str(field.get('name','')).startswith('liquidMaterialPreset_')) and group['rows'] and group['rows'][-1].get('actions') and not row_key and group['rows'][-1]['key'] != 'space-save':
            row = group['rows'][-1]
        else:
            row = {'key': row_key or field['_key'], 'fields': [], 'attachments': [],
                   'order': ui.get('order', field['_index']), 'actions': field.get('kind') == 'action' or field.get('kind') == 'toggle' and str(field.get('name','')).startswith('liquidMaterialPreset_'),
                   'entity': ui.get('entity', '')}
            group['rows'].append(row)
            if row_key:
                mapping[row_key] = row
        row['fields'].append(field)
        row['attachments'].extend(attachments.get(field.get('name'), []))
    if page['metadata']:
        groups.sort(key=lambda g: g.get('order', 0))
        for group in groups:
            group['rows'].sort(key=lambda row: row['order'])
    return groups


def presentation_rows(row):
    """Unknown row combinations fall back to one visible field per row."""
    if any(f['_ui'].get('component')=='guide-topic' for f in row['fields']):
        if sum(f['kind']=='note' for f in row['fields'])==1 and all(f['kind'] in ('note','action') for f in row['fields']):
            return [row]
    if row.get('effectPart'):return [row]
    fields=row['fields'];kinds=[f['kind'] for f in fields]
    if (row['key'] == 'station-link' and kinds == ['note', 'action']
            and [f['id'] for f in fields] == ['model-note', 'open-station']):
        return [dict(row, stationLink=True)]
    if row.get('entity'):
        plugin=kinds.count('heading')==1 and kinds.count('boolean')<=1 and all(f['kind'] in {'heading','boolean'} or f['kind']=='note' and (f['_role']=='detail' or str(f.get('name','')).startswith(('state:','unknown:'))) for f in fields)
        if plugin:return [row]
    else:
        if len(fields)==1 and fields[0].get('_themeOption'):return [dict(row, actions=True)]
        if len(fields)==1 or all(kind in {'note','heading'} for kind in kinds):return [row]
        if row['actions'] and all(kind in {'action','toggle'} for kind in kinds):return [row]
        if kinds.count('preview')==1 and all(f['kind'] in {'preview','note','action'} or f['kind']=='text' and f['_ui'].get('component')=='file-picker' for f in fields):return [row]
    result=[]
    for field in fields:
        result.append({**row,'key':(row['key'],field['_key']),'fields':[field],'entity':'',
                       'actions':field['kind']=='action' or field['kind']=='toggle' and str(field.get('name','')).startswith('liquidMaterialPreset_'),
                       'attachments':[note for note in row['attachments'] if note['_ui'].get('for')==field.get('name')]})
    return result


def pinned_page_row(row, section_title=''):
    """Page commands stay reachable; contextual pickers/presets stay by fields.

    Only a row made entirely of page commands, outside a titled section, is
    pinned. A row such as 添加… / 移除 or 恢复显示 under a list's heading acts on
    that list and must stay next to it, even if one button says 保存/恢复.
    清空 (clear data) is destructive and never joins the page command bar."""
    fields=row['fields']
    if len(fields)==1 and fields[0].get('kind')=='tabs':return True
    if row.get('entity') or row.get('attachments'):return False
    if row['actions'] and all(f['kind']=='action' for f in fields):
        if section_title:return False
        return all(re.match(r'^(应用|保存|恢复|还原|重置|关闭|取消|确定|完成|导入配置|导出配置)',str(f.get('label','')).replace('&','').strip()) for f in fields)
    return bool(fields) and all(f['kind']=='note' and (f['_role']=='status' or f.get('name')=='settingsNote' and f.get('label')=='settingsNote') for f in fields)


def field_visible(field, values):
    condition = field['_ui'].get('visibleWhen')
    if not condition:
        return True
    # JSON booleans and numbers are distinct; never evaluate expressions.
    value = values.get(condition['name'])
    wanted = condition['equals']
    return type(value) is type(wanted) and value == wanted


def searchable_text(field):
    text = [field.get('label', ''), field.get('help', '')]
    if not field.get('secret'):
        kind=field.get('kind');value=field.get('value')
        if kind=='preview':text.extend([field.get('previewStatus',''),field.get('_ui',{}).get('alt','')])
        elif kind=='choice' and field.get('editable') and 'text' in field:text.append(field['text'])
        elif kind in ('choice','tabs') and type(value) is int and 0<=value<len(field.get('options',[])):text.append(field['options'][value])
        elif kind=='list':text.extend(item.get('text','') for item in field.get('items',[]))
        elif type(value) is bool:text.append('开启' if value else '关闭')
        else:text.append(str(value or ''))
    return ' '.join(str(t) for t in text).casefold()


def structural_signature(page):
    fields = []
    for field in page['fields']:
        fields.append({k: v for k, v in field.items() if not k.startswith('_')
                       and k not in ('value', 'help', 'enabled', 'text', 'previewStatus', 'items', 'ui')})
        fields[-1]['ui'] = field['_ui']
    return json.dumps({'fields': fields, 'groups': page['definitions'], 'layout': page['layout']},
                      ensure_ascii=False, sort_keys=True)
