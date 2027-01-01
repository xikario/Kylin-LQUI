#!/usr/bin/python3
"""Kylin-LQUI standalone settings; native module callbacks own configuration."""
import json
import math
import os
import time
import sys
from pathlib import Path
from PyQt5 import QtCore, QtGui, QtWidgets, QtDBus
from backend import Backend, StationPlacement, MODULES, ROOT

from design import STYLE, COLORS, DESCRIPTIONS, NavigationDelegate, Switch, MaterialPreview, DesktopPreview, DragHeader, ImagePreview, WindowHeader, icon, navigation_text, FlowLayout, LiquidNavList
import low_cost_effects

from ui_tokens import application_scale, build_settings_style, sidebar_width, theme_colors
from effects_policy import path as appearance_settings_path
from ui_schema import normalize_page, structural_signature, searchable_text, field_visible, presentation_rows, navigation_pages, pinned_page_row
from ui_components import DownwardCombo, SettingsGroup, SettingRow, ActionRow, DisclosureRow, GuideSteps, GuideTopic, PluginRow, WallpaperPreview, WallpaperFileRow, PathView, StatusLabel, SettingSlider, ActionButton, HelpBubble, RadioChoice, ModeChoiceRow, ProfileColumns, TabNavBar, label
from appearance_preview import AppearancePreview, SAMPLES
from effects_card import GlobalEffectsCard
from fence_studio import FenceScene, MaterialPicker, MaterialRow
import sip
import prompt_sheet
import dashboard
import settings_guide as guide
import effects_policy

_OBSERVED_EVENTS=frozenset((QtCore.QEvent.MouseButtonPress,QtCore.QEvent.KeyPress,QtCore.QEvent.Wheel,QtCore.QEvent.InputMethod,QtCore.QEvent.ApplicationFontChange,QtCore.QEvent.Resize,QtCore.QEvent.FocusIn))

class HelpFilter(QtCore.QObject):
    """Delay helpful descriptions by one second; no native UKUI tooltip arrow."""
    def __init__(self, parent):
        super().__init__(parent)
        self.target = None
        self.timer = QtCore.QTimer(self)
        self.bubble=HelpBubble(parent);self.bubble.hide()
        self.timer.setSingleShot(True)
        self.timer.timeout.connect(self.show)
    def install(self, widget, text):
        if not text: return
        widget.setProperty('helpText', text)
        widget.installEventFilter(self)
        widget.destroyed.connect(self.destroyed_target)
    @QtCore.pyqtSlot()
    def destroyed_target(self):self.cancel()
    def cancel(self, widget=None):
        if widget is None or self.target is widget:
            self.target=None;self.timer.stop()
            if not sip.isdeleted(self.bubble):self.bubble.hide()
            QtWidgets.QToolTip.hideText()
    def eventFilter(self, obj, event):
        if event.type() == QtCore.QEvent.Enter:
            self.target = obj
            self.timer.start(1000)
        elif event.type() in (QtCore.QEvent.Leave, QtCore.QEvent.MouseButtonPress, QtCore.QEvent.Hide):
            self.cancel()
        elif event.type() == QtCore.QEvent.ToolTip:
            return True
        return False
    def show(self):
        if not sip.isdeleted(self.bubble) and self.target and not sip.isdeleted(self.target) and self.target.isVisible():
            if not self.target.property('helpText'):self.cancel();return
            self.bubble.setFont(self.target.font());self.bubble.setText(self.target.property('helpText'));self.bubble.adjustSize()
            # Keep transient hints inside the settings surface. They are not
            # application windows and should never enter the taskbar's X11 list.
            area=self.parent().rect().adjusted(8,8,-8,-8)
            point=self.parent().mapFromGlobal(QtGui.QCursor.pos())+QtCore.QPoint(8,16)
            if point.y()+self.bubble.height()>area.bottom():point.setY(point.y()-self.bubble.height()-36)
            self.bubble.move(max(area.left(),min(point.x(),area.right()-self.bubble.width())),max(area.top(),point.y()))
            self.bubble.show();self.bubble.raise_()

class SettingsWindow(QtWidgets.QMainWindow):
    def __init__(self, backend=None, font_scale=None, station_placement=None, initial_page='overview'):
        super().__init__()
        self.backend=backend or Backend(self)
        self.current='';self.generation=0;self.revision=0;self.busy=False
        self.fields={};self.drafts={};self.signature='';self.request_serial=0
        self.page_cache={};self.page_group_cache={};self.catalog={};self.collapsed=set(MODULES)|{'fences:layout','fences:widgets'}
        self.view_states={};self._render_serial=0;self._rebuilding=False;self._pending_actions=set()
        self._catalog_requests={}
        self._rejected_navigation_click=None
        self._restoring_generation=None;self._updating_visibility=False;self._font_update_queued=False;self._interaction_serial=0;self._ambiguous_native_edit=False
        self._normalized=None;self._page_data={};self._rendered_rows=[];self.groups=[];self._blocked_signature='';self._deferred_fields=set()
        self._explicit_font_scale=font_scale;self.ui_scale=application_scale(QtWidgets.QApplication.font(),font_scale)
        self._last_app_point=QtWidgets.QApplication.font().pointSizeF();self._last_focused_key=None
        self.preferences = QtCore.QSettings(appearance_settings_path(), QtCore.QSettings.IniFormat)
        self.theme = 'dark' if self.preferences.value('settings/theme') == 'dark' else 'light'
        self.setWindowTitle('Kylin-LQUI 设置')
        self.setWindowFlags(QtCore.Qt.Window|QtCore.Qt.FramelessWindowHint|QtCore.Qt.WindowMinimizeButtonHint|QtCore.Qt.WindowMaximizeButtonHint|QtCore.Qt.WindowCloseButtonHint)
        self.setAttribute(QtCore.Qt.WA_TranslucentBackground);self.setWindowIcon(QtGui.QIcon(str(Path(__file__).with_name('icon.svg'))))
        self.resize(1040,740);self.setMinimumSize(720,480)
        screen=QtWidgets.QApplication.screenAt(QtGui.QCursor.pos()) or QtWidgets.QApplication.primaryScreen()
        if screen:
            area=screen.availableGeometry().adjusted(10,10,-10,-10);self.resize(self.size().boundedTo(area.size()));self.move(area.center()-self.rect().center())
        self.help=HelpFilter(self)
        body=QtWidgets.QWidget();body.setObjectName('body');self.setCentralWidget(body)
        shell=QtWidgets.QVBoxLayout(body);shell.setContentsMargins(1,1,1,1);shell.setSpacing(0)
        self.search=QtWidgets.QLineEdit();self.search.setObjectName('search');self.search.setPlaceholderText('搜索全部设置，如“任务栏长度”');self.search.setClearButtonEnabled(True);self.search.setAccessibleName('搜索设置')
        self.window_header=WindowHeader(self,self.search);shell.addWidget(self.window_header)
        self.window_header.theme_button.clicked.connect(self.toggle_theme)
        self.apply_ui_style()
        for button in self.window_header.findChildren(QtWidgets.QToolButton):self.help.install(button,button.toolTip());button.setAccessibleName(button.toolTip())
        split=QtWidgets.QHBoxLayout();split.setSpacing(0);shell.addLayout(split,1)
        self.sidebar=QtWidgets.QFrame();self.sidebar.setObjectName('sidebar')
        left=QtWidgets.QVBoxLayout(self.sidebar);left.setContentsMargins(8,12,8,12);left.setSpacing(8)
        self._deferred_page_reply = None
        self.navigation=LiquidNavList();self.navigation.setObjectName('navigation');self.navigation.setItemDelegate(NavigationDelegate(self.navigation));self.navigation.setMouseTracking(True);self.navigation.setHorizontalScrollBarPolicy(QtCore.Qt.ScrollBarAlwaysOff);left.addWidget(self.navigation,1)
        self.navigation.morphFinished.connect(self._flush_deferred_page)
        self._destination = None
        self._startup_pending = {}
        self._saving = None
        self._pending_text_sets = {}
        self._queued_commit = False
        self._discarded_backend = None
        self.hits = QtWidgets.QListWidget()
        self.hits.setObjectName('searchHits'); self.hits.setAccessibleName('全局搜索结果')
        self.hits.setHorizontalScrollBarPolicy(QtCore.Qt.ScrollBarAlwaysOff)
        self.hits.setWordWrap(True);self.hits.setVerticalScrollMode(QtWidgets.QAbstractItemView.ScrollPerPixel); self.hits.hide(); left.insertWidget(0,self.hits)
        self.hits.itemClicked.connect(self.choose_result)
        self.hits.itemActivated.connect(self.choose_result)
        self.search.setAccessibleDescription('输入关键词后，使用上下键选择结果，回车跳转，Esc 清除。')
        self.search.returnPressed.connect(lambda: self.choose_result(self.hits.currentItem()))
        self.add_navigation('桌面概览','overview')
        for module,(title,service,glyph) in MODULES.items():self.add_navigation(glyph+'  '+title,module+':general')
        self.add_navigation('帮助与常见问题','integration')
        system=ActionButton('UKUI 系统设置');system.clicked.connect(self.open_system);left.addWidget(system)
        split.addWidget(self.sidebar)
        right=QtWidgets.QWidget();self.right_layout=QtWidgets.QVBoxLayout(right);self.right_layout.setContentsMargins(20,16,20,12);self.right_layout.setSpacing(8);split.addWidget(right,1)
        self.header_wrap=QtWidgets.QHBoxLayout();self.header_wrap.setContentsMargins(0,0,0,0);self.header_wrap.setSpacing(0)
        self.header_column=QtWidgets.QWidget();self.header_column.setObjectName('headerColumn')
        self.header_column.setSizePolicy(QtWidgets.QSizePolicy.Expanding,QtWidgets.QSizePolicy.Maximum)
        self.header_layout=QtWidgets.QVBoxLayout(self.header_column);self.header_layout.setContentsMargins(0,0,0,0);self.header_layout.setSpacing(8)
        self.header_wrap.addWidget(self.header_column)
        self.right_layout.addLayout(self.header_wrap)
        head=QtWidgets.QHBoxLayout();self.title=QtWidgets.QLabel();self.title.setObjectName('title');self.title.setWordWrap(True);head.addWidget(self.title,1)
        self.station_placement=station_placement or StationPlacement(self)
        self.peek=AppearancePreview(self);self.peek.dismissed.connect(self.close_appearance_preview)
        self.peek_button=ActionButton('外观预览');self.peek_button.setCheckable(True);self.peek_button.hide()
        self.peek_button.setAccessibleName('保持或关闭外观预览');self.peek_button.clicked.connect(self.toggle_appearance_preview)
        head.addWidget(self.peek_button)
        self._peek_anchor='';self._peek_interaction=False
        self._peek_timer=QtCore.QTimer(self);self._peek_timer.setSingleShot(True);self._peek_timer.setInterval(16)
        self._peek_timer.timeout.connect(self.paint_appearance_preview)
        QtWidgets.QApplication.instance().applicationStateChanged.connect(self._preview_app_state)
        self.save_mode=label('',True);self.save_mode.setObjectName('saveMode');head.addWidget(self.save_mode)
        self.discard_page=ActionButton('放弃修改');self.discard_page.hide();head.addWidget(self.discard_page)
        self.apply_page=ActionButton('应用');self.apply_page.setProperty('primary',True);self.apply_page.hide();head.addWidget(self.apply_page)
        self.discard_page.clicked.connect(self.discard_current_page)
        self.apply_page.clicked.connect(self.commit_current_page)
        self._discarding=False
        self.header_actions_layout=QtWidgets.QHBoxLayout();self.header_actions_layout.setContentsMargins(0,0,0,0);self.header_actions_layout.setSpacing(6);head.addLayout(self.header_actions_layout)
        self.open_space=ActionButton('打开 AI 空间');self.open_space.clicked.connect(lambda:self.start_module(show_main=True));self.open_space.hide();head.addWidget(self.open_space)
        refresh=ActionButton('刷新');refresh.clicked.connect(self.reload_page);head.addWidget(refresh);self.header_layout.addLayout(head)
        self.description=label('',True);self.description.setObjectName('subtitle');self.header_layout.addWidget(self.description)
        self.policy_link = ActionButton('前往全局特效')
        self.policy_link.clicked.connect(lambda: self.jump(guide.Target('overview','全局特效','effects')))
        self.policy_link.hide(); self.header_layout.addWidget(self.policy_link,0,QtCore.Qt.AlignLeft)
        self.page_actions=QtWidgets.QWidget();self.page_actions.setObjectName('pageActions')
        self.page_actions_layout=QtWidgets.QVBoxLayout(self.page_actions);self.page_actions_layout.setContentsMargins(0,0,0,0);self.page_actions_layout.setSpacing(0)
        self.header_layout.addWidget(self.page_actions);self.page_actions.hide()
        self.scroll=QtWidgets.QScrollArea();self.scroll.setWidgetResizable(True);self.scroll.setAlignment(QtCore.Qt.AlignHCenter|QtCore.Qt.AlignTop);self.scroll.setHorizontalScrollBarPolicy(QtCore.Qt.ScrollBarAlwaysOff);self.right_layout.addWidget(self.scroll,1)
        self.message=StatusLabel();self.message.setWordWrap(True);self.message.setTextFormat(QtCore.Qt.PlainText);self.message.setProperty('warning',True);self.message.setText('');self.header_layout.addWidget(self.message)
        self.scroll.viewport().installEventFilter(self)
        self.grip=QtWidgets.QSizeGrip(self);self.grip.setFixedSize(16,16)
        self.navigation.currentItemChanged.connect(self.selection_changed);self.navigation.itemClicked.connect(self.toggle_group)
        self.search.textChanged.connect(self.filter_search)
        self.poll=QtCore.QTimer(self);self.poll.setInterval(1800);self.poll.timeout.connect(self.refresh)
        self.load_catalogs();self.open_page(initial_page);self.reflow();QtWidgets.QApplication.instance().installEventFilter(self)
        low_cost_effects.install_effects(self, effects_policy.reduced_motion)

    def toggle_theme(self):
        self.theme = 'light' if self.theme == 'dark' else 'dark'
        self.preferences.setValue('settings/theme', self.theme)
        self.preferences.sync()
        self.apply_ui_style()

    def apply_ui_style(self):
        self.colors = theme_colors(self.theme)
        self.setProperty('settingsTheme', self.theme)
        palette = QtGui.QPalette(QtWidgets.QApplication.palette())
        roles = QtGui.QPalette
        for role, key in ((roles.Window, 'window'), (roles.Base, 'surface'),
                          (roles.AlternateBase, 'hover'), (roles.Button, 'surface'),
                          (roles.WindowText, 'text'), (roles.Text, 'text'), (roles.ButtonText, 'text'),
                          (roles.PlaceholderText, 'secondary'), (roles.Link, 'selectedText'),
                          (roles.Highlight, 'selected'), (roles.HighlightedText, 'selectedText'),
                          (roles.ToolTipBase, 'surface'), (roles.ToolTipText, 'text')):
            palette.setColor(role, QtGui.QColor(self.colors[key]))
        for role in (roles.WindowText, roles.Text, roles.ButtonText):
            palette.setColor(roles.Disabled, role, QtGui.QColor(self.colors['disabledText']))
        arrow_url = Path(__file__).with_name('down.svg').as_posix()
        check_url = Path(__file__).with_name('check.svg').as_posix()
        self.setStyleSheet(build_settings_style(self.ui_scale, self.theme)
                           + f'QListWidget::indicator:checked{{image:url("{check_url}");}}'
                           + f'QComboBox::down-arrow{{image:url("{arrow_url}");width:14px;height:14px;}}')
        # Qt 5 restores the previous palette when it replaces a stylesheet.
        self.setPalette(palette)
        for editor in self.findChildren(QtWidgets.QLineEdit):
            self.tint_placeholder(editor)
        self.window_header.update_theme(self.theme, self.colors['symbol'])
        self.update()

    def tint_placeholder(self, editor):
        palette = editor.palette()
        palette.setColor(QtGui.QPalette.PlaceholderText, QtGui.QColor(self.colors['secondary']))
        editor.setPalette(palette)

    def resizeEvent(self,event):
        super().resizeEvent(event)
        if hasattr(self,'scroll'):self.reflow()

    def changeEvent(self,event):
        super().changeEvent(event)
        if event.type()==QtCore.QEvent.WindowStateChange and hasattr(self,'scroll'):
            self.reflow()
            if hasattr(self,'poll'):
                if self.isVisible() and not self.isMinimized():self.poll.start()
                else:self.poll.stop()

    def sync_application_font(self):
        if sip.isdeleted(self):return
        self._font_update_queued=False
        point=QtWidgets.QApplication.font().pointSizeF()
        if point==self._last_app_point:return
        state=self.capture_view_state()
        self.ui_scale=application_scale(QtWidgets.QApplication.font(),self.ui_scale*point/self._last_app_point if self._explicit_font_scale is not None else None)
        self._last_app_point=point;self.apply_ui_style();self.reflow();self.restore_view_state(state)

    def is_wide_page(self):
        if isinstance(self.signature, tuple) and self.signature and self.signature[0] == 'unavailable':
            return False
        if self.current in ('overview', 'integration', 'peony:general', 'ai:general'):
            return True
        if self._page_data.get('commitControl'):
            return True
        return any(not sip.isdeleted(g) and g.requested_columns == 2 for g in self.groups)

    def content_cap(self):
        s = max(1.0, min(1.5, float(self.ui_scale)))
        return round((1240 if self.is_wide_page() else 960) * s)

    def content_width(self):
        vw = self.scroll.viewport().width()
        if vw <= 0:
            margin = 12 if self.width() < 900 else 20
            vw = max(1, self.width() - self.sidebar.width() - margin * 2)
        return min(self.content_cap(), vw)

    def content_column_global_rect(self):
        vp = self.scroll.viewport()
        available = self.content_width()
        vw = vp.width()
        left = max(0, (vw - available) // 2) if vw > available else 0
        top_left = vp.mapToGlobal(QtCore.QPoint(left, 0))
        return QtCore.QRect(top_left, QtCore.QSize(available, max(1, vp.height())))

    def _align_header_column(self, available):
        vw = self.scroll.viewport().width()
        sw = self.scroll.width()
        if vw > 0 and sw >= vw:
            vp_left = self.scroll.viewport().geometry().x()
            left_inset = max(0, vp_left + (vw - available) // 2)
            right_inset = max(0, sw - left_inset - available)
        else:
            left_inset = 0
            right_inset = 0
        changed = False
        target_margins = (left_inset, 0, right_inset, 0)
        if self.header_wrap.getContentsMargins() != target_margins:
            self.header_wrap.setContentsMargins(*target_margins)
            changed = True
        if self.header_column.minimumWidth() != available or self.header_column.maximumWidth() != available:
            self.header_column.setFixedWidth(available)
            changed = True
        if changed:
            self.header_layout.invalidate()
            self.header_layout.activate()
            self.header_wrap.invalidate()
            self.right_layout.invalidate()
            self.right_layout.activate()

    def reflow(self):
        previous=self.sidebar.width()
        target_sidebar=sidebar_width(self.width(),self.navigation.fontMetrics())
        if previous!=target_sidebar:
            self.sidebar.setFixedWidth(target_sidebar)
            self.navigation.doItemsLayout()
        margin=12 if self.width()<900 else 20
        target_margins=(margin,16,margin,12)
        if self.right_layout.getContentsMargins()!=target_margins:
            self.right_layout.setContentsMargins(*target_margins)
        cap=self.content_cap()
        available=self.content_width()
        canvas=self.scroll.widget()
        if canvas is not None and not sip.isdeleted(canvas):
            if canvas.maximumWidth()!=cap:canvas.setMaximumWidth(cap)
            scene=getattr(canvas,'fence_scene',None)
            if scene is not None:
                scene.reflow()
                self.reflow_fence_help()
            if hasattr(canvas,'_page_reflow'):
                canvas._page_reflow(available)
        self._align_header_column(available)
        for group in self.groups:
            if sip.isdeleted(group):continue
            allow_cols=(self.current=='peony:general' or bool(self._page_data.get('commitControl')) or group.requested_columns==2)
            group.refresh_rows(allow_cols,available)
        for record in self._rendered_rows:
            row=record['widget']
            if record.get('header_action') or record['group'] is None or sip.isdeleted(row):continue
            split=record.get('profile_column') or (not sip.isdeleted(record['group']) and record['group'].columns==2)
            if hasattr(row,'reflow'):row.reflow((available-16)//2-2 if split else available-2)
        for pair in self.scroll.findChildren(ProfileColumns):pair.schedule()
        for entry in self.fields.values():
            if 'readout' in entry:
                f=entry['field'];readout=entry['readout'];strings=[self.number_text(v,f) for v in (f.get('min',0),f.get('max',100),f.get('value',0))]
                readout.setMinimumWidth(max(56,max(readout.fontMetrics().horizontalAdvance(t) for t in strings)+4))
            if isinstance(entry['control'],PathView):entry['control'].elide()
        self.grip.move(self.width()-18,self.height()-18);self.grip.setVisible(not self.isMaximized());self.grip.raise_()

    def reflow_fence_help(self):
        # Compact windows keep accessible help on the control itself.
        for record in self._rendered_rows:
            row=record['widget']
            if isinstance(row,SettingRow):
                show=bool(row.help.text()) and self.height()>=680
                row.help.setVisible(show)
                row.setMinimumHeight(56 if show else 40)

    def paintEvent(self,event):
        painter=QtGui.QPainter(self);painter.setRenderHint(QtGui.QPainter.Antialiasing);painter.setPen(QtGui.QPen(QtGui.QColor(self.colors['border']),1));painter.setBrush(QtGui.QColor(self.colors['window']));painter.drawRoundedRect(QtCore.QRectF(self.rect()).adjusted(.5,.5,-.5,-.5),12,12)

    def preview_supported(self):
        names={e['field'].get('name') for e in self.fields.values()}
        if self.current in SAMPLES:
            return all(n in names for n in SAMPLES[self.current][1])
        return any(e['field']['kind']=='preview' for e in self.fields.values())

    def preview_field(self,field):
        if self.current in SAMPLES:return field.get('name') in SAMPLES[self.current][1]
        if self.current in ('fences:clock','fences:topbar'):
            return field['kind'] in ('choice','number','boolean') and field.get('name') not in ('resourceBarEnabled','barHideMaximized')
        if self.current=='fences:wallpaper':return field.get('name') in ('wallpaperKind','wallpaperImageMode')
        return self.current=='input:general' and field['kind'] in ('number','choice','boolean') and field.get('name')!='Interface/ScrollToPage'

    def _preview_app_state(self,state):
        if state!=QtCore.Qt.ApplicationActive and self.peek.isVisible():self.close_appearance_preview()

    def close_appearance_preview(self):
        self.station_placement.cancel()
        self._peek_timer.stop();self._peek_interaction=False;self._peek_anchor=''
        self.peek_button.setChecked(False);self.peek.stop()

    def toggle_appearance_preview(self,on):
        if not on:self.close_appearance_preview();return
        self._peek_anchor=''
        self.paint_appearance_preview()

    def request_appearance_preview(self,page,field,control):
        entry=self.fields.get(field['id'])
        if (not entry or entry['control'] is not control or page!=self.current or self._rebuilding
                or self._restoring_generation==self.generation or not self.preview_supported()):return
        self._peek_anchor=field.get('name') or field['id'];self._peek_interaction=True
        if not self._peek_timer.isActive():self._peek_timer.start()

    def paint_appearance_preview(self):
        interaction=self._peek_interaction;self._peek_interaction=False
        pinned=self.peek_button.isChecked()
        if not self.isVisible() or self.isMinimized() or not self.preview_supported():
            self.close_appearance_preview();return
        if not (pinned or interaction or self.peek.isVisible()):return
        anchor=self.peek_button;values={};image=QtGui.QImage();sample_rect=None
        names=SAMPLES[self.current][1] if self.current in SAMPLES else ()
        for entry in self.fields.values():
            field=entry['field'];control=entry['control'];name=field.get('name')
            if (name or field['id'])==self._peek_anchor:anchor=control
            if field['kind']=='preview' and isinstance(control,WallpaperPreview):
                image=control.canvas.image
                bounds=field.get('previewRect')
                if isinstance(bounds,list) and len(bounds)==4 and all(type(n) is int for n in bounds):
                    sample_rect=QtCore.QRect(*bounds)
            if name not in names:continue
            if field['kind']=='number':value=round(entry['low']+control.value()*entry['step'])
            elif isinstance(control,QtWidgets.QComboBox):value=control.currentText()
            elif isinstance(control,QtWidgets.QLineEdit):value=control.text()
            elif field['kind']=='boolean':value=control.isChecked()
            else:value=field.get('label','')
            values[name]=value
        rect=QtCore.QRect(anchor.mapToGlobal(QtCore.QPoint()),anchor.size())
        if not self.frameGeometry().intersects(rect):
            rect=QtCore.QRect(self.peek_button.mapToGlobal(QtCore.QPoint()),self.peek_button.size())
        page=self.current
        active=self._peek_anchor
        dragging=isinstance(anchor,SettingSlider) and (anchor.isSliderDown() or anchor.pointer)
        if page=='ai:general' and active:
            entry=next((item for item in self.fields.values() if item['field'].get('name')==active),None)
            if entry and entry['row'].isVisible():
                row=entry['row']
                visible=QtCore.QRect(self.scroll.viewport().mapToGlobal(QtCore.QPoint()),self.scroll.viewport().size())
                visible=visible.intersected(QtCore.QRect(row.mapToGlobal(QtCore.QPoint()),row.size()))
                if not visible.isEmpty():rect=visible

        def display(station_rect=None):
            if sip.isdeleted(self) or self.current!=page:return
            if page=='ai:general' and (station_rect is None or not station_rect.isValid()):
                self.close_appearance_preview();self.message.setText('暂时无法读取小站窗口位置，请稍后再试。');return
            self.peek.show_sample(page,values,image,active,rect,pinned,interaction,station_rect)
            if dragging:self.peek.timeout.stop()

        if page=='ai:general':
            screen=QtWidgets.QApplication.screenAt(self.frameGeometry().center()) or QtWidgets.QApplication.primaryScreen()
            if screen:
                self.station_placement.request(QtCore.QSize(values['settingWidth'],values['settingHeight']),screen.geometry(),display)
        else:display(sample_rect)


    def showEvent(self,event):
        super().showEvent(event)
        if hasattr(self,'poll') and not self.isMinimized():self.poll.start()

    def hideEvent(self,event):
        if hasattr(self,'poll'):self.poll.stop()
        if hasattr(self,'_peek_timer'):self.close_appearance_preview()
        super().hideEvent(event)

    def moveEvent(self,event):
        super().moveEvent(event)
        if hasattr(self,'_peek_timer') and self.peek.isVisible():self._peek_timer.start()

    def view_state(self):
        return {'page':self.current,'loading':self.busy,'fields':len(self.fields),'visible':self.isVisible(),'title':self.title.text(),'error':self.message.text(),'uiDiagnostics':self._normalized.get('diagnostics',[]) if self._normalized else []}

    def toggle_group(self,item):
        if not item:return
        if self._rejected_navigation_click==item.data(QtCore.Qt.UserRole):
            self._rejected_navigation_click=None;return
        subgroup=item.data(QtCore.Qt.UserRole+5)
        if subgroup:
            if subgroup in self.collapsed:self.collapsed.discard(subgroup)
            else:self.collapsed.add(subgroup)
            self.filter_search(self.search.text());return
        group=item.data(QtCore.Qt.UserRole+2)
        if not group:return
        if group in self.collapsed or not self.current.startswith(group+':'):
            self.collapsed.discard(group)
            pages=self.catalog.get(group,[])
            if pages:self.open_page(group+':'+pages[0]['id'])
        else:self.collapsed.add(group)
        self.filter_search(self.search.text())

    def closeEvent(self,event):
        if self._leaving_draft() and not self.confirm_discard():event.ignore();return
        self._discard_backend_page(self.current)
        super().closeEvent(event)

    def eventFilter(self,watched,event):
        kind=event.type()
        if kind not in _OBSERVED_EVENTS:return False
        if kind==QtCore.QEvent.KeyPress and event.key()==QtCore.Qt.Key_Escape and self.peek.isVisible() and not QtWidgets.QApplication.activePopupWidget():
            self.close_appearance_preview();return True
        if kind in (QtCore.QEvent.MouseButtonPress,QtCore.QEvent.KeyPress,QtCore.QEvent.Wheel,QtCore.QEvent.InputMethod) and isinstance(watched,QtWidgets.QWidget) and (watched is self or self.isAncestorOf(watched)):self._interaction_serial+=1
        if kind==QtCore.QEvent.ApplicationFontChange and watched is QtWidgets.QApplication.instance() and not self._font_update_queued:
            self._font_update_queued=True;QtCore.QTimer.singleShot(0,self.sync_application_font)
        if kind==QtCore.QEvent.Resize and hasattr(self,'scroll'):
            if watched is self.scroll.viewport():
                self.reflow()
                if self.peek.isVisible():self._peek_timer.start()
            elif watched is self.navigation.viewport():self.navigation.scheduleDelayedItemsLayout()
        if kind==QtCore.QEvent.FocusIn:
            for entry in self.fields.values():
                if (entry['control'] is watched or self.line_editor(entry['control']) is watched) and entry['field'].get('_stable') and not entry['field'].get('secret'):self._last_focused_key=entry['field']['_key']
        if kind==QtCore.QEvent.KeyPress and watched is self.search and not self.hits.isHidden():
            if event.key() in (QtCore.Qt.Key_Down,QtCore.Qt.Key_Up):
                self.hits.setCurrentRow((self.hits.currentRow() + (1 if event.key()==QtCore.Qt.Key_Down else -1)) % self.hits.count());return True
            if event.key()==QtCore.Qt.Key_Escape:self.search.clear();return True
        if kind==QtCore.QEvent.KeyPress and watched is self.navigation and event.key() in (QtCore.Qt.Key_Return,QtCore.Qt.Key_Enter,QtCore.Qt.Key_Space):
            item=self.navigation.currentItem()
            if item and (item.data(QtCore.Qt.UserRole+2) or item.data(QtCore.Qt.UserRole+5)):self.toggle_group(item);return True
        return False

    def add_navigation(self,title,key):
        item=QtWidgets.QListWidgetItem(title);item.setData(QtCore.Qt.UserRole,key);self.navigation.addItem(item)
        return item

    def reload_page(self):
        self.load_catalogs();self.refresh(force=True)

    def load_catalogs(self):
        for module in MODULES:
            request=self._catalog_requests.get(module,0)+1;self._catalog_requests[module]=request
            self.backend.call(module,'Catalog',[],lambda result,m=module,r=request:self.receive_catalog_reply(m,r,result))

    def receive_catalog_reply(self,module,request,result):
        if sip.isdeleted(self) or self._catalog_requests.get(module)!=request:return
        self.receive_catalog(module,result)

    def receive_catalog(self,module,result):
        if sip.isdeleted(self):return
        if not result.get('ok'):return
        pages=result.get('pages',[])
        if not pages:return
        old=self.current
        removes_current=old.startswith(module+':') and not any(module+':'+p['id']==old for p in pages)
        if removes_current and self._leaving_draft() and not self.confirm_discard():
            self.message.setText('目录已变化；当前未保存内容和导航已保留，完成编辑后再刷新。');return
        old_item=next((self.navigation.item(i) for i in range(self.navigation.count()) if self.navigation.item(i).data(QtCore.Qt.UserRole)==old),None)
        old_ancestors=set(self.navigation_ancestors(old_item)) if old_item else set()
        blocker=QtCore.QSignalBlocker(self.navigation)
        indexes=[i for i in range(self.navigation.count()) if self.navigation.item(i).data(QtCore.Qt.UserRole).startswith(module+':')]
        start=indexes[0] if indexes else self.navigation.count()-1
        for i in reversed(indexes):self.navigation.takeItem(i)
        if len(pages)>1:
            header=QtWidgets.QListWidgetItem(('▸  ' if module in self.collapsed else '▾  ')+MODULES[module][0]);header.setData(QtCore.Qt.UserRole,module+':__group__');header.setData(QtCore.Qt.UserRole+2,module);self.navigation.insertItem(start,header);start+=1
        for i,(page,parent,has_children) in enumerate(navigation_pages(module,pages)):
            key=module+':'+page['id'];title=page.get('title',page['id'])
            title=guide.PAGES.get(key,title) if key in ('fences:session','fences:help','panel:layout') else title
            label=MODULES[module][2]+'  '+MODULES[module][0] if len(pages)==1 else title.strip()
            item=QtWidgets.QListWidgetItem(label);item.setData(QtCore.Qt.UserRole,key)
            if len(pages)>1:item.setData(QtCore.Qt.UserRole+1,module)
            item.setData(QtCore.Qt.UserRole+3,module+':'+parent if parent else module+':__group__' if len(pages)>1 else '')
            item.setData(QtCore.Qt.UserRole+4,2 if parent else 1 if len(pages)>1 else 0)
            if has_children:item.setData(QtCore.Qt.UserRole+5,key)
            item.setData(QtCore.Qt.UserRole+6,label)
            item.setData(QtCore.Qt.AccessibleDescriptionRole,MODULES[module][0]);self.navigation.insertItem(start+i,item)
            if key==old:self.navigation.setCurrentItem(item);self.title.setText(title if len(pages)>1 else MODULES[module][0])
        del blocker
        selected=self.navigation.currentItem()
        if selected and selected.data(QtCore.Qt.UserRole)==old:
            for ancestor in set(self.navigation_ancestors(selected))-old_ancestors:
                self.collapsed.discard(ancestor.split(':')[0] if ancestor.endswith(':__group__') else ancestor)
        self.catalog[module]=pages
        if removes_current:
            self.open_page(module+':'+pages[0]['id'])
        self.filter_search(self.search.text())

    def open_page(self,key):
        module=key.split(':')[0]
        if module not in MODULES and key not in ('overview','integration'):key='overview';module='overview'
        if key in MODULES or key==module+':__group__':key=module+':general'
        if key==module+':general' and self.catalog.get(module) and not any(p['id']=='general' for p in self.catalog[module]):key=module+':'+self.catalog[module][0]['id']
        if key!=self.current and self._leaving_draft() and not self.confirm_discard():return
        self.collapsed.discard(module)
        selected=None
        for i in range(self.navigation.count()):
            item=self.navigation.item(i)
            if item.data(QtCore.Qt.UserRole)==key:selected=item;break
        if selected:
            ancestors=self.navigation_ancestors(selected)
            for ancestor in ancestors:self.collapsed.discard(ancestor.split(':')[0] if ancestor.endswith(':__group__') else ancestor)
            blocker=QtCore.QSignalBlocker(self.navigation);self.navigation.setCurrentItem(selected);del blocker
        title=navigation_text(selected.text()) if selected else MODULES.get(module,(key,))[0]
        self.activate_page(key,title)
        self.filter_search(self.search.text())
        if self.isMinimized():self.showNormal()
        else:self.show()
        self.raise_();self.activateWindow()

    def activate_page(self,key,title):
        if key!=self.current and self._leaving_draft() and not self.confirm_discard():return False
        if self._destination and self._destination.page != key:self._destination = None
        self.help.cancel()
        self.policy_link.hide()
        self.close_appearance_preview();self.peek_button.hide()
        if self.current:self.view_states[self.current]=self.capture_view_state()
        if self.current and self.current!=key:self._discard_backend_page(self.current)
        # A page owns its request state. Late responses from the previous page
        # cannot retain the busy flag or overwrite the newly selected content.
        for entry in self.fields.values():
            control=entry['control']
            if isinstance(control,QtWidgets.QPlainTextEdit) and control.document().isModified() and entry['field'].get('_stable') and not entry['field'].get('secret'):self.drafts[(self.current,entry['field']['name'])]=control.toPlainText()
        self.apply_page.hide();self.discard_page.hide();self._discarding=False
        self._deferred_page_reply=None
        self.current=key;self.generation+=1;self.request_serial+=1;self.signature='';self.fields={};self.busy=False
        self.clear_page_actions()
        self.groups=[];self._rendered_rows=[];self._normalized=None;self._page_data={};self._last_focused_key=None
        self._ambiguous_native_edit=False;self._deferred_fields.clear();self._blocked_signature=''
        self.poll.setInterval(6000 if key=='overview' else 15000 if key.startswith('peony:') else 2500)
        titles={'fences:appearance':'液态外观','fences:wallpaper':'壁纸','fences:activity':'活动统计','fences:session':'桌面与恢复','peony:general':'文件管理','peony:plugins':'Peony 扩展','integration':'帮助与常见问题','overview':'桌面概览','ai:general':'AI 小站','panel:layout':'任务栏布局与托盘','fences:help':'桌面使用指南'}
        self.title.setText(titles.get(key,title));self.message.setText('');self.save_mode.setText('');self.open_space.setVisible(key.startswith('space:'))
        descriptions={'fences:appearance':'','fences:wallpaper':'壁纸修改需应用；主题配色按对应按钮立即执行。','fences:activity':'管理应用记录、资源采样与详细日志保留。','ai:general':'外观与日常选项即时生效；后台、命令、目录及权限需点击应用。','input:general':'先安装并启用 Rime；调整参数即可查看示例效果，应用后用于实际输入。','peony:general':'设置由文件管理器即时保存。','peony:plugins':''}
        self.description.setText(descriptions.get(key,DESCRIPTIONS.get(key,'')));self.description.setVisible(bool(self.description.text()))
        saved=self.view_states.get(key,{})
        blocker=QtCore.QSignalBlocker(self.search);self.search.setText(saved.get('search',''));del blocker
        # Avoid replacing two complete widget trees for a fast async reply.
        # The old form is inert immediately; only a slow request gets a loader.
        generation=self.generation
        if self.scroll.widget():self.scroll.widget().setEnabled(False)
        def loading():
            if sip.isdeleted(self):return
            if generation==self.generation and self.busy and not self.fields and self._deferred_page_reply is None:self.set_content(QtWidgets.QLabel('正在读取…'))
        self.refresh(force=True)
        QtCore.QTimer.singleShot(60,QtCore.Qt.PreciseTimer,loading)
        return True

    def selection_changed(self,item,previous):
        if not item or item.data(QtCore.Qt.UserRole+2):return
        self._rejected_navigation_click=None
        if self.activate_page(item.data(QtCore.Qt.UserRole),navigation_text(item.text())) is False:
            key=item.data(QtCore.Qt.UserRole);self._rejected_navigation_click=key
            def clear_rejected_click():
                if not sip.isdeleted(self) and self._rejected_navigation_click==key:self._rejected_navigation_click=None
            QtCore.QTimer.singleShot(0,clear_rejected_click)
            if previous:
                blocker=QtCore.QSignalBlocker(self.navigation);self.navigation.setCurrentItem(previous);del blocker
            return
        expanded_any = False
        for ancestor in self.navigation_ancestors(item):
            group_key = ancestor.split(':')[0] if ancestor.endswith(':__group__') else ancestor
            if group_key in self.collapsed:
                self.collapsed.discard(group_key)
                expanded_any = True
        if self.search.text() or expanded_any:
            self.filter_search(self.search.text())

    def clear_page_actions(self):
        while self.header_actions_layout.count():
            widget=self.header_actions_layout.takeAt(0).widget()
            if widget:widget.hide();widget.deleteLater()
        while self.page_actions_layout.count():
            widget=self.page_actions_layout.takeAt(0).widget()
            if widget:widget.hide();widget.deleteLater()
        self.page_actions.hide()

    def set_content(self,widget):
        old=self.scroll.takeWidget()
        if old:old.deleteLater()
        cap=self.content_cap()
        if widget.maximumWidth()!=cap:widget.setMaximumWidth(cap)
        self.scroll.setWidget(widget);widget.setAutoFillBackground(False);self.scroll.viewport().setAutoFillBackground(False)
        low_cost_effects.install_effects(widget, effects_policy.reduced_motion)
        if not self._rebuilding:self.reflow()

    def refresh(self,force=False):
        if QtWidgets.QApplication.activeModalWidget() and not force:return
        if (self.busy and not force) or (not force and (not self.isVisible() or self.isMinimized())):return
        self.request_serial+=1;request=self.request_serial
        generation=self.generation;revision=self.revision;key=self.current;self.busy=True
        def receive(result):
            if sip.isdeleted(self):return
            if generation!=self.generation or revision!=self.revision or request!=self.request_serial:return
            self.busy=False
            if key=='overview':self.render_overview(result)
            elif key=='integration':self.render_integration(result)
            elif key=='fences:session':self.render_recovery(result)
            else:self.receive_page(result)
            if self._destination and result.get('ok',True) and self._deferred_page_reply is None:self.finish_jump()
        if key=='overview':self.backend.process(['/usr/bin/python3',str(Path(__file__).with_name('status.py'))],receive)
        elif key=='integration':receive({})
        elif key=='fences:session':self.backend.process(['/usr/bin/python3','-B',str(Path.home()/'.local/libexec/ukui-liquid-desktop/recovery.py'),'status'],receive)
        elif ':' in key:
            module,page=key.split(':',1);self.backend.call(module,'Page',[page],receive)
        else:self.busy=False

    @staticmethod
    def line_editor(control):
        if isinstance(control,QtWidgets.QLineEdit):return control
        if isinstance(control,QtWidgets.QComboBox) and control.isEditable():return control.lineEdit()
        return None

    @staticmethod
    def modified(control):
        return control.isModified() if isinstance(control,QtWidgets.QLineEdit) else control.document().isModified() if isinstance(control,QtWidgets.QPlainTextEdit) else control.lineEdit().isModified() if isinstance(control,QtWidgets.QComboBox) and control.isEditable() else False

    def _commit_text_dirty(self, commit):
        return any(self.modified(e['control']) for e in self.fields.values() if commit!='applyBackendSettings'
            or e['field'].get('name') in ('settingCommand','settingDirectory'))

    def _leaving_draft(self):
        if self._discarding or self._saving == self.current or self._page_data.get('applying'):return True
        commit=self._page_data.get('commitControl')
        return self._unstable_draft() or bool(commit and (self._page_data.get('dirty') or self._commit_text_dirty(commit)))

    def _unstable_draft(self):
        # These forms own drafts across tabs. A tab switch is not leaving the form.
        if self._page_data.get('commitControl') in ('applySettings','primarySettingsButton'):
            return any(self.modified(e['control']) and e['field'].get('secret') for e in self.fields.values())
        if any(self.modified(e['control']) and (not e['field'].get('_stable') or e['field'].get('secret')) for e in self.fields.values()):return True
        return self._ambiguous_native_edit and bool(self._page_data.get('dirty'))

    def commit_current_page(self):
        name=self._page_data.get('commitControl')
        entry=next((e for e in self.fields.values() if e['field'].get('name')==name),None)
        if entry and not self._saving and not self._discarding and not self._page_data.get('applying'):
            if self._rebuilding or self._updating_visibility or self._restoring_generation==self.generation:return
            self._saving = self.current
            self.apply_page.setEnabled(False)
            self.discard_page.setEnabled(False)
            if self._defer_commit_for_text():
                return
            if self.mutate(entry['field']['id'],activate=True) is False:
                self._saving = None
                self._destination = None
                self.update_save_mode(self._page_data)

    def _text_value(self, control):
        if isinstance(control,QtWidgets.QPlainTextEdit):return control.toPlainText()
        editor=self.line_editor(control)
        return editor.text() if editor is not None else None

    def _page_text_sets_open(self):
        return any(info['key']==self.current for info in self._pending_text_sets.values())

    def _defer_commit_for_text(self):
        pending=self._page_text_sets_open() or any(self._text_value(e['control']) is not None and self.modified(e['control']) for e in self.fields.values())
        if not pending:
            self._queued_commit=False
            return False
        self._queued_commit=True
        for e in list(self.fields.values()):
            text=self._text_value(e['control'])
            if text is None or not self.modified(e['control']):continue
            fid=e['field']['id']
            if any(info['fid']==fid and info['key']==self.current for info in self._pending_text_sets.values()):continue
            self.mutate(fid,text,page_key=self.current,source=e['control'])
        return True

    def _on_discard_reply(self,key,generation,result):
        if sip.isdeleted(self) or self.current!=key or self.generation!=generation:return
        if isinstance(result,dict) and not result.get('ok'):
            raw=result.get('error')
            text=raw.strip() if isinstance(raw,str) else ''
            # Never surface bare Python exception reprs (e.g. "'Discard'") to the user.
            if not text or (len(text)>=2 and text[0]==text[-1] and text[0] in ("'",'"')) or any(ord(c)>127 for c in text) is False:
                text='未能重置后台草稿'
            self.message.setText(text)

    def _discard_backend_page(self,key):
        if not key or ':' not in key or self._saving==key:return
        if self._discarded_backend==key:
            self._discarded_backend=None
            return
        module,page=key.split(':',1)
        cached_form=bool(self._page_data.get('discardOnLeave')) or module in ('launcher','input','space','ai')
        if not (self._page_data.get('dirty') or self._ambiguous_native_edit or cached_form):
            return
        if module in MODULES and module!='peony':
            gen=self.generation
            self.backend.call(module,'Discard',[page],lambda result,k=key,g=gen:self._on_discard_reply(k,g,result))

    def discard_current_page(self):
        if self._discarding or self._saving or self._page_data.get('applying'):return
        if self._leaving_draft() and not prompt_sheet.confirm(self,'放弃修改？','未保存的内容会丢失，已保存的设置不变。','放弃修改',cancel='继续编辑',risky=True):return
        self._discarding=True
        key=self.current;module,page=key.split(':',1)
        generation = self.generation
        self.revision+=1;self.request_serial+=1
        self.apply_page.setEnabled(False);self.discard_page.setEnabled(False)
        def done(result):
            if sip.isdeleted(self) or self.current!=key or generation != self.generation:return
            self._discarding=False;self.busy=False
            if not result.get('ok'):
                self.message.setText(result.get('error','放弃修改失败'));self.update_save_mode(self._page_data);return
            self._page_data['dirty']=False
            for draft_key in [k for k in self.drafts if k[0]==key]:
                self.drafts.pop(draft_key,None)
            self.signature='';self.fields={};self.view_states.pop(key,None);self.refresh(force=True)
        self.backend.call(module,'Discard',[page],done)

    def confirm_discard(self):
        if self._discarding or self._saving == self.current or self._page_data.get('applying'):
            self.message.setText('正在处理修改，请稍候再离开。')
            return False
        previous = self._rebuilding
        self._rebuilding = True
        try:
            detail = ('离开后，所有分类中未保存的修改都会丢失。' if self.current in ('space:general','input:general')
                      else '离开后，当前页尚未应用的修改将丢失。')
            if not prompt_sheet.confirm(self, '放弃未应用的修改？', detail,
                                        '放弃修改并离开', cancel='继续编辑', risky=True):
                return False
        finally:
            self._rebuilding = previous
        self._ambiguous_native_edit=False;self._page_data['dirty']=False
        for draft_key in [k for k in self.drafts if k[0]==self.current]:
            self.drafts.pop(draft_key,None)
        self.view_states.pop(self.current,None)
        for entry in self.fields.values():
            control=entry['control']
            editor=self.line_editor(control)
            if editor:editor.setModified(False)
            elif isinstance(control,QtWidgets.QPlainTextEdit):control.document().setModified(False)
        if ':' in self.current:
            module,page=self.current.split(':',1)
            if module in MODULES and module!='peony':
                gen=self.generation
                self.backend.call(module,'Discard',[page],lambda result,k=self.current,g=gen:self._on_discard_reply(k,g,result))
                self._discarded_backend=self.current
        return True

    def capture_view_state(self):
        state={'fields':{},'expanded':{},'search':self.search.text(),'scroll':self.scroll.verticalScrollBar().value(),'focus':self._last_focused_key}
        for entry in self.fields.values():
            f=entry['field'];control=entry['control']
            if f.get('secret'):
                if control is QtWidgets.QApplication.focusWidget() or control.isAncestorOf(QtWidgets.QApplication.focusWidget()):state['focus']=None
                continue
            if not f.get('_stable'):continue
            data={'kind':f['kind']};editor=self.line_editor(control)
            if editor:
                data.update(modified=editor.isModified(),cursor=editor.cursorPosition(),selection=editor.selectionStart(),selectionLength=len(editor.selectedText().encode('utf-16-le'))//2)
                if editor.isModified():data['text']=editor.text()
            elif isinstance(control,QtWidgets.QPlainTextEdit):
                cursor=control.textCursor();data.update(modified=control.document().isModified(),cursor=cursor.position(),anchor=cursor.anchor())
                if control.document().isModified():data['text']=control.toPlainText()
            elif isinstance(control,QtWidgets.QListWidget):
                data.update(selected=[i.text() for i in control.selectedItems()],current=control.currentItem().text() if control.currentItem() else None)
            state['fields'][f['_key']]=data
        for record in self._rendered_rows:
            row=record['widget']
            if hasattr(row,'user_expanded'):state['expanded'][str(record['spec']['key'])]=row.user_expanded
            for f in record['spec']['fields']:
                disclosure=self.fields[f['id']].get('disclosure')
                if disclosure:state['expanded']['field:'+str(f['_key'])]=disclosure.user_expanded
        for entry in self.fields.values():
            f=entry['field'];row=entry['row']
            if f.get('_stable') and not f.get('secret') and not f.get('_absorbed') and not row.isHidden() and self.scroll.isAncestorOf(row):
                y=row.mapTo(self.scroll.viewport(),QtCore.QPoint()).y()
                if y<=8 and y+row.height()>0:state['anchor']=(f['_key'],y);break
        return state

    def restore_view_state(self,state):
        self._restoring_generation=self.generation;restored_text={}
        for entry in self.fields.values():
            f=entry['field'];control=entry['control'];saved=state.get('fields',{}).get(f.get('_key'))
            if not saved or f.get('secret') or saved.get('kind')!=f['kind']:continue
            blocker=QtCore.QSignalBlocker(control);editor=self.line_editor(control)
            if editor:
                if saved.get('modified'):
                    if editor.text()!=saved['text']:editor.setText(saved['text'])
                    editor.setModified(True)
                editor.setCursorPosition(min(saved.get('cursor',0),len(editor.text().encode('utf-16-le'))//2))
                if saved.get('selection',-1)>=0:editor.setSelection(saved['selection'],saved.get('selectionLength',0))
                restored_text[f['_key']]=editor.text()
            elif isinstance(control,QtWidgets.QPlainTextEdit):
                if saved.get('modified'):
                    if control.toPlainText()!=saved['text']:control.setPlainText(saved['text'])
                    control.document().setModified(True)
                cursor=control.textCursor();size=len(control.toPlainText().encode('utf-16-le'))//2;cursor.setPosition(min(saved.get('anchor',0),size));cursor.setPosition(min(saved.get('cursor',0),size),QtGui.QTextCursor.KeepAnchor);control.setTextCursor(cursor)
                restored_text[f['_key']]=control.toPlainText()
            elif isinstance(control,QtWidgets.QListWidget):
                for i in range(control.count()):
                    item=control.item(i);item.setSelected(item.text() in saved.get('selected',[]))
                    if item.text()==saved.get('current'):control.setCurrentItem(item,QtCore.QItemSelectionModel.NoUpdate)
            del blocker
        for record in self._rendered_rows:
            row=record['widget'];key=str(record['spec']['key'])
            if hasattr(row,'set_expanded') and key in state.get('expanded',{}):row.set_expanded(state['expanded'][key])
            for f in record['spec']['fields']:
                disclosure=self.fields[f['id']].get('disclosure');key='field:'+str(f['_key'])
                if disclosure and key in state.get('expanded',{}):disclosure.set_expanded(state['expanded'][key])
        self.filter_search(self.search.text())
        generation=self.generation;revision=self.revision;interaction=self._interaction_serial
        self._restoring_generation=None
        def finish():
            if sip.isdeleted(self):return
            if generation!=self.generation or revision!=self.revision or interaction!=self._interaction_serial:return
            self._restoring_generation=generation
            bar=self.scroll.verticalScrollBar();bar.setValue(state.get('scroll',0))
            if state.pop('jumpToModels', False) and self.current == 'ai:general':
                for name in ('settingDefaultReplyMode', 'settingModel', 'settingBackend'):
                    target = next((e['row'] for e in self.fields.values()
                                   if e['field'].get('name') == name and e['row'].isVisible()), None)
                    if target is not None:
                        bar.setValue(target.mapTo(self.scroll.widget(), QtCore.QPoint()).y() - 16)
                        break
            if state.get('anchor'):
                key,y=state['anchor']
                for entry in self.fields.values():
                    if entry['field'].get('_key')==key and self.scroll.isAncestorOf(entry['row']):
                        now=entry['row'].mapTo(self.scroll.viewport(),QtCore.QPoint()).y();bar.setValue(bar.value()+now-y);break
            for entry in self.fields.values():
                if entry['field'].get('_key')==state.get('focus') and entry['control'].isVisible() and entry['control'].isEnabled():entry['control'].setFocus();break
            # QComboBox's final layout/focus pass may clear its line selection.
            # Restore cursor geometry only if the user has not edited since.
            for entry in self.fields.values():
                f=entry['field'];control=entry['control'];saved=state.get('fields',{}).get(f.get('_key'));editor=self.line_editor(control)
                if not saved or f.get('secret') or f.get('_key') not in restored_text:continue
                if editor is not None and editor.text()==restored_text[f['_key']]:
                    editor.setCursorPosition(min(saved.get('cursor',0),len(editor.text().encode('utf-16-le'))//2))
                    if saved.get('selection',-1)>=0:editor.setSelection(saved['selection'],saved.get('selectionLength',0))
                elif isinstance(control,QtWidgets.QPlainTextEdit) and control.toPlainText()==restored_text[f['_key']]:
                    cursor=control.textCursor();size=len(control.toPlainText().encode('utf-16-le'))//2;cursor.setPosition(min(saved.get('anchor',0),size));cursor.setPosition(min(saved.get('cursor',0),size),QtGui.QTextCursor.KeepAnchor);control.setTextCursor(cursor)
            self._restoring_generation=None
        QtCore.QTimer.singleShot(0,finish)

    def _flush_deferred_page(self):
        pending = self._deferred_page_reply
        self._deferred_page_reply = None
        if not pending or sip.isdeleted(self):
            return
        generation, key, result = pending
        if generation != self.generation or key != self.current:
            return
        self.receive_page(result)
        if self._destination and result.get('ok', True):
            self.finish_jump()

    def receive_page(self,result):
        if (self.isVisible() and self.navigation.animating_selection()
                and not self.fields and result.get('ok')):
            self._deferred_page_reply = (self.generation, self.current, result)
            return
        if not result.get('ok'):
            self._saving = None
            self.close_appearance_preview();self.peek_button.hide();self.policy_link.hide()
            if self.fields:
                self.message.setText(result.get('error') or '连接中断，已保留页面内容。请刷新重试。')
                self.save_mode.setText('未同步')
            else:
                self.render_unavailable(result)
            return
        if isinstance(self.signature, tuple) and self.signature[0]=='unavailable':
            self.description.setVisible(bool(self.description.text()))
        self._startup_pending.pop(self.current.split(':')[0],None)
        self.open_space.setVisible(self.current.startswith('space:'))
        self.policy_link.hide()
        if self.current.startswith('panel:'):
            result, reasons = guide.panel_guidance(result, effects_policy)
            self.policy_link.setVisible(any('全局' in reason or '完整' in reason for reason in reasons))
        if not result.get('applying') and not result.get('modalActive'):
            self._saving = None
        fields=result.get('fields',[])
        if not fields and self.fields and any(self.modified(e['control']) for e in self.fields.values()):
            self.message.setText('此页面暂未提供设置，当前文字草稿已保留；完成编辑后再刷新。');return
        module,page=self.current.split(':',1)
        normalized=normalize_page(result,module,page,self._render_serial)
        self.page_cache[self.current]=normalized['fields']
        self.page_group_cache[self.current]=[g.get('title','') for g in normalized['groups']]
        signature=structural_signature(normalized)
        focused=QtWidgets.QApplication.focusWidget()
        # Native combo popups move focus to their QAbstractItemView, which is
        # a separate window. Inspect the owned combo's popup, not focus type.
        popup_open=any(isinstance(entry['control'],QtWidgets.QComboBox) and entry['control'].view().isVisible() for entry in self.fields.values())
        editing=popup_open or focused and self.scroll.isAncestorOf(focused) and (isinstance(focused,(QtWidgets.QLineEdit,QtWidgets.QPlainTextEdit)) or isinstance(focused,QtWidgets.QSlider) and focused.isSliderDown())
        self._page_data={**result,'fields':normalized['fields']}
        if not result.get('dirty'):self._ambiguous_native_edit=False
        if signature!=self.signature:
            if editing:return
            if self._unstable_draft():
                if self._blocked_signature==signature or not self.confirm_discard():
                    self._blocked_signature=signature;self.message.setText('页面内容已变化，当前草稿已保留；完成编辑后再刷新。');return
                self._blocked_signature=''
                self._discarded_backend=None
                self.refresh(force=True)
                return
            self._blocked_signature=''
            state=self.capture_view_state() if self.fields else self.view_states.get(self.current,{})
            self.view_states[self.current]=state
            self.signature=signature;self.render_fields(fields,result);self.restore_view_state(state)
        else:
            changed=normalized['fields']!=self._normalized['fields']
            self._normalized=normalized
            updated=False;previous=self._rebuilding;self._rebuilding=True
            try:
                # Disabling an editor can synchronously emit editingFinished.
                # A server update must never submit the user's local draft.
                for field in normalized['fields']:
                    if changed or field['id'] in self._deferred_fields:updated=self.update_field(field) or updated
            finally:self._rebuilding=previous
            if changed or updated:self.refresh_semantic_rows()
        self.peek_button.setVisible(self.preview_supported())
        if not self.preview_supported() and self.peek.isVisible():self.close_appearance_preview()
        if self.peek.isVisible():self._peek_timer.start()
        self.update_save_mode(result)
        self.message.setText('' if result.get('commitControl') else '此页有未应用修改，请点击对应的“应用”或“保存”。' if result.get('dirty') else '')
        if result.get('draftIssue'):
            self.message.setText(result['draftIssue']);self.save_mode.setText('未保存')
        if any(isinstance(e['control'],QtWidgets.QPlainTextEdit) and e['control'].document().isModified() for e in self.fields.values()):self.message.setText('文字修改尚未更新，请点“更新”。')
        if not fields:self.message.setText('此页面暂未提供设置，请刷新或检查模块状态。')
        if result.get('modalActive'):self.message.setText('请先完成当前的确认或文件选择窗口。');self.save_mode.setText('等待确认')

    def update_save_mode(self,result):
        commit=result.get('commitControl')
        dirty=bool(result.get('dirty')) or bool(commit and self._commit_text_dirty(commit))
        for button in (self.apply_page,self.discard_page):
            button.setVisible(bool(commit and dirty))
            button.setEnabled(not result.get('applying') and not self._discarding and not self._saving)
        connection=commit=='applyBackendSettings' and self.current=='ai:general'
        self.apply_page.setText('应用连接设置' if connection else '保存设置' if commit=='primarySettingsButton' else '应用')
        if commit == 'launcherApply':
            self.description.setText('开始图标和字体需点“应用”。剪贴板选项单独生效，不会随外观草稿一起撤销。')
            self.description.show()
            self.save_mode.setText('外观待应用' if dirty else '外观已同步')
            return
        if commit in ('applySettings','primarySettingsButton'):
            preview = commit == 'applySettings'
            self.description.setText('调整后可预览，点“应用”才会改变实际输入。' if preview else
                                     '各分类共用一份草稿。点“保存设置”一起保存；打开设置不会自动建库。')
            self.description.show()
            self.open_space.setVisible(not preview and not dirty)
            self.save_mode.setText('保存中…' if result.get('applying') or self._saving==self.current else
                                  ('预览中 · 待应用' if preview else '有未保存修改') if dirty else '已同步')
            return
        if connection:
            self.description.setText('窗口宽高和字号即时保存；后台、CLI 命令、工作目录和权限改动后，在页首应用。')
            self.description.show()
            self.save_mode.setText('连接设置待应用' if dirty else '外观即时生效')
            return
        if commit:
            self.save_mode.setText('应用中…' if result.get('applying') else '待应用' if dirty else '已同步')
            self.description.setVisible(self.current=='fences:wallpaper')
            return
        modes={'fences:appearance':'即时生效','fences:activity':'即时保存','peony:general':'即时保存','peony:terminal':'即时保存','fences:wallpaper':'部分设置需应用',
               'panel:material':'即时生效','panel:layout':'即时生效','panel:effects':'即时生效','ai:general':'部分设置需应用','input:general':'预览后应用'}
        self.save_mode.setText('有待应用修改' if result.get('dirty') else modes.get(self.current,''))

    def card(self,layout):
        frame=QtWidgets.QFrame();frame.setProperty('card',True);box=QtWidgets.QVBoxLayout(frame);box.setContentsMargins(12,8,12,8);box.setSpacing(8);layout.addWidget(frame);return box

    @staticmethod
    def set_choice_value(control,field):
        value=field.get('value',0);index=-1
        if type(value) is int or type(value) is float and math.isfinite(value) and value.is_integer():
            index=int(value)
        elif isinstance(value,str):
            # Editable choices return literal custom text in some providers;
            # numeric text must not silently select an unrelated option index.
            if control.isEditable():index=control.findText(value)
            else:
                try:index=int(value)
                except ValueError:index=control.findText(value)
        control.setCurrentIndex(index if 0<=index<control.count() else -1)
        if control.isEditable():
            if 'text' in field:control.setEditText(str(field['text']))
            elif isinstance(value,str):control.setEditText(value)

    def _create_control(self,field,canvas):
        kind=field.get('kind');name=field.get('label') or '设置项';fid=field['id'];key=self.current
        entry={'field':field,'label':None};control=None;container=None
        if field.get('_unsupported'):
            control=label('暂不支持的设置类型：'+str(kind));control.setProperty('warning',True)
        elif field['_ui'].get('component')=='guide-topic':
            control=GuideSteps(field.get('value',''))
        elif kind in ('note','heading'):
            control=PathView(field.get('value','')) if field['_ui'].get('component')=='file-picker' else label(field.get('value',''),kind=='note')
            control.setProperty('warning',field['_role']=='warning')
        elif kind=='preview':control=WallpaperPreview(field.get('value',''),field.get('previewStatus','') or ('随参数更新的示例预览' if key.startswith('input:') else ''),field['_ui'].get('alt') or name,field.get('previewScale'))
        elif kind in ('action','toggle'):
            if key=='fences:help' and field['_ui'].get('row','').startswith('guide'):
                control=QtWidgets.QToolButton();control.setText(name);control.setAutoRaise(True)
                control.setCursor(QtCore.Qt.PointingHandCursor)
                control.setProperty('guideAction',True)
            else:control=ActionButton(name)
            if field.get('_swatch'):
                control.setProperty('swatch', field['_swatch'])
                control.setAccessibleDescription(field.get('help',''))
            control.setCheckable(kind=='toggle');control.setChecked(bool(field.get('value')))
            control.setProperty('primary',field['_ui'].get('emphasis')=='primary' or name in ('应用','保存','保存设置','应用壁纸'))
            control.setProperty('destructive',field['_ui'].get('emphasis')=='destructive')
            control.clicked.connect(lambda checked=False,f=fid,k=key,c=control:self.mutate(f,activate=True,page_key=k,source=c))
        elif kind=='boolean':
            control=Switch(name);control.setChecked(bool(field.get('value')))
            control.clicked.connect(lambda value,f=fid,k=key,c=control:self.mutate(f,value,page_key=k,source=c))
        elif kind=='number':
            control=SettingSlider();control.setMinimumWidth(60)
            step=max(float(field.get('step',1)),.0001);low=float(field.get('min',0));high=float(field.get('max',100));control.setRange(0,max(0,min(1000000,round((high-low)/step))))
            entry.update(low=low,step=step)
            readout=label();readout.setWordWrap(False);readout.setAlignment(QtCore.Qt.AlignRight|QtCore.Qt.AlignVCenter);entry['readout']=readout
            def changed(value,e=entry):e['readout'].setText(self.number_text(e['low']+value*e['step'],e['field']))
            control.valueChanged.connect(changed);control.setValue(round((float(field.get('value',low))-low)/step));changed(control.value())
            control.committed.connect(lambda f=fid,e=entry,c=control,k=key:self.mutate(f,round(e['low']+c.sliderPosition()*e['step'],int(e['field'].get('decimals',0))),page_key=k,source=c))
            container=QtWidgets.QWidget();line=QtWidgets.QHBoxLayout(container);line.setContentsMargins(0,0,0,0);line.setSpacing(8);line.addWidget(control,1);line.addWidget(readout)
        elif kind=='choice' and field.get('_radio_choices'):
            control=RadioChoice(field.get('options',[]),field.get('optionsEnabled',[]));self.set_choice_value(control,field)
            control.activated.connect(lambda value,f=fid,k=key,c=control:self.mutate(f,value,page_key=k,source=c))
        elif kind=='tabs':
            control=TabNavBar(field.get('options',[]),field.get('optionsEnabled',[]))
            self.set_choice_value(control,field)
            control.activated.connect(lambda value,f=fid,k=key,c=control:self.mutate(f,value,page_key=k,source=c))
        elif kind=='choice':
            material=(key=='fences:appearance' and field.get('name')=='glassScrim'
                      and not field.get('editable') and len(field.get('options',[]))==4)
            control=MaterialPicker() if material else DownwardCombo()
            control.setSizeAdjustPolicy(QtWidgets.QComboBox.AdjustToMinimumContentsLengthWithIcon);control.setMinimumContentsLength(1);control.setMinimumWidth(0);control.setSizePolicy(QtWidgets.QSizePolicy.Expanding,QtWidgets.QSizePolicy.Fixed)
            control.addItems(field.get('options',[]))
            if field.get('name')=='themePreset':
                for i,caption in enumerate(field.get('options',[])):
                    color=QtGui.QColor(caption.rsplit(' · ',1)[-1])
                    if color.isValid():control.setItemData(i,color,QtCore.Qt.DecorationRole)
            for index,allowed in enumerate(field.get('optionsEnabled',[])):
                if control.model().item(index):control.model().item(index).setEnabled(allowed)
            control.setEditable(bool(field.get('editable')))
            if control.isEditable() and field.get('name')=='settingTranslationLanguage':
                control.setInsertPolicy(QtWidgets.QComboBox.NoInsert)
                control.lineEdit().setMaxLength(80)
                control.lineEdit().setPlaceholderText('搜索或输入自定义语言')
                control.completer().setCompletionMode(QtWidgets.QCompleter.PopupCompletion)
                control.completer().setFilterMode(QtCore.Qt.MatchContains)
            self.set_choice_value(control,field)
            control.activated[int].connect(lambda value,f=fid,k=key,c=control:self.mutate(f,value,page_key=k,source=c))
            if control.isEditable():control.lineEdit().editingFinished.connect(lambda f=fid,c=control,k=key:self.mutate(f,c.currentText(),page_key=k,source=c) if c.lineEdit().isModified() else None)
        elif kind=='text':
            control=QtWidgets.QLineEdit(str(field.get('value','')));control.setMinimumWidth(0);control.setPlaceholderText(field.get('placeholder',''));control.setMaxLength(field.get('maxLength',32767));control.setReadOnly(bool(field.get('readOnly')))
            self.tint_placeholder(control)
            if field.get('secret'):control.setEchoMode(QtWidgets.QLineEdit.Password)
            control.editingFinished.connect(lambda f=fid,c=control,k=key:self.mutate(f,c.text(),page_key=k,source=c) if c.isModified() else None)
            if key=='fences:topbar' and field.get('name')=='barTextColor':
                container=QtWidgets.QWidget();line=QtWidgets.QHBoxLayout(container)
                line.setContentsMargins(0,0,0,0);line.addWidget(control,1)
                pick=ActionButton("选色…");line.addWidget(pick)
                def select_color():
                    sheet = prompt_sheet.ColorSheet(self, QtGui.QColor(control.text()))
                    try:
                        if (sheet.exec_() == QtWidgets.QDialog.Accepted and not sip.isdeleted(control)
                                and key == self.current and sheet.color.name() != control.text().lower()):
                            control.setText(sheet.color.name())
                            self.mutate(fid, sheet.color.name(), page_key=key, source=control)
                            self.request_appearance_preview(key, field, control)
                    finally:
                        sheet.deleteLater()
                pick.clicked.connect(select_color)
            if field['_ui'].get('component')=='file-picker' and not field.get('secret'):
                container=QtWidgets.QWidget();line=QtWidgets.QHBoxLayout(container);line.setContentsMargins(0,0,0,0);line.setSpacing(4)
                copy=QtWidgets.QToolButton();copy.setText('复制路径');copy.setAccessibleName('复制完整路径');copy.clicked.connect(lambda checked=False,c=control:QtWidgets.QApplication.clipboard().setText(c.text()))
                control.textChanged.connect(lambda text,c=control,b=copy:(c.setToolTip(text),b.setEnabled(bool(text))));copy.setEnabled(bool(control.text()));control.setToolTip(control.text());line.addWidget(control,1);line.addWidget(copy)
        elif kind=='multiline':
            control=QtWidgets.QPlainTextEdit(str(field.get('value','')));control.setMinimumWidth(0);control.setReadOnly(bool(field.get('readOnly')));control.setMinimumHeight(max(100,round(100*self.ui_scale)));control.setMaximumHeight(round(240*self.ui_scale))
            if field.get('_stable') and not field.get('secret'):
                draft=self.drafts.get((key,field['name']))
                if draft is not None:control.setPlainText(draft);control.document().setModified(True)
            container=QtWidgets.QWidget();box=QtWidgets.QVBoxLayout(container);box.setContentsMargins(0,0,0,0);box.setSpacing(8);box.addWidget(control)
            if not field.get('readOnly'):
                save=ActionButton('更新');save.clicked.connect(lambda checked=False,f=fid,c=control,k=key:self.mutate(f,c.toPlainText(),page_key=k,source=c));row=QtWidgets.QHBoxLayout();row.addStretch();row.addWidget(save);box.addLayout(row)
        elif kind=='list':
            control=QtWidgets.QListWidget();control.setMinimumWidth(0);control.setSelectionMode(QtWidgets.QAbstractItemView.ExtendedSelection if field.get('multiple') else QtWidgets.QAbstractItemView.SingleSelection);control.setMinimumHeight(min(240,max(90,len(field.get('items',[]))*32+18)));control.setMaximumHeight(300);self.populate_list(control,field)
            control.itemSelectionChanged.connect(lambda f=fid,c=control,k=key:self.send_selection(f,c,page_key=k))
            control.itemChanged.connect(lambda item,f=fid,c=control,k=key:self.mutate(f,{'row':c.row(item),'checked':item.checkState()==QtCore.Qt.Checked},page_key=k,source=c))
        else:control=label('此设置类型暂不支持。')
        if self._page_data.get('commitControl'):
            editor=self.line_editor(control)
            if editor:editor.textEdited.connect(lambda _:self.update_save_mode(self._page_data))
        if kind=='preview' and key=='fences:wallpaper' and self._page_data.get('commitControl'):
            control.canvas.setProperty('thumbnail',True);control.canvas.set_scale(0)
            control.canvas.setToolTip('点击放大或收起预览')
            control.status.setVisible(control.canvas.image.isNull())
        if container is None:container=control
        control.setObjectName(field.get('name') or 'field_'+str(fid));control.setEnabled(field.get('enabled',True) and (key,fid) not in self._pending_actions);control.setAccessibleName(name);control.setAccessibleDescription(field.get('help',''))
        self.help.install(control,field.get('help') or name)
        if isinstance(control,PathView):self.help.install(control.path,control.full_path)
        if self.preview_field(field):
            notify=lambda *_,k=key,f=field,c=control:self.request_appearance_preview(k,f,c)
            if isinstance(control,SettingSlider):
                control.sliderPressed.connect(notify);control.sliderMoved.connect(notify);control.committed.connect(notify)
            elif isinstance(control,QtWidgets.QComboBox):control.activated[int].connect(notify)
            elif isinstance(control,QtWidgets.QLineEdit):control.textEdited.connect(notify)
            elif field['kind'] in ('boolean','toggle') and isinstance(control,QtWidgets.QAbstractButton):control.clicked.connect(notify)
        entry.update(control=control,container=container,row=container)
        return entry

    def render_fields(self,fields,page_data=None):
        self._rebuilding=True;self._render_serial+=1;self._deferred_fields.clear()
        module,page=self.current.split(':',1) if ':' in self.current else ('','')
        raw=page_data if page_data is not None else {'fields':fields}
        self._normalized=normalize_page(raw,module,page,self._render_serial)
        initial_cap=self.content_cap()
        widget=QtWidgets.QWidget(self.scroll.viewport());widget.setObjectName('pageCanvas');widget.setMaximumWidth(initial_cap);widget.setMinimumWidth(0);widget.resize(min(initial_cap,max(1,self.scroll.viewport().width())),self.scroll.viewport().height())
        layout=QtWidgets.QVBoxLayout(widget);layout.setContentsMargins(0,0,0,0);layout.setSpacing(15 if raw.get('commitControl') else 18)
        self.fields={};self.groups=[];self._rendered_rows=[]
        self.clear_page_actions()
        profile_pair=None
        pinned=SettingsGroup();pinned.setObjectName('pinnedPageActions');pinned.set_unframed();self.page_actions_layout.addWidget(pinned)
        pinned_tabs=[];pinned_other=[]
        for field in self._normalized['fields']:
            entry=self._create_control(field,widget);self.fields[field['id']]=entry
            if field.get('_absorbed'):entry['container'].hide()
        widget.fence_scene=None
        if self.current=='fences:appearance':
            picker=next((e['control'] for e in self.fields.values() if isinstance(e['control'],MaterialPicker)),None)
            switch=next((e['control'] for e in self.fields.values() if e['field'].get('name')=='fenceLiquidGlass' and isinstance(e['control'],Switch)),None)
            if picker is not None and switch is not None:
                widget.fence_scene=FenceScene(picker,switch,widget)
                layout.setSpacing(13)
                layout.addWidget(widget.fence_scene)
        for spec in self._normalized['groups']:
            group=SettingsGroup(spec.get('title',''),spec.get('columns',1));group.setProperty('compactColumns',bool(raw.get('commitControl')))
            if widget.fence_scene is not None:
                group.setSizePolicy(QtWidgets.QSizePolicy.Preferred,QtWidgets.QSizePolicy.Maximum)
                if spec['key'] in ('glass','motion'):
                    group.title.hide()
                    group.surface.setObjectName('appearanceSurface')
                    group.grid.setContentsMargins(5,3,5,3)
            if self._normalized['layout']=='window-effects':
                group.setSizePolicy(QtWidgets.QSizePolicy.Preferred,QtWidgets.QSizePolicy.Maximum)
                group.set_unframed()
                if spec['key']=='motion':group.surface.setObjectName('windowMotionSurface')
            if raw.get('commitControl'):group.setSizePolicy(QtWidgets.QSizePolicy.Preferred,QtWidgets.QSizePolicy.Maximum)
            if 'profileColumn' in spec and profile_pair is None:
                profile_pair=ProfileColumns();layout.addWidget(profile_pair)
            for field in spec.get('sourceHeadings',[]):
                entry=self.fields[field['id']];entry['container'].deleteLater();entry.update(control=group.title,container=group.title,row=group)
                entry['header']=group.title if spec['key'].startswith('@legacy:') else None
            for row in (item for source_row in spec['rows'] for item in presentation_rows(source_row)):
                if raw.get('commitControl'):
                    row=dict(row)
                    row['fields']=[f for f in row['fields'] if f.get('name')!=raw['commitControl']]
                    if not row['fields']:continue
                entries=[self.fields[f['id']] for f in row['fields']];controls=[e['container'] for e in entries]
                guide=next((e for e in entries if e['field']['_ui'].get('component')=='guide-topic'),None)
                if row.get('stationLink'):
                    view = QtWidgets.QWidget()
                    line = QtWidgets.QHBoxLayout(view)
                    line.setContentsMargins(12, 10, 12, 10)
                    line.setSpacing(16)
                    words = QtWidgets.QVBoxLayout()
                    words.setSpacing(4)
                    title = label('工具与模型跟随 AI 小站')
                    title.setProperty('section', True)
                    words.addWidget(title)
                    words.addWidget(controls[0])
                    line.addLayout(words, 1)
                    line.addWidget(controls[1])
                elif guide and guide['field']['kind']=='note':
                    body=QtWidgets.QWidget();box=QtWidgets.QVBoxLayout(body)
                    box.setContentsMargins(20,0,8,4);box.setSpacing(4)
                    box.addWidget(guide['container'])
                    if len(entries)>1:
                        links=ActionRow();links.flow.setContentsMargins(0,0,0,0)
                        for e in entries:
                            if e is not guide:
                                e['control'].setProperty('quietAction',True);links.add_action(e['control'])
                        box.addWidget(links)
                    view=GuideTopic(guide['field']['label'],guide['field'].get('help',''),body)
                    view.setObjectName(guide['field']['name']+'Section')
                    view.button.setToolTip(guide['field'].get('help',''))
                    if guide['field']['name']=='guideFiles':view.set_expanded(True)
                elif row.get('effectPart')=='duration':
                    duration,reset=entries
                    line=QtWidgets.QWidget()
                    box=QtWidgets.QHBoxLayout(line);box.setContentsMargins(0,0,0,0);box.setSpacing(8)
                    box.addWidget(duration['container'],1)
                    reset['control'].setProperty('quietAction',True)
                    reset['control'].setText('恢复默认')
                    box.addWidget(reset['control'])
                    view=SettingRow(duration['field']['label'],line);duration['label']=view.title
                elif row.get('effectPart')=='backend':
                    details=QtWidgets.QWidget();box=QtWidgets.QVBoxLayout(details)
                    box.setContentsMargins(20,2,0,4);box.setSpacing(6)
                    actions=ActionRow();actions.flow.setContentsMargins(0,0,0,0)
                    for entry in entries:
                        if entry['field']['kind']=='action':
                            entry['control'].setProperty('quietAction',True)
                            actions.add_action(entry['control'])
                        else:box.addWidget(entry['container'])
                    box.addWidget(actions)
                    view=DisclosureRow('图形后端与兼容性',details)
                    view.setObjectName('windowBackendDetails')
                elif row.get('entity'):
                    title=next((str(e['field'].get('value','')) for e in entries if e['field']['kind']=='heading'),'扩展')
                    toggle=next((e['control'] for e in entries if e['field']['kind']=='boolean'),None)
                    details=QtWidgets.QWidget();box=QtWidgets.QVBoxLayout(details);box.setContentsMargins(0,0,0,0);box.setSpacing(8)
                    for e in entries:
                        if e['field']['_role']=='detail':box.addWidget(e['container'])
                        elif e['field']['kind']!='boolean':e['container'].hide()
                    view=PluginRow(title,'',details,toggle)
                elif any(e['field']['kind']=='preview' for e in entries) and len(entries)>1:
                    preview=next(e['container'] for e in entries if e['field']['kind']=='preview')
                    files=QtWidgets.QWidget();box=QtWidgets.QVBoxLayout(files);box.setContentsMargins(0,0,0,0);box.setSpacing(8);actions=None
                    for e in entries:
                        f=e['field']
                        if f['kind']=='preview':continue
                        if f['kind']=='action':
                            if actions is None:actions=ActionRow();box.addWidget(actions)
                            actions.add_action(e['control']);e['action_container']=actions
                        else:
                            actions=None
                            if f['_role']=='detail' and f['_ui'].get('collapsible'):
                                disclosure=DisclosureRow(f.get('label') or '静态回退图片',e['container']);box.addWidget(disclosure);e['disclosure']=disclosure
                            else:box.addWidget(e['container'])
                    box.setAlignment(QtCore.Qt.AlignVCenter);view=WallpaperFileRow(preview,files)
                elif row['actions']:
                    view=ActionRow()
                    if widget.fence_scene is not None:
                        view.flow.setContentsMargins(4,0,4,0)
                    for e in entries:
                        if widget.fence_scene is not None:
                            e['control'].setProperty('quietAction',True)
                        view.add_action(e['control'])
                elif all(e['field']['kind'] in ('note','heading') for e in entries):
                    content=QtWidgets.QWidget();box=QtWidgets.QVBoxLayout(content);box.setContentsMargins(0,0,0,0);box.setSpacing(8)
                    for e in entries:box.addWidget(e['container'])
                    if all(e['field']['_role']=='detail' for e in entries) and any(e['field']['_ui'].get('collapsible') for e in entries):
                        view=DisclosureRow(entries[0]['field'].get('label') or '补充说明',content)
                    else:
                        view=QtWidgets.QWidget();box=QtWidgets.QVBoxLayout(view);box.setContentsMargins(12,8,12,8);box.addWidget(content)
                elif isinstance(entries[0]['control'],RadioChoice):
                    e=entries[0];view=ModeChoiceRow(e['field'].get('label') or '默认问答模式',e['container']);e['label']=view.title
                    for attached in row['attachments']:
                        entry=self.fields[attached['id']];entry['container'].deleteLater();entry.update(control=view.help,container=view.help,row=view)
                elif len(entries)==1 and entries[0]['field']['kind']=='tabs':
                    view=entries[0]['container']
                else:
                    e=entries[0];f=e['field']
                    row_type=MaterialRow if isinstance(e['control'],MaterialPicker) else SettingRow
                    view=row_type(f.get('label') or '设置项',e['container'],boolean=f['kind']=='boolean')
                    e['label']=view.title
                    for attached in row['attachments']:
                        entry=self.fields[attached['id']];entry['container'].deleteLater();presenter=view.title if attached['_role']=='label' else view.help;entry.update(control=presenter,container=presenter,row=view)
                if raw.get('commitControl') and isinstance(view,SettingRow):
                    view.layout().setContentsMargins(10,5,10,5)
                sticky=not row.get('effectPart') and (not raw.get('commitControl') or any(f['kind']=='tabs' for f in row['fields'])) and pinned_page_row(row,spec.get('title',''))
                is_header_save=(sticky and self.current.startswith('space:') and row['actions']
                                and len(entries)==1 and entries[0]['field'].get('kind')=='action'
                                and entries[0]['field'].get('label') in ('保存设置','保存','应用'))
                is_input_header_actions=(sticky and self.current.startswith('input:') and row['actions']
                                         and bool(entries) and all(e['field'].get('kind')=='action' for e in entries))
                if is_header_save or is_input_header_actions:
                    for e in entries:
                        ctrl=e['control']
                        self.header_actions_layout.addWidget(ctrl)
                        e['row']=ctrl
                        self._rendered_rows.append({'widget':ctrl,'spec':row,'group':None,'pinned':True,'header_action':True,'profile_column':False})
                    view.deleteLater()
                    continue
                if 'profileColumn' in spec and isinstance(view.layout(),QtWidgets.QVBoxLayout):view.layout().addStretch(1)
                owner=pinned if sticky else group
                if sticky:
                    (pinned_tabs if len(entries)==1 and entries[0]['field']['kind']=='tabs' else pinned_other).append(view)
                else:
                    owner.add_row(view)
                if 'profileColumn' in spec:profile_pair.add_profile_row(row['profileSlot'],spec['profileColumn'],view)
                record={'widget':view,'spec':row,'group':owner,'pinned':sticky,'profile_column':'profileColumn' in spec};self._rendered_rows.append(record)
                for e in entries:e['row']=e['control'] if row['actions'] else view
            if group.rows:
                self.groups.append(group)
                if 'profileColumn' in spec:
                    group.setObjectName('normalProfilePanel' if spec['profileColumn']==0 else 'quickProfilePanel')
                    profile_pair.add_group(group,spec['profileColumn'])
                else:layout.addWidget(group)
            else:group.setParent(widget);group.hide()
            if spec['rows'] and all(row['actions'] for row in spec['rows']) and not spec.get('title'):group.set_unframed()
        for view in pinned_tabs+pinned_other:pinned.add_row(view)
        if pinned.rows:self.groups.append(pinned)
        for field in self._normalized['fields']:
            if field.get('_absorbed')=='page-title':
                entry=self.fields[field['id']];entry['container'].deleteLater();entry.update(control=widget,container=widget,row=widget)
        for entry in self.fields.values():
            if entry['container'].parentWidget() is None:entry['container'].setParent(widget)
            if raw.get('commitControl') and entry['field'].get('name')==raw['commitControl']:
                entry['container'].hide();entry['row']=entry['control']
        self.no_results=QtWidgets.QWidget();empty=QtWidgets.QHBoxLayout(self.no_results);empty.setContentsMargins(0,0,0,0);empty.addWidget(label('未找到相关设置'),1);clear=ActionButton('清除搜索');clear.clicked.connect(self.search.clear);empty.addWidget(clear);layout.addWidget(self.no_results);self.no_results.hide()
        layout.addStretch()
        self.scroll.setUpdatesEnabled(False)
        try:
            self.set_content(widget);self._rebuilding=False
            self.page_actions.setVisible(bool(pinned.rows))
            self.refresh_semantic_rows();self.reflow()
        finally:
            self.scroll.setUpdatesEnabled(True)

    def refresh_semantic_rows(self):
        for record in self._rendered_rows:
            view=record['widget'];spec=record['spec'];fields=[self.fields[f['id']]['field'] for f in spec['fields']]
            spec['fields']=fields;spec['attachments']=[self.fields[f['id']]['field'] for f in spec['attachments']]
            if isinstance(view,(SettingRow,ModeChoiceRow)):
                f=fields[0];attached=[self.fields[f['id']]['field'] for f in spec['attachments']]
                texts=[f.get('help','')] if f.get('help') and f['help']!=f.get('label') else []
                texts += [str(item.get('value','')) for item in attached if item['_role']!='label']
                title=next((str(item.get('value','')) for item in attached if item['_role']=='label'),f.get('label','设置项'))
                view.title.setText(title);view.title.setEnabled(f.get('enabled',True));view.set_help('\n'.join(filter(None,texts)))
                view.control.setAccessibleDescription('\n'.join(filter(None,texts)));view.control.setProperty('helpText','\n'.join(filter(None,texts)) or title)
            elif isinstance(view,PluginRow):
                view.caption=next((str(f.get('value','')) for f in fields if f['kind']=='heading'),'扩展');view.name.setText(view.caption)
                view.state.setText(next((str(f.get('value','')) for f in fields if str(f.get('name','')).startswith('state:')),'状态未知' if not any(f['kind']=='boolean' for f in fields) else '已安装'))
                notice='\n'.join(str(f.get('value','')) for f in fields if str(f.get('name','')).startswith('unknown:'));view.notice.setText(notice);view.notice.setVisible(bool(notice))
                view.button.setAccessibleName(view.caption+('，已展开' if view.button.isChecked() else '，已折叠'))
        self.filter_search(self.search.text())

    @staticmethod
    def number_text(value,field):
        if field.get('name')=='liquidWindowMagicDuration' and value==0:return '系统默认'
        labels=field.get('valueLabels',[])
        if labels and 0<=int(value)<len(labels):return labels[int(value)]
        return ('%.*f'%(int(field.get('decimals',0)),value))+field.get('suffix','')

    def populate_list(self,control,field):
        blocker=QtCore.QSignalBlocker(control);control.clear()
        for data in field.get('items',[]):
            text = data['text']
            if data.get('checkable') and self.current == 'space:general':
                if text.startswith(('✔  ', '○  ')):
                    text = text[3:]
            item=QtWidgets.QListWidgetItem(text);control.addItem(item)
            flags=QtCore.Qt.ItemIsSelectable
            if data.get('enabled',True):flags|=QtCore.Qt.ItemIsEnabled
            if data.get('checkable'):flags|=QtCore.Qt.ItemIsUserCheckable
            item.setFlags(flags)
            if data.get('checkable'):item.setCheckState(QtCore.Qt.Checked if data.get('checked') else QtCore.Qt.Unchecked)
            item.setSelected(data.get('selected',False))
        current=field.get('value',-1)
        if isinstance(current,int) and 0<=current<control.count():control.setCurrentRow(current,QtCore.QItemSelectionModel.NoUpdate)
        del blocker

    def send_selection(self,fid,control,page_key=None):
        row=control.currentRow()
        if row>=0:self.mutate(fid,{'row':row,'selectedRows':[control.row(item) for item in control.selectedItems()]},page_key=page_key,source=control)

    def update_field(self,field,rollback=False):
        entry=self.fields.get(field['id'])
        if not entry:return False
        control=entry['control'];entry['field']=field
        if field.get('_absorbed'):
            if field['_absorbed']=='group-title' and entry.get('header') is not None:entry['header'].setText(str(field.get('value','')))
            self._deferred_fields.discard(field['id']);return True
        control.setEnabled(field.get('enabled',True) and (self.current,field['id']) not in self._pending_actions)
        focus=QtWidgets.QApplication.focusWidget();editor=self.line_editor(control)
        text_focus=(editor is not None or isinstance(control,QtWidgets.QPlainTextEdit)) and focus is not None and (focus is control or control.isAncestorOf(focus))
        if text_focus or self.modified(control) or isinstance(control,QtWidgets.QSlider) and control.isSliderDown() or isinstance(control,QtWidgets.QComboBox) and control.view().isVisible() or isinstance(control,QtWidgets.QListWidget) and focus is control and not rollback:
            self._deferred_fields.add(field['id']);return False
        blocker=QtCore.QSignalBlocker(control);value=field.get('value');kind=field['kind']
        if field.get('_swatch'):
            control.setProperty('swatch', field['_swatch'])
            control.setProperty('helpText', field.get('help') or field['label'])
            control.update()
        if kind in ('boolean','toggle'):control.setChecked(bool(value))
        elif kind=='number':
            control.setValue(round((float(value)-entry['low'])/entry['step']));entry['readout'].setText(self.number_text(value,field))
        elif kind in ('choice','tabs'):
            self.set_choice_value(control,field)
        elif kind in ('note','text','heading'):
            if isinstance(control,PathView):control.set_value(value or '')
            else:control.setText(str(value or ''))
            if kind=='heading' and entry.get('header') is not None:entry['header'].setText(str(value or ''))
        elif kind=='multiline' and not control.document().isModified():control.setPlainText(str(value or ''))
        elif kind=='list':self.populate_list(control,field)
        elif kind=='preview':control.set_data(value or '',field.get('previewStatus','') or ('随参数更新的示例预览' if self.current.startswith('input:') else ''),field.get('previewScale'))
        del blocker
        self._deferred_fields.discard(field['id']);return True

    def mutate(self,fid,value=None,activate=False,page_key=None,source=None):
        if self._rebuilding or self._updating_visibility or self._restoring_generation==self.generation:return False
        entry=self.fields.get(fid)
        if source is not None and (not entry or entry['control'] is not source or (page_key and page_key!=self.current)):return False
        if activate and self.current == 'peony:terminal' and fid == 'open-station' and entry:
            # Local navigation, not a Peony setting mutation. Let the native
            # AI page finish loading before positioning its profile section.
            target = self.view_states.setdefault('ai:general', {})
            target.update(jumpToModels=True, search='', scroll=0)
            target.pop('focus', None)
            target.pop('anchor', None)
            self.open_page('ai:general')
            return False
        if activate and (page_key or self.current,fid) in self._pending_actions:return False
        if activate and entry and entry['field'].get('confirm'):
            field = entry['field']
            caption = field.get('label', '').rstrip('…') or '确认'
            risky = field['_ui'].get('emphasis') == 'destructive' or field.get('name')=='liquidPanelResetDefaults'
            action = '确认恢复' if '恢复' in caption or '重置' in caption else caption
            if not prompt_sheet.confirm(self, caption + '？', field['confirm'], action, risky=risky):
                return False
            if self.fields.get(fid) is not entry or not entry['control'].isEnabled():
                return False
        key=page_key or self.current;module,page=key.split(':',1);generation=self.generation
        if not activate and entry and not entry['field'].get('_stable') and value!=entry['field'].get('value'):self._ambiguous_native_edit=True
        draft_key=(key,entry['field']['name']) if entry and entry['field'].get('_stable') and not entry['field'].get('secret') and isinstance(entry['control'],QtWidgets.QPlainTextEdit) else None
        visible=key==self.current
        if visible:
            self.revision+=1;self.request_serial+=1;self.busy=True
            if entry:self._deferred_fields.add(fid)
        if visible:
            # A transient second status line would resize the scene and cause
            # a new bake while applying every material. Keep errors visible.
            self.message.setText('' if key=='fences:appearance' else '正在处理…')
            self.save_mode.setText('正在处理')
            if self._page_data.get('commitControl') in ('applySettings','primarySettingsButton','launcherApply') and entry and entry['field']['kind']!='tabs' and entry['field']['name'] not in (self._page_data['commitControl'],'clipboardPersistence','clipboardVerifyIdentity','previewBackground'):
                self._page_data['dirty']=True
        revision=self.revision
        if activate:
            self._pending_actions.add((key,fid))
            if entry:entry['control'].setEnabled(False)
        submitted_control=entry['control'] if entry else None
        submitted_text=self._text_value(submitted_control)
        if not activate and submitted_text is not None:
            self._pending_text_sets[revision]={'fid':fid,'key':key}
        def done(result):
            if sip.isdeleted(self):return
            if not activate:self._pending_text_sets.pop(revision,None)
            if activate:
                self._pending_actions.discard((key,fid))
                current=self.fields.get(fid)
                if key==self.current and current and current['field']['kind'] in ('action','toggle'):
                    current['control'].setEnabled(current['field'].get('enabled',True));self._deferred_fields.add(fid)
            if not visible or generation!=self.generation:
                if not activate and self._queued_commit and self._saving==key:
                    self._queued_commit=False;self._saving=None;self._destination=None
                return
            current_entry=self.fields.get(fid)
            current_control=current_entry['control'] if current_entry else None
            text_matches=False
            if submitted_text is not None and current_control is submitted_control:
                text_matches=self._text_value(current_control)==submitted_text
            if not activate:
                if not result.get('ok'):
                    if self._queued_commit and self._saving==key:
                        self._queued_commit=False;self._saving=None;self._destination=None
                    if revision!=self.revision:
                        if not self._page_text_sets_open() and not self._pending_actions:
                            self.busy=False
                        self.update_save_mode(self._page_data)
                        if current_entry:current_entry['control'].setEnabled(current_entry['field'].get('enabled',True))
                        self.message.setText('保存失败，请检查凭据后重试。' if current_entry and current_entry['field'].get('secret') else result.get('error','保存失败'));self.save_mode.setText('操作失败');return
                else:
                    if text_matches:
                        editor=self.line_editor(current_control)
                        if editor:editor.setModified(False)
                        if isinstance(current_control,QtWidgets.QPlainTextEdit):current_control.document().setModified(False)
                        if draft_key and self.drafts.get(draft_key,submitted_text)==submitted_text:self.drafts.pop(draft_key,None)
                    if self._queued_commit and self._saving==self.current:
                        if not self._page_text_sets_open():
                            self._queued_commit=False
                            if any(self._text_value(e['control']) is not None and self.modified(e['control']) for e in self.fields.values()):
                                self._saving=None;self._destination=None;self.busy=False;self.update_save_mode(self._page_data)
                            else:
                                name=self._page_data.get('commitControl')
                                commit_entry=next((e for e in self.fields.values() if e['field'].get('name')==name),None)
                                if commit_entry:self.mutate(commit_entry['field']['id'],activate=True)
                                else:self._saving=None;self._destination=None;self.busy=False;self.update_save_mode(self._page_data)
                        return
                    if revision!=self.revision:return
            if revision!=self.revision:return
            self.busy=False
            entry=current_entry
            if result.get('ok') and draft_key and self.drafts.get(draft_key,submitted_text)==submitted_text:self.drafts.pop(draft_key,None)
            if not result.get('ok'):
                if activate or not self._saving:
                    self._saving = None
                    self._destination = None
                self.update_save_mode(self._page_data)
                if entry:entry['control'].setEnabled(entry['field'].get('enabled',True))
                if entry and entry['field']['kind'] in ('boolean','toggle','choice','number','tabs','list'):
                    self.update_field(entry['field'], rollback=True)
                    self.refresh_semantic_rows()
                self.message.setText('保存失败，请检查凭据后重试。' if entry and entry['field'].get('secret') else result.get('error','保存失败'));self.save_mode.setText('操作失败');return
            if submitted_text is not None and not text_matches:return
            entry=self.fields.get(fid)
            if entry:
                control=entry['control']
                control.setEnabled(entry['field'].get('enabled',True))
                editor=self.line_editor(control)
                if editor:editor.setModified(False)
                if isinstance(control,QtWidgets.QPlainTextEdit):control.document().setModified(False)
            if 'fields' in result:
                self.receive_page(result)
                if self._destination:self.finish_jump()
            else:
                if activate and self._saving==key:
                    self._saving=None;self._destination=None
                    self.update_save_mode(self._page_data)
                def refresh_after_action():
                    if sip.isdeleted(self):return
                    if generation==self.generation and revision==self.revision and self.isVisible():self.refresh(force=True)
                QtCore.QTimer.singleShot(100,refresh_after_action)
        args=[page,fid] if activate else [page,fid,json.dumps({'value':value},ensure_ascii=False)]
        self.backend.call(module,'Activate' if activate else 'Set',args,done)
        return True

    def update_results(self, query):
        targets = guide.search(query, self.catalog, self.page_cache)
        if targets == getattr(self, '_hits', None) and bool(query)==getattr(self,'_has_query',False): return
        self._has_query=bool(query)
        self._hits = targets
        self.hits.clear()
        for target in targets:
            page = guide.PAGES.get(target.page, '')
            text = target.caption if not page or page == target.caption else target.caption + '\n' + page
            item = QtWidgets.QListWidgetItem(text)
            item.setData(QtCore.Qt.UserRole, target)
            item.setToolTip(text)
            self.hits.addItem(item)
        row_height = self.hits.fontMetrics().height() * 2 + 18
        self.hits.setFixedHeight(min(216, max(82, self.height()//3), max(1,len(targets))*row_height+12))
        if query and not targets:
            empty = QtWidgets.QListWidgetItem('没有匹配的设置，试试更短的关键词')
            empty.setFlags(QtCore.Qt.NoItemFlags);self.hits.addItem(empty)
        self.hits.setVisible(bool(query))
        if targets:self.hits.setCurrentRow(0)

    def choose_result(self, item):
        if item and not self.hits.isHidden() and item.data(QtCore.Qt.UserRole):self.jump(item.data(QtCore.Qt.UserRole))

    def jump(self, target):
        if target.page != self.current and self._leaving_draft() and not self.confirm_discard():return
        self.search.clear()
        state = self.view_states.setdefault(target.page,{})
        state.update(search='',scroll=0);state.pop('anchor',None);state.pop('focus',None)
        self._destination = target
        if target.page != self.current:self.open_page(target.page)
        else:self.finish_jump()

    def finish_jump(self):
        target = self._destination
        if not target or self.current != target.page or self.busy:return
        if self._restoring_generation == self.generation:
            QtCore.QTimer.singleShot(15, lambda: None if sip.isdeleted(self) or self._destination is not target else self.finish_jump())
            return
        if target.tab:
            tab = next((e['field'] for e in self.fields.values() if e['field']['kind']=='tabs'),None)
            if tab and target.tab in tab.get('options',[]):
                index = tab['options'].index(target.tab)
                if tab.get('value') != index:
                    # A user-initiated navigation, never a background index write.
                    self._destination = target._replace(tab='')
                    self.mutate(tab['id'],index)
                    return
        self._destination = None
        generation = self.generation
        def reveal():
            if sip.isdeleted(self) or self.generation != generation:return
            row = None
            if target.page=='overview':
                if not hasattr(self,'diagnostics') or sip.isdeleted(self.diagnostics):return
                if target.field == 'diagnostics':
                    row = self.diagnostics;row.set_expanded(True)
                elif target.field == 'effects':row = self.effects_card
            elif target.field:
                for entry in self.fields.values():
                    field=entry['field']
                    if target.field not in (field.get('name'),field.get('label')):continue
                    row=entry['row']
                    if isinstance(row,DisclosureRow):row.set_expanded(True)
                    break
            if row is None or sip.isdeleted(row) or not self.scroll.widget().isAncestorOf(row):
                self.scroll.verticalScrollBar().setValue(0);return
            self.scroll.ensureWidgetVisible(row,12,36)
            if row.height()>self.scroll.viewport().height():
                self.scroll.verticalScrollBar().setValue(max(0,row.mapTo(self.scroll.widget(),QtCore.QPoint()).y()-12))
            mark = QtWidgets.QFrame(row)
            mark.setAttribute(QtCore.Qt.WA_TransparentForMouseEvents)
            mark.setObjectName('searchMark')
            mark.setStyleSheet('QFrame#searchMark{background:transparent;border:2px solid %s;border-radius:9px;}' % self.colors['accent'])
            mark.setGeometry(row.rect());mark.show();mark.raise_()
            QtCore.QTimer.singleShot(1700,mark.deleteLater)
        QtCore.QTimer.singleShot(50,reveal)

    def filter_search(self,query):
        previous=self._updating_visibility;self._updating_visibility=True
        try:self._filter_search(query)
        finally:self._updating_visibility=previous

    def navigation_ancestors(self,item,items=None):
        if items is None:items={self.navigation.item(i).data(QtCore.Qt.UserRole):self.navigation.item(i) for i in range(self.navigation.count())}
        result=[];parent=item.data(QtCore.Qt.UserRole+3)
        while parent and parent not in result:
            result.append(parent);parent=items[parent].data(QtCore.Qt.UserRole+3) if parent in items else ''
        return result

    def _filter_search(self,query):
        query=query.strip().casefold()
        self.update_results(query)
        navigation_items={self.navigation.item(i).data(QtCore.Qt.UserRole):self.navigation.item(i) for i in range(self.navigation.count())}
        matches_by_key={}
        for i in range(self.navigation.count()):
            item=self.navigation.item(i);key=item.data(QtCore.Qt.UserRole);cached=self.page_cache.get(key,[])
            matches=not query or query in item.text().casefold() or any(query in searchable_text(f) for f in cached) or any(query in title.casefold() for title in self.page_group_cache.get(key,[]))
            if query and any(hit.page==key for hit in self._hits):matches=True
            if key=='ai:general' and query:
                matches=matches or any(query.replace(' ','') in name for name in ('ai小站','ai宠物','宠物形象'))
            group=item.data(QtCore.Qt.UserRole+2)
            if group:item.setText(('▸  ' if group in self.collapsed else '▾  ')+MODULES[group][0])
            subgroup=item.data(QtCore.Qt.UserRole+5)
            if subgroup:item.setText(('▸  ' if subgroup in self.collapsed else '▾  ')+item.data(QtCore.Qt.UserRole+6))
            matches_by_key[key]=matches or key==self.current
        if query:
            for i in range(self.navigation.count()):
                item=self.navigation.item(i)
                if matches_by_key[item.data(QtCore.Qt.UserRole)]:
                    for ancestor in self.navigation_ancestors(item,navigation_items):matches_by_key[ancestor]=True
        for i in range(self.navigation.count()):
            item=self.navigation.item(i);ancestors=self.navigation_ancestors(item,navigation_items)
            collapsed=any((key.split(':')[0] if key.endswith(':__group__') else key) in self.collapsed for key in ancestors)
            item.setHidden(not matches_by_key[item.data(QtCore.Qt.UserRole)] or bool(not query and collapsed))
        if not self._normalized:return
        values={f.get('name'):f.get('value') for f in self._normalized['fields'] if f.get('_stable') and not f.get('secret')}
        shown={group:False for group in self.groups}
        for record in self._rendered_rows:
            if record.get('header_action') or record['group'] is None:
                record['widget'].setVisible(True)
                continue
            spec=record['spec'];view=record['widget'];group=record['group']
            fields=[self.fields[f['id']]['field'] for f in spec['fields']+spec['attachments']]
            primaries=[self.fields[f['id']]['field'] for f in spec['fields'] if field_visible(self.fields[f['id']]['field'],values)]
            available=[f for f in fields if field_visible(f,values)] if primaries else []
            backend_details=spec.get('effectPart')=='backend'
            group_match=bool(query and (query in group.title.text().casefold() or backend_details and query in view.caption.casefold()))
            match=bool(available) and (record.get('pinned') or not query or group_match or any(query in searchable_text(f) for f in available))
            if spec.get('effectPart')=='feedback' and fields[0].get('value','').strip() in ('','更改后立即生效并保存。'):
                match=False
            if self.current=='ai:general' and self._page_data.get('commitControl')=='applyBackendSettings' and len(fields)==1 and fields[0].get('name')=='settingsNote':
                note=fields[0].get('value','')
                if (note.startswith('外观与日常选项会即时保存') or note in ('外观与日常设置已即时应用并保存。','连接设置已应用。',self._page_data.get('draftIssue',''))):
                    match=False
            view.setVisible(match);shown[group]|=match
            for f in spec['fields']:
                entry=self.fields[f['id']];visible=field_visible(entry['field'],values)
                if spec.get('effectPart')=='duration' and f.get('name')=='liquidWindowMagicReset':
                    visible &= fields[0].get('value',0)!=0
                if spec['actions'] and not record.get('pinned'):visible &= not query or group_match or query in searchable_text(entry['field'])
                # Plugin headings/status are represented by their row widgets.
                if entry.get('disclosure'):
                    entry['disclosure'].setVisible(visible);entry['disclosure'].search_expansion(bool(query and query in searchable_text(entry['field'])),bool(query))
                elif not spec.get('entity') or entry['field']['_role']=='detail' or entry['field']['kind']=='boolean':entry['container'].setVisible(visible)
            if hasattr(view,'search_expansion'):view.search_expansion(bool(query and ((backend_details or any(f['_ui'].get('component')=='guide-topic' for f in available)) and match or any(query in searchable_text(f) for f in available if f['_role']=='detail'))),bool(query))
            action_containers={self.fields[f['id']].get('action_container') for f in spec['fields']}-{None}
            for container in action_containers:container.setVisible(any(not self.fields[f['id']]['control'].isHidden() for f in spec['fields'] if self.fields[f['id']].get('action_container') is container))
        scene=getattr(self.scroll.widget(),'fence_scene',None)
        if scene is not None:
            scene.setVisible(not query)
            scene.updatePreview()
            self.reflow_fence_help()
        if self._page_data.get('commitControl'):
            for row in self.scroll.findChildren(WallpaperFileRow):
                row.compact_height()
        available=self.content_width()
        for group,visible in shown.items():
            group.setVisible(visible)
            allow_cols=(self.current=='peony:general' or bool(self._page_data.get('commitControl')) or group.requested_columns==2)
            group.refresh_rows(allow_cols,available)
        for pair in self.scroll.findChildren(ProfileColumns):pair.schedule()
        self.page_actions.setVisible(any(record.get('pinned') and not record.get('header_action') and not record['widget'].isHidden() for record in self._rendered_rows))
        if hasattr(self,'no_results'):self.no_results.setVisible(bool(query) and not any(not record.get('pinned') and not record['widget'].isHidden() for record in self._rendered_rows))

    def render_overview(self,result):
        dashboard.overview(self,result)

    def render_recovery(self,result):
        self.description.setText('Ctrl + Alt + Shift + P 可独立唤起恢复中心，桌面或任务栏退出后仍可使用。')
        self.description.show()
        if not self.fields and not getattr(self.scroll.widget(),'_recovery',False):
            widget=QtWidgets.QWidget();widget._recovery=True
            layout=QtWidgets.QVBoxLayout(widget);layout.setContentsMargins(0,0,0,0)
            box=self.card(layout)
            heading=QtWidgets.QLabel('当前会话');heading.setProperty('section',True);box.addWidget(heading)
            self.recovery_status=QtWidgets.QLabel();self.recovery_status.setWordWrap(True);box.addWidget(self.recovery_status)
            launch=ActionButton('打开恢复中心');launch.setProperty('primary',True)
            def open_center():
                started = QtCore.QProcess.startDetached(str(Path.home()/'.local/bin/kylin-lqui-recovery'), [])
                if not (started[0] if isinstance(started, tuple) else started):
                    self.message.setText('未安装恢复中心，请更新会话组件。')
            launch.clicked.connect(open_center);box.addWidget(launch,0,QtCore.Qt.AlignLeft)
            layout.addStretch();self.set_content(widget)
        self.scroll.widget().setEnabled(True)
        desktop='Fences 与原生桌面' if result.get('fences') and result.get('native') else 'Fences' if result.get('fences') else '原生 Peony' if result.get('native') else '未显示'
        panel={'liquid-panel':'液态任务栏','native-panel':'原生任务栏','independent':'独立 Dock'}.get(result.get('taskbar'),'状态异常') if result.get('visibleTaskbarHosts')==1 else '未检测到唯一任务栏'
        menu='已连接' if result.get('menu') else '未连接'
        self.recovery_status.setText(f'桌面文件　{desktop}\n\n任务栏　　 {panel}\n\n开始菜单　{menu}' if result.get('ok') else '无法读取会话状态，请打开恢复中心重新检测。')

    def render_integration(self,result):
        widget=QtWidgets.QWidget();layout=QtWidgets.QVBoxLayout(widget);layout.setContentsMargins(0,0,0,0);layout.setSpacing(15)
        self.description.setText('按问题选择入口。修复操作只在你确认后执行。');self.description.show()
        sections=[('桌面、任务栏或开始菜单不见了？','按 Ctrl + Alt + Shift + P 打开独立恢复中心，或先检查缺失的组件。','查看桌面与恢复',lambda:self.open_page('fences:session')),
                  ('开了追光或点击反馈却没有效果？','“均衡”会暂停逐帧特效。切到“完整”后，再检查任务栏的自适应排列与动画设置。','前往全局特效',lambda:self.jump(guide.Target('overview','全局特效','effects'))),
                  ('只想恢复任务栏的长度和圆角？','在任务栏布局中选“仅恢复布局”。如果只想调长度，直接拖动“基础长度”。','定位任务栏长度',lambda:self.jump(guide.Target('panel:layout','任务栏长度','liquidPanelCenteredLength'))),
                  ('怎样整理桌面文件？','查看分区、排序、布局备份和小组件的操作方法。','桌面使用指南',lambda:self.open_page('fences:help')),
                  ('输入法没有候选词？','先在 Fcitx 中启用并选中 Rime。外观调整只影响预览，点“应用”才会保存。','查看输入法设置',lambda:self.open_page('input:general')),
                  ('AI 小站和 AI 空间有什么不同？','AI 小站管理对话模型和终端联动。AI 空间用于本地搜索和知识库，不必随登录启动。','设置 AI 小站',lambda:self.open_page('ai:general')),
                  ('找不到系统设置？','网络、声音、显示器和电源由 UKUI 系统设置管理。','打开系统设置',self.open_system)]
        grid=QtWidgets.QGridLayout();grid.setContentsMargins(0,0,0,0);grid.setHorizontalSpacing(16);grid.setVerticalSpacing(15)
        cards=[]
        for title,text,action,callback in sections:
            frame=QtWidgets.QFrame();frame.setProperty('card',True)
            box=QtWidgets.QVBoxLayout(frame);box.setContentsMargins(12,10,12,10);box.setSpacing(8)
            heading=QtWidgets.QLabel(title);heading.setProperty('section',True);box.addWidget(heading)
            body=QtWidgets.QLabel(text);body.setWordWrap(True);box.addWidget(body,1)
            button=ActionButton(action);button.clicked.connect(callback);box.addWidget(button,0,QtCore.Qt.AlignLeft)
            cards.append(frame)
        last_cols=[None]
        def reflow_help(available):
            cols=2 if available>=860 else 1
            if last_cols[0]==cols:return
            last_cols[0]=cols
            while grid.count():grid.takeAt(0)
            for idx,card in enumerate(cards):
                grid.addWidget(card,idx//cols,idx%cols)
            grid.setColumnStretch(0,1);grid.setColumnStretch(1,1 if cols==2 else 0)
        widget._page_reflow=reflow_help
        widget._help_grid=grid
        layout.addLayout(grid)
        layout.addStretch();self.set_content(widget)

    def render_unavailable(self, result):
        module = self.current.split(':')[0]
        name = MODULES[module][0]
        offline = result.get('offline',False)
        pending = self._startup_pending.get(module, 0) > time.monotonic()
        failed_start = module in self._startup_pending and not pending
        program = self.module_command(module)[0]
        installed = bool(program and Path(program).is_file() and os.access(program, os.X_OK))
        self.open_space.hide();self.message.setText('');self.save_mode.clear();self.description.hide()
        if module == 'peony':
            title, detail = '文件管理设置读取失败', '请刷新重试，或检查 Peony 组件是否已安装。'
        elif pending:
            title, detail = '正在加载' + name, '准备好后将自动显示设置，无需重复启动。'
        elif failed_start and offline:
            title, detail = name + ' 启动后未响应', '请先刷新。如果仍未连接，可再次启动或检查组件安装。'
        elif offline and not installed:
            title, detail = name + ' 尚未安装或入口不可用', '请安装或修复该组件，然后点右上角“刷新”。'
        elif offline and module == 'space':
            title, detail = 'AI 空间 · 按需打开', '只加载设置不会打开主窗口，也不会自动扫描文件或创建知识库。'
        elif offline:
            title, detail = name + ' 未运行', '启动后将自动加载设置。' if module not in ('fences','panel','launcher') else '请先检查桌面组件，避免重复启动。'
        else:
            title = {'timeout':'响应超时','permission':'访问受限'}.get(result.get('reason'),'暂时无法读取设置')
            detail = result.get('error') or '请稍后刷新重试。'
        signature = ('unavailable', self.current, title, detail, pending, offline, installed)
        if self.signature == signature:return
        self.signature = signature
        widget = QtWidgets.QWidget(); layout = QtWidgets.QVBoxLayout(widget)
        layout.setContentsMargins(0,0,0,0); box = self.card(layout)
        heading = label(title); heading.setProperty('section',True);box.addWidget(heading)
        box.addWidget(label(detail,True)); actions = ActionRow(); box.addWidget(actions)
        def add(text, callback, primary=False):
            button = ActionButton(text);button.setProperty('primary',primary)
            button.clicked.connect(lambda:callback());actions.add_action(button)
        if offline and installed and not pending:
            if module == 'space':
                add('只加载设置',self.start_module,True)
                add('打开 AI 空间',lambda:self.start_module(True))
            elif module in ('panel','launcher','fences'):
                add('检查与恢复',lambda:self.open_page('fences:session'),True)
            else:add('启动' + name,self.start_module,True)
        elif not pending and not offline:
            add('重新读取',self.reload_page,True)
        layout.addStretch();self.set_content(widget)

    @staticmethod
    def module_command(module,show_main=False):
        programs={
            'ai':(str(Path.home()/'.local/bin/liquid-cli'),['--resident']),
            'space':(str(Path.home()/'.local/bin/ai-space'),['--show'] if show_main else ['--settings-service']),
            'fences':(str(Path.home()/'.local/bin/ukui-fences'),[]),
            'launcher':(str(Path.home()/'.local/bin/ukui-kaishicaidan-launcher'),['--autostart']),
            'panel':(str(Path.home()/'.local/bin/ukui-panel-liquid-session'),[]),
            'input':(str(Path.home()/'.local/bin/fcitx-liquid-panel'),[]),
        }
        return programs.get(module, ('', []))

    def start_module(self,show_main=False):
        module=self.current.split(':')[0]
        if self._startup_pending.get(module,0)>time.monotonic():return
        program,args=self.module_command(module,show_main)
        if not Path(program).is_file():self.message.setText('模块尚未安装，请先完成组件安装。');return
        started=QtCore.QProcess.startDetached(program,args)
        if started[0] if isinstance(started,tuple) else started:
            self._startup_pending[module]=time.monotonic()+8
            generation=self.generation
            if not self.fields:self.render_unavailable({'offline':True})
            def retry():
                if sip.isdeleted(self) or generation!=self.generation:return
                self.load_catalogs();self.refresh(force=True)
            QtCore.QTimer.singleShot(600,retry)
        else:self.message.setText('启动失败，请检查组件安装。')

    def open_system(self):
        started=QtCore.QProcess.startDetached('ukui-control-center',[])
        if not (started[0] if isinstance(started,tuple) else started):self.message.setText('无法打开系统设置，请检查 UKUI 控制中心是否已安装。')

class Adaptor(QtDBus.QDBusAbstractAdaptor):
    QtCore.Q_CLASSINFO('D-Bus Interface','org.kylin.Lqui.Settings')
    @QtCore.pyqtSlot(str)
    def Open(self,page):self.parent().open_page(page)
    @QtCore.pyqtSlot(result=str)
    def State(self):return json.dumps(self.parent().view_state(),ensure_ascii=False)
    @QtCore.pyqtSlot(result=bool)
    def CloseForUpdate(self):
        window=self.parent()
        if QtWidgets.QApplication.activeModalWidget() or window.busy or window.drafts or window._page_data.get('dirty'):return False
        for entry in window.fields.values():
            if window.modified(entry['control']):return False
        return bool(window.close())

def main():
    QtCore.QCoreApplication.setAttribute(QtCore.Qt.AA_EnableHighDpiScaling)
    QtCore.QCoreApplication.setAttribute(QtCore.Qt.AA_UseHighDpiPixmaps)
    app=QtWidgets.QApplication(sys.argv);app.setApplicationName('kylin-lqui-settings');app.setApplicationDisplayName('Kylin-LQUI 设置');app.setDesktopFileName('kylin-lqui-settings')
    page='overview'
    if '--page' in sys.argv:
        index=sys.argv.index('--page')+1
        if index<len(sys.argv):page=sys.argv[index]
    bus=QtDBus.QDBusConnection.sessionBus()
    if not bus.registerService('org.kylin.Lqui.Settings'):
        interface=QtDBus.QDBusInterface('org.kylin.Lqui.Settings','/Settings','org.kylin.Lqui.Settings',bus);interface.call('Open',page);return 0
    window=SettingsWindow(initial_page=page);adaptor=Adaptor(window);bus.registerObject('/Settings',window,QtDBus.QDBusConnection.ExportAdaptors)
    return app.exec_()

if __name__=='__main__':sys.exit(main())
