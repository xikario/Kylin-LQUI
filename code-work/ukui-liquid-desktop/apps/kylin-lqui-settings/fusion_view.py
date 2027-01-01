import datetime,json,math,html
from PyQt5 import QtCore,QtGui,QtWidgets
try:from PyQt5 import sip
except ImportError:import sip
import popup_style
import prompt_sheet
from pathlib import Path
from ui_tokens import RADII
from low_cost_effects import attach_button,install_effects
from glass_widgets import GlassCard,CardChevron,AudioDeviceButton,glyph,blurred_capture,surface_ink

def build_fusion_style(light=False):
    tokens=dict(RADII, check=Path(__file__).with_name('check.svg').as_posix())
    if light:
        return '''
QWidget{font-family:"Noto Sans CJK SC";font-size:12px;color:#142230;}
QFrame[glass="true"],QWidget#content,QScrollArea,QScrollArea>QWidget>QWidget{background:transparent;border:0;}
QLabel{background:transparent;color:#142230;}
QLabel[muted="true"]{color:#3c5064;font-size:11px;}
QLabel#centerTitle{font-size:15px;font-weight:600;}
QLabel[cardTitle="true"]{font-size:14px;font-weight:600;}
QPushButton,QToolButton{background:rgba(255,255,255,188);color:#142230;border:1px solid rgba(20,38,58,30);border-radius:%(control)spx;padding:6px;}
QPushButton:hover,QToolButton:hover{background:rgba(255,255,255,222);}
QPushButton:pressed,QToolButton:pressed{background:rgba(255,255,255,245);}
QPushButton[accent="true"]:disabled{color:#3c5064;background:rgba(15,118,110,40);}
QPushButton:disabled,QToolButton:disabled{color:#7a8b9c;background:rgba(255,255,255,110);}
QToolButton[round="true"]{border-radius:21px;background:rgba(255,255,255,185);border:1px solid rgba(20,38,58,30);}
QToolButton[round="true"]:checked{background:#0f766e;color:#f4fbfa;border:1px solid #0f766e;}
QPushButton[flatText="true"]{background:transparent;border:0;text-align:left;padding:1px;}
QPushButton[quickAction="true"]{background:transparent;border:0;text-align:center;padding:0;}
QPushButton[quickAction="true"]:checked{background:rgba(15,118,110,45);}
QPushButton[audioDevice="true"]{background:rgba(255,255,255,185);border:1px solid rgba(20,38,58,30);border-radius:%(item)spx;padding:0;color:#142230;}
QPushButton[audioDevice="true"][current="true"]{background:rgba(15,118,110,38);border:1px solid rgba(15,118,110,95);}
QPushButton[powerProfile="true"]{text-align:left;background:rgba(255,255,255,192);border:1px solid rgba(20,38,58,30);border-radius:%(item)spx;padding:6px 10px;color:#142230;}
QPushButton[powerProfile="true"][current="true"]{color:#142230;background:rgba(29,116,216,38);border:1px solid rgba(29,116,216,105);}
QPushButton[primary="true"]{background:#0f766e;color:#f4fbfa;border:0;}
QComboBox,QLineEdit{background:rgba(255,255,255,175);color:#142230;border:1px solid rgba(20,38,58,28);border-radius:%(control)spx;padding:6px;}
QComboBox:focus,QLineEdit:focus,QPushButton:focus,QToolButton:focus{border-radius:%(control)spx;}
QComboBox::drop-down{border:0;width:24px;}
QComboBox QAbstractItemView{background:#f4f8fc;color:#142230;selection-background-color:#d7e8fb;}
QSlider::groove:horizontal{height:7px;background:rgba(20,38,58,38);border-radius:3px;}
QSlider::sub-page:horizontal{background:#1d74d8;border-radius:3px;}
QSlider::handle:horizontal{width:17px;margin:-5px 0;background:#ffffff;border:1px solid rgba(20,38,58,70);border-radius:%(control)spx;}
QScrollBar:vertical{width:10px;background:transparent;margin:2px;}
QScrollBar::handle:vertical{background:#8aa0b4;min-height:20px;border-radius:2px;}
QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}
QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:transparent;}
QTextBrowser{background:transparent;color:#142230;border:0;padding:0;}
QToolTip{background:#eef4fa;color:#27394d;border:1px solid #a7bdcf;padding:6px;}
QCalendarWidget QWidget{background:rgba(255,255,255,125);}
QCalendarWidget QAbstractItemView{background:rgba(255,255,255,125);color:#142230;}
QCheckBox{spacing:8px;color:#142230;}
QCheckBox::indicator{width:15px;height:15px;border-radius:5px;border:1px solid rgba(20,38,58,70);background:rgba(255,255,255,175);}
QCheckBox::indicator:checked{image:url("%(check)s");background:#0f766e;border-color:#0f766e;}
QCheckBox::indicator:focus{border-color:#1d74d8;}
QCheckBox:disabled{color:#7a8b9c;}
QMenu{background:#f4f8fc;color:#142230;border:1px solid rgba(20,38,58,28);padding:5px;}
QMenu::item{padding:6px 16px;border-radius:6px;}
QMenu::item:selected{background:#d7e8fb;}
QCalendarWidget QWidget#qt_calendar_navigationbar{background:rgba(255,255,255,160);}
QCalendarWidget QToolButton{background:transparent;color:#142230;padding:4px;border:0;}
QCalendarWidget QToolButton:hover{background:rgba(255,255,255,175);}
QCalendarWidget QSpinBox{background:#ffffff;color:#142230;border:1px solid rgba(20,38,58,28);border-radius:6px;}
''' % tokens
    return '''
QWidget{font-family:"Noto Sans CJK SC";font-size:12px;color:#f0f4fa;}
QFrame[glass="true"],QWidget#content,QScrollArea,QScrollArea>QWidget>QWidget{background:transparent;border:0;}
QLabel{background:transparent;color:#eef3fa;}
QLabel[muted="true"]{color:#dde6f0;font-size:11px;}
QLabel#centerTitle{font-size:15px;font-weight:600;}
QLabel[cardTitle="true"]{font-size:14px;font-weight:600;}
QPushButton,QToolButton{background:rgba(220,235,255,20);color:#eef4ff;border:0;border-radius:%(control)spx;padding:6px;}
QPushButton:hover,QToolButton:hover{background:rgba(220,235,255,45);}
QPushButton:pressed,QToolButton:pressed{background:rgba(220,235,255,70);}
QPushButton[accent="true"]:disabled{color:#e5f2ff;background:rgba(135,195,235,40);}
QPushButton:disabled,QToolButton:disabled{color:#a0acba;background:rgba(180,205,230,8);}
QToolButton[round="true"]{border-radius:%(pill)spx;background:rgba(230,239,252,38);}
QToolButton[round="true"]:checked{background:#ccdfed;}
QPushButton[flatText="true"]{background:transparent;text-align:left;padding:1px;}
QPushButton[quickAction="true"]{background:transparent;text-align:center;padding:0;}
QPushButton[quickAction="true"]:checked{background:rgba(80,145,190,45);}
QPushButton[audioDevice="true"]{background:rgba(220,235,255,15);border:1px solid rgba(215,234,255,24);border-radius:%(item)spx;padding:0;}
QPushButton[audioDevice="true"][current="true"]{background:rgba(135,195,235,40);border:1px solid rgba(190,225,250,95);}
QPushButton[powerProfile="true"]{text-align:left;background:rgba(220,235,255,15);border:1px solid rgba(215,234,255,24);border-radius:%(item)spx;padding:6px 10px;}
QPushButton[powerProfile="true"][current="true"]{color:#eef4ff;background:rgba(135,195,235,40);border:1px solid rgba(190,225,250,95);}
QPushButton[primary="true"]{background:#c18037;}
QComboBox,QLineEdit{background:rgba(10,18,28,125);color:#f1f5ff;border:1px solid rgba(215,234,255,65);border-radius:%(control)spx;padding:6px;}
QComboBox:focus,QLineEdit:focus,QPushButton:focus,QToolButton:focus{border-radius:%(control)spx;}
QComboBox::drop-down{border:0;width:24px;}
QComboBox QAbstractItemView{background:#293b4e;color:#f1f5ff;selection-background-color:#527b9c;}
QSlider::groove:horizontal{height:7px;background:rgba(230,240,255,55);border-radius:3px;}
QSlider::sub-page:horizontal{background:#d5e7f6;border-radius:3px;}
QSlider::handle:horizontal{width:17px;margin:-5px 0;background:#eef6ff;border:1px solid #b8ccdc;border-radius:%(control)spx;}
QScrollBar:vertical{width:10px;background:transparent;margin:2px;}
QScrollBar::handle:vertical{background:#8d9eae;min-height:20px;border-radius:2px;}
QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}
QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:transparent;}
QTextBrowser{background:transparent;color:#eef3fa;border:0;padding:0;}
QToolTip{background:#eef4fa;color:#27394d;border:1px solid #a7bdcf;padding:6px;}
QCalendarWidget QWidget{background:#293c50;}
QCalendarWidget QAbstractItemView{background:#293c50;color:#eff6ff;}
QCheckBox{spacing:8px;color:#eef4fa;}
QCheckBox::indicator{width:15px;height:15px;border-radius:5px;border:1px solid #90a0b0;background:rgba(0,0,0,25);}
QCheckBox::indicator:checked{image:url("%(check)s");background:#257967;border-color:#8bd7c2;}
QCheckBox::indicator:focus{border-color:white;}
QCheckBox:disabled{color:#acb6c1;}
QMenu{background:#222d38;color:#eef3fa;border:1px solid #495969;padding:5px;}
QMenu::item{padding:6px 16px;border-radius:6px;}
QMenu::item:selected{background:#38556a;}
QCalendarWidget QWidget#qt_calendar_navigationbar{background:#293c50;}
QCalendarWidget QToolButton{background:transparent;color:#edf4fa;padding:4px;}
QCalendarWidget QToolButton:hover{background:rgba(220,235,255,35);}
QCalendarWidget QSpinBox{background:#25323e;color:#edf4fa;border:1px solid #62819b;border-radius:6px;}
''' % tokens

def _tile_glyph_color(ink,enabled):
    if ink=='#142230':
        return '#f4fbfa' if enabled else '#3c5064'
    return '#3277ab' if enabled else '#e4edf7'

FUSION_STYLE=build_fusion_style(False)
class FusionView:
    def set_light_surface(self,light):
        light=bool(light)
        if getattr(self,'_fusion_light',False)==light:return
        self._fusion_light=light
        self.setStyleSheet(build_fusion_style(light))
        self._refresh_surface_glyphs()
        self.style().unpolish(self);self.style().polish(self);self.update()
    def _refresh_surface_glyphs(self):
        if sip.isdeleted(self):return
        ink=surface_ink(self)
        power='#0f766e' if ink=='#142230' else '#e6b66c'
        for button in self.findChildren(QtWidgets.QAbstractButton):
            if sip.isdeleted(button):continue
            name=button.property('glyphName')
            if not name:continue
            if button.property('round') and name in ('wifi','bluetooth'):
                button.setIcon(glyph(name,_tile_glyph_color(ink,button.isChecked())))
            elif button.objectName()=='power_quick_action':
                button.setIcon(glyph(name,power))
            else:
                button.setIcon(glyph(name,ink))
                if button.property('glyphInk') is not None:
                    button.setProperty('glyphInk',ink)
        for label in self.findChildren(QtWidgets.QLabel):
            if sip.isdeleted(label):continue
            name=label.property('glyphName')
            if not name:continue
            size=int(label.property('glyphSize') or 17)
            label.setPixmap(glyph(name,ink,size=size).pixmap(size,size))
        if getattr(self,'page',None)=='home':
            cover=getattr(self,'media_cover',None)
            if cover is not None and not sip.isdeleted(cover) and not getattr(self,'media_art',None):
                cover.setPixmap(glyph('music',ink,size=33).pixmap(33,33))
        for button in self.findChildren(AudioDeviceButton):
            if not sip.isdeleted(button):button.apply_surface_ink()
        reader=getattr(self,'notification_reader',None)
        if getattr(self,'page',None)=='home' and reader is not None and not sip.isdeleted(reader):
            self.notification_signature=None
            self.update_notifications()
    def reset_home_widgets(self):
        self.tiles={}
        self.media_card=None;self.media_cover=None;self.media_title=None;self.media_artist=None;self.media_buttons={}
        self.quick_cards={};self.quick_buttons={};self.dnd=None;self.dnd_card=None
        self.brightness=None;self.brightness_label=None
        self.notification_reader=None;self.clear_notifications=None;self.notification_prev=None;self.notification_next=None;self.notification_count=None;self.system_notifications=None
        self.power_summary_button=None
    def paintEvent(self,event):
        p=QtGui.QPainter(self);p.setCompositionMode(QtGui.QPainter.CompositionMode_Source);p.fillRect(self.rect(),QtCore.Qt.transparent)
    def card_widget(self,parent_layout=None,radius=popup_style.RADIUS):
        frame=GlassCard(self,radius);box=QtWidgets.QVBoxLayout(frame);box.setContentsMargins(13,10,13,10);box.setSpacing(5)
        if parent_layout is not None:parent_layout.addWidget(frame)
        return frame,box
    def card(self,layout):return self.card_widget(layout)[1]
    def device_list(self,layout):
        # Scroll the rows inside a fixed glass surface. A tall scrolling card
        # extends outside the captured scene and cannot be rendered by Snell.
        scroll=QtWidgets.QScrollArea();scroll.setWidgetResizable(True)
        scroll.setHorizontalScrollBarPolicy(QtCore.Qt.ScrollBarAlwaysOff)
        scroll.setVerticalScrollBarPolicy(QtCore.Qt.ScrollBarAsNeeded)
        scroll.setMinimumHeight(80)
        content=QtWidgets.QWidget();rows=QtWidgets.QVBoxLayout(content)
        rows.setContentsMargins(0,0,0,0);rows.setSpacing(5);rows.setAlignment(QtCore.Qt.AlignTop)
        scroll.setWidget(content);content.setAutoFillBackground(False);scroll.viewport().setAutoFillBackground(False)
        layout.addWidget(scroll,1)
        return scroll,rows
    def icon_button(self,name,tip,callback,size=30):
        button=QtWidgets.QToolButton();button.setProperty('glyphName',name);button.setIcon(glyph(name,surface_ink(self)));button.setIconSize(QtCore.QSize(19,19));button.setToolTip(tip);button.setAccessibleName(tip);button.setFixedSize(size,size);button.clicked.connect(callback);return button
    def show_page(self,page):
        self.scroll.setVerticalScrollBarPolicy(QtCore.Qt.ScrollBarAsNeeded);self.home_mode=page=='home';self.header_frame.setVisible(not self.home_mode)
        policy=self.status.sizePolicy();policy.setRetainSizeWhenHidden(not self.home_mode);self.status.setSizePolicy(policy)
        self.status.setMinimumHeight(0 if self.home_mode else 44);self.status.setMaximumHeight(16777215 if self.home_mode else 44)
        self.notification_page=0
        if page not in ('home','bluetooth'):
            self.show_detail(page)
            if page=='power':
                content=self.scroll.widget();layout=content.layout();frame,box=self.card_widget();layout.insertWidget(max(0,layout.count()-1),frame)
                row=QtWidgets.QGridLayout();box.addLayout(row)
                for i,(action,title) in enumerate([('lock','锁屏'),('suspend','睡眠'),('hibernate','休眠'),('logout','注销'),('reboot','重新启动'),('poweroff','关机')]):
                    button=QtWidgets.QPushButton(title);button.setObjectName('session_'+action);button.clicked.connect(lambda checked=False,a=action,t=title:self.confirm_session(a,t));row.addWidget(button,i//2,i%2)
                frame.show()
                self.apply_snapshot()
            self.set_position();install_effects(self,self.reduced_motion);return
        self.page=page;self.title.setText('蓝牙' if page=='bluetooth' else '控制中心');self.back.setVisible(page!='home')
        old=self.scroll.takeWidget()
        if old:old.deleteLater()
        self.volume=self.output=self.mute=self.wifi_toggle=self.network_list=self.power_text=self.profile=self.summary=self.calendar=None
        self.reset_home_widgets()
        self.reset_audio_details()
        content=QtWidgets.QWidget();content.setObjectName('content');layout=QtWidgets.QVBoxLayout(content);layout.setContentsMargins(0,0,0,0);layout.setSpacing(7)
        if page=='bluetooth':
            frame,box=self.card_widget(layout);row=QtWidgets.QHBoxLayout();self.bluetooth_toggle=QtWidgets.QCheckBox('启用蓝牙');self.bluetooth_toggle.clicked.connect(lambda value:self.action('bluetooth-enabled',{'value':value}));row.addWidget(self.bluetooth_toggle,1);scan=QtWidgets.QPushButton('查找设备');scan.clicked.connect(lambda:self.action('bluetooth-scan',{}));row.addWidget(scan);box.addLayout(row);self.bluetooth_scroll,self.bluetooth_list=self.device_list(box);self.bluetooth_signature=None
        else:self.build_home(layout)
        self.scroll.setWidget(content);content.setAutoFillBackground(False);self.scroll.viewport().setAutoFillBackground(False);self.apply_snapshot();self.set_position();install_effects(self,self.reduced_motion)
    def build_home(self,layout):
        self.media_art=None
        top=QtWidgets.QHBoxLayout();top.setSpacing(7);layout.addLayout(top)
        left=QtWidgets.QVBoxLayout();left.setSpacing(7);top.addLayout(left,1)
        self.tiles={}
        for kind,title in [('wifi','Wi-Fi'),('bluetooth','蓝牙')]:
            frame,box=self.card_widget(left,27);frame.setFixedHeight(67);row=QtWidgets.QHBoxLayout();row.setSpacing(8);box.addLayout(row);box.setContentsMargins(10,7,9,7)
            toggle=self.icon_button(kind,'开关'+title,lambda checked=False,k=kind:self.toggle_connectivity(k),42);toggle.setProperty('round',True);toggle.setCheckable(True);row.addWidget(toggle)
            words=QtWidgets.QVBoxLayout();words.setSpacing(0);label=QtWidgets.QPushButton(title);label.setProperty('flatText',True);label.setStyleSheet('font-size:14px;font-weight:600;');label.clicked.connect(lambda checked=False,k=kind:self.navigate(k));words.addWidget(label);detail=self.label('正在读取',True);detail.setWordWrap(False);words.addWidget(detail);row.addLayout(words,1)
            arrow=CardChevron(title+'详情');arrow.setObjectName(kind+'_details');arrow.clicked.connect(lambda checked=False,k=kind:self.navigate(k));row.addWidget(arrow);self.tiles[kind]=(frame,toggle,detail)
        frame,box=self.card_widget(radius=25);top.addWidget(frame,1);frame.setFixedHeight(141);self.media_card=frame
        row=QtWidgets.QHBoxLayout();self.media_cover=QtWidgets.QLabel();self.media_cover.setFixedSize(43,43);self.media_cover.setPixmap(glyph('music',surface_ink(self),size=35).pixmap(35,35));row.addWidget(self.media_cover);words=QtWidgets.QVBoxLayout();words.setSpacing(1);self.media_title=self.label('暂无播放');self.media_title.setProperty('cardTitle',True);self.media_title.setMaximumHeight(43);self.media_artist=self.label('媒体播放',True);self.media_artist.setMaximumHeight(30);words.addWidget(self.media_title);words.addWidget(self.media_artist);row.addLayout(words,1);box.addLayout(row);box.addStretch();transport=QtWidgets.QHBoxLayout();self.media_buttons={}
        for key,shape in [('Previous','previous'),('PlayPause','play'),('Next','next')]:
            button=self.icon_button(shape,{'Previous':'上一首','PlayPause':'播放 / 暂停','Next':'下一首'}[key],lambda checked=False,m=key:self.media_command(m),30);transport.addWidget(button);self.media_buttons[key]=button
        box.addLayout(transport)
        row=QtWidgets.QHBoxLayout();row.setSpacing(7);layout.addLayout(row)
        self.quick_cards={};self.quick_buttons={}
        for name,title,tip,icon,callback in (
            ('display','显示设置','显示设置','display',lambda:self.launch_args('ukui-control-center',['-m','Display'])),
            ('power','电源','电池、电源与会话','power',lambda:self.navigate('power')),
            ('dnd','勿扰模式','勿扰模式','bell',lambda checked:self.action('dnd',{'value':checked}))):
            frame,box=self.card_widget(radius=21);frame.setFixedHeight(43);frame.setMinimumWidth(0)
            frame.setSizePolicy(QtWidgets.QSizePolicy.Ignored,QtWidgets.QSizePolicy.Fixed)
            row.addWidget(frame,1);box.setContentsMargins(0,0,0,0)
            button=QtWidgets.QPushButton(title);button.setObjectName(name+'_quick_action');button.setProperty('glyphName',icon);button.setIcon(glyph(icon,'#0f766e' if name=='power' and surface_ink(self)=='#142230' else '#e6b66c' if name=='power' else surface_ink(self)))
            button.setIconSize(QtCore.QSize(19,19));button.setToolTip(tip);button.setAccessibleName(tip);button.setProperty('quickAction',True);button.setFixedHeight(41);button.setCheckable(name=='dnd');button.clicked.connect(callback)
            box.addWidget(button);self.quick_cards[name]=frame;self.quick_buttons[name]=button
        self.dnd=self.quick_buttons['dnd'];self.dnd_card=self.quick_cards['dnd']
        frame,box=self.card_widget(layout);self.brightness,self.brightness_label=self.slider_card(box,'显示亮度','sun',5,100,'brightness');self.brightness.setToolTip('通过系统显示服务调节画面亮度；显示器的其他选项可从显示设置打开。');frame.setFixedHeight(70)
        frame,box=self.card_widget(layout);self.build_audio(box);frame.setFixedHeight(76)
        frame,box=self.card_widget(layout);head=QtWidgets.QHBoxLayout();title=self.label('通知历史');title.setProperty('cardTitle',True);head.addWidget(title,1);self.clear_notifications=QtWidgets.QPushButton('清空');self.clear_notifications.setFixedHeight(25);self.clear_notifications.clicked.connect(lambda:self.action('notifications-clear',{}));head.addWidget(self.clear_notifications);box.addLayout(head);self.notification_reader=QtWidgets.QTextBrowser();self.notification_reader.setObjectName('notificationReader');self.notification_reader.setOpenLinks(False);self.notification_reader.setHorizontalScrollBarPolicy(QtCore.Qt.ScrollBarAlwaysOff);self.notification_reader.setMinimumHeight(55);self.notification_reader.setSizePolicy(QtWidgets.QSizePolicy.Expanding,QtWidgets.QSizePolicy.Ignored);box.addWidget(self.notification_reader,1);self.notification_signature=None
        nav=QtWidgets.QHBoxLayout();self.notification_prev=QtWidgets.QPushButton('‹');self.notification_next=QtWidgets.QPushButton('›');self.notification_prev.setFixedSize(23,22);self.notification_next.setFixedSize(23,22);self.notification_prev.clicked.connect(lambda:self.page_notifications(-1));self.notification_next.clicked.connect(lambda:self.page_notifications(1));self.notification_count=self.label('',True);nav.addWidget(self.notification_prev);nav.addWidget(self.notification_count);nav.addWidget(self.notification_next);nav.addStretch();self.system_notifications=QtWidgets.QPushButton('系统通知');self.system_notifications.setFixedHeight(24);self.system_notifications.clicked.connect(self.open_system_notifications);nav.addWidget(self.system_notifications);box.addLayout(nav)
        foot,box=self.card_widget(layout,17);foot.setFixedHeight(38);box.setContentsMargins(9,3,9,3);row=QtWidgets.QHBoxLayout();self.power_summary_button=QtWidgets.QPushButton('电池');self.power_summary_button.setProperty('flatText',True);self.power_summary_button.clicked.connect(lambda:self.navigate('power'));row.addWidget(self.power_summary_button,1);settings=QtWidgets.QPushButton('设置');settings.clicked.connect(lambda:self.launch_args(str(__import__('pathlib').Path.home()/'.local/bin/kylin-lqui-settings'),['--page','panel:layout']));row.addWidget(settings);row.addWidget(self.icon_button('close','收起',self.dismiss,27));box.addLayout(row)
    def slider_card(self,box,title,icon_name,low,high,operation):
        head=QtWidgets.QHBoxLayout();head.addWidget(self.label(title),1);readout=self.slider_readout();head.addWidget(readout);box.addLayout(head);row=QtWidgets.QHBoxLayout();icon=QtWidgets.QLabel();icon.setProperty('glyphName',icon_name);icon.setProperty('glyphSize',17);icon.setPixmap(glyph(icon_name,surface_ink(self),size=17).pixmap(17,17));row.addWidget(icon);slider=QtWidgets.QSlider(QtCore.Qt.Horizontal);slider.setRange(low,high);row.addWidget(slider,1);box.addLayout(row);slider.valueChanged.connect(lambda value:readout.setText(str(value)+'%'));self.bind_slider(slider,operation);return slider,readout
    def slider_readout(self):
        label=self.label('—');label.setWordWrap(False);label.setFixedSize(72,20);label.setAlignment(QtCore.Qt.AlignRight|QtCore.Qt.AlignVCenter);return label
    def bind_slider(self,slider,operation):
        def commit(value):
            values={'value':value}
            if operation=='input-volume':
                values['id']=(self.data.get('microphone',{}).get('selected') or {}).get('id')
                if not values['id']:return
            self.action(operation,values)
        slider.sliderReleased.connect(lambda:commit(slider.value()))
        def keyboard(action):
            if slider.isSliderDown():return
            value=slider.sliderPosition();QtCore.QTimer.singleShot(0,lambda:commit(value))
        slider.actionTriggered.connect(keyboard)
    def build_audio(self,box,title='声音'):
        head=QtWidgets.QHBoxLayout();self.audio_title=self.label(title);head.addWidget(self.audio_title,1);self.volume_label=self.slider_readout();head.addWidget(self.volume_label)
        if self.page=='home':
            output=self.icon_button('chevron','输出设备与声音设置',lambda:self.navigate('sound'),24);head.addWidget(output)
        box.addLayout(head);row=QtWidgets.QHBoxLayout();self.mute=self.icon_button('sound','静音 / 取消静音',lambda:self.action('mute',{'value':not (self.data.get('audio',{}).get('selected') or {}).get('muted',False)}),26);row.addWidget(self.mute);self.volume=QtWidgets.QSlider(QtCore.Qt.Horizontal);self.volume.setRange(0,100);row.addWidget(self.volume,1);box.addLayout(row);label=self.volume_label;self.volume.valueChanged.connect(lambda value:label.setText(str(value)+'%'));self.bind_slider(self.volume,'volume')
    def reset_audio_details(self):
        self.audio_device_lists={};self.mic_volume=None;self.mic_mute=None;self.mic_label=None;self.mic_title=None
    def build_sound_panel(self,box):
        self.build_audio(box,'扬声器与耳机');self.build_audio_devices(box,'output','输出设备')
        line=QtWidgets.QFrame();line.setFixedHeight(1);line.setStyleSheet('background:rgba(220,235,255,45);border:0;');box.addWidget(line)
        head=QtWidgets.QHBoxLayout();self.mic_title=self.label('麦克风');head.addWidget(self.mic_title,1);self.mic_label=self.slider_readout();head.addWidget(self.mic_label);box.addLayout(head)
        row=QtWidgets.QHBoxLayout();self.mic_mute=self.icon_button('microphone','麦克风静音 / 取消静音',self.toggle_microphone,26);row.addWidget(self.mic_mute)
        self.mic_volume=QtWidgets.QSlider(QtCore.Qt.Horizontal);self.mic_volume.setRange(0,100);row.addWidget(self.mic_volume,1);box.addLayout(row)
        readout=self.mic_label;self.mic_volume.valueChanged.connect(lambda value:readout.setText(str(value)+'%'));self.bind_slider(self.mic_volume,'input-volume')
        self.build_audio_devices(box,'input','输入设备')
    def build_audio_devices(self,box,kind,title):
        box.addWidget(self.label(title,True));scroll,rows=self.device_list(box)
        empty=self.label('正在读取设备…',True);rows.addWidget(empty)
        self.audio_device_lists[kind]={'scroll':scroll,'layout':rows,'buttons':{},'empty':empty}
    def update_audio_devices(self,kind,items,selected,busy,loading=False):
        view=self.audio_device_lists.get(kind)
        if view is None:return
        ids={item['id'] for item in items};buttons=view['buttons']
        for ident in list(buttons):
            if ident not in ids:
                button=buttons.pop(ident);view['layout'].removeWidget(button);button.hide();button.deleteLater()
        view['empty'].setText('正在读取设备…' if loading else '未检测到输出设备' if kind=='output' else '未检测到麦克风')
        view['empty'].setVisible(not items)
        for item in items:
            ident=item['id'];button=buttons.get(ident)
            if button is None:
                button=AudioDeviceButton(ident,kind);attach_button(button,self.reduced_motion);buttons[ident]=button;view['layout'].addWidget(button)
                button.clicked.connect(lambda checked=False,b=button:self.choose_audio_device(b.kind,b.device_id));button.show()
            button.set_device(item.get('displayName',item['name']),ident==selected,item.get('detail',''),item['name']);button.setEnabled(not busy)
    def choose_audio_device(self,kind,ident):
        domain='audio' if kind=='output' else 'microphone'
        if ident==(self.data.get(domain,{}).get('selected') or {}).get('id'):return
        self.action(kind,{'id':ident})
    def toggle_microphone(self):
        selected=self.data.get('microphone',{}).get('selected') or {}
        if selected.get('id'):self.action('input-mute',{'id':selected['id'],'value':not selected.get('muted',False)})
    def page_geometry(self,page):
        screen=QtWidgets.QApplication.screenAt(self.anchor.center()) or QtWidgets.QApplication.primaryScreen();area=screen.availableGeometry().adjusted(7,7,-7,-7)
        # One stable canvas for internal pages keeps the header/back target in
        # place instead of jumping between 340/440/520/660px bottom anchors.
        size=QtCore.QSize(min(390,area.width()),min(660,area.height()))
        # Align the visible card edge, excluding the transparent window margin.
        x=self.anchor.left()-self.layout().contentsMargins().left();y=self.anchor.top()-size.height()-popup_style.GAP
        if y<area.top():y=self.anchor.bottom()+popup_style.GAP
        point=QtCore.QPoint(max(area.left(),min(x,area.right()-size.width()+1)),max(area.top(),min(y,area.bottom()-size.height()+1)))
        return QtCore.QRect(point,size)
    def set_position(self):
        target=self.page_geometry(self.page)
        # X11/WM rounding at fractional DPR may settle 390 logical pixels to
        # 389. Keep that settled width instead of resizing/rebaking every poll.
        if self.isVisible() and abs(self.width()-target.width())<=1:target.setWidth(self.width())
        self.resize(target.size());point=target.topLeft()
        self.popup_target=QtCore.QRect(point,self.size());self.material_origin=point
        if self.popup_motion.state()!=QtCore.QAbstractAnimation.Running:self.move(point)
    def capture_backdrop(self):
        # A calendar-first opening can return to the taller home, and near an
        # edge some pages flip to the other side of the anchor. Capture their
        # union while hidden; internal navigation must never capture itself.
        self.backdrop_region=QtCore.QRect(self.geometry())
        for page in ('home','wifi','bluetooth','sound','power','calendar'):
            self.backdrop_region=self.backdrop_region.united(self.page_geometry(page))
        self.backdrop=blurred_capture(self,async_native=True);self.update()
    def apply_snapshot(self,force=False):
        if not force and (self.opening_pending or self.navigation_active or self.popup_motion.state()==QtCore.QAbstractAnimation.Running):
            self.snapshot_pending=True;return
        self.snapshot_pending=False
        self.apply_detail_snapshot()
        self.status.setVisible(bool(self.status.text()) and (self.page!='home' or not self.changing))
        if self.page!='home':self.set_position()
        if self.mute:
            mute_name='muted' if (self.data.get('audio',{}).get('selected') or {}).get('muted') else 'sound'
            self.mute.setText('');self.mute.setProperty('glyphName',mute_name);self.mute.setIcon(glyph(mute_name,surface_ink(self)))
        if self.page=='power':
            available = self.data.get('session', {}).get('actions', {})
            for button in self.scroll.widget().findChildren(QtWidgets.QPushButton):
                name = button.objectName()
                if name.startswith('session_'):
                    button.setEnabled(bool(available.get(name[8:])) and not self.is_busy('session'))
        if self.page=='bluetooth':self.update_bluetooth();return
        if self.page!='home':return
        for kind,(frame,toggle,label) in self.tiles.items():
            data=self.data.get(kind,{});enabled=bool(data.get('enabled'));blocker=QtCore.QSignalBlocker(toggle);toggle.setChecked(enabled);del blocker;toggle.setEnabled(bool(data.get('available')) and not self.is_busy(kind));ink=surface_ink(self);toggle.setIcon(glyph(kind,_tile_glyph_color(ink,enabled)));frame.set_active(enabled)
            if not data.get('available'):text='未检测到设备'
            elif not enabled:text='已关闭'
            elif kind=='wifi':text=next((n['ssid'] for n in data.get('networks',[]) if n['connected']),'未连接')
            else:text=next((n['name'] for n in data.get('devices',[]) if n['connected']),'已开启')
            label.setText(label.fontMetrics().elidedText(text,QtCore.Qt.ElideRight,100));label.setToolTip(text)
        brightness=self.data.get('brightness',{});self.brightness.setEnabled(bool(brightness.get('available')))
        if not self.brightness.isSliderDown() and not self.is_busy('brightness') and 'brightness' not in self.pending_actions:blocker=QtCore.QSignalBlocker(self.brightness);self.brightness.setValue(brightness.get('value',5));del blocker;self.brightness_label.setText(str(brightness['value'])+'%' if brightness.get('available') else '未支持')
        if not self.controls_ready and self.controls_reading:
            self.brightness.setEnabled(False)
            self.brightness_label.setText('读取中…')
        notify=self.data.get('notifications',{});blocker=QtCore.QSignalBlocker(self.dnd);self.dnd.setChecked(bool(notify.get('dnd')));del blocker;self.dnd.setEnabled(bool(notify.get('dndAvailable')) and not self.is_busy('notifications'));self.dnd.setText('勿扰已开启' if notify.get('dnd') else '勿扰模式');self.dnd_card.set_active(bool(notify.get('dnd')))
        self.update_notifications();player=self.data.get('media',{}).get('player',{});self.media_title.setText(player.get('title') or '暂无播放');self.media_artist.setText(player.get('artist') or '打开播放器即可控制');self.media_card.set_active(bool(player.get('playing')))
        for method,button in self.media_buttons.items():button.setEnabled(bool(player.get('canControl')) and (method=='PlayPause' or player.get('can'+method)) and not self.is_busy('media'))
        play_name='pause' if player.get('playing') else 'play';self.media_buttons['PlayPause'].setProperty('glyphName',play_name);self.media_buttons['PlayPause'].setIcon(glyph(play_name,surface_ink(self)))
        art=player.get('art','')
        if getattr(self,'media_art',None)!=art:
            self.media_art=art;url=QtCore.QUrl(art);image=QtGui.QPixmap(url.toLocalFile()) if url.isLocalFile() else QtGui.QPixmap()
            if not image.isNull():
                dpr=self.devicePixelRatioF();cover=image.scaled(round(43*dpr),round(43*dpr),QtCore.Qt.KeepAspectRatio,QtCore.Qt.SmoothTransformation);cover.setDevicePixelRatio(dpr);self.media_cover.setPixmap(cover)
            else:self.media_cover.setPixmap(glyph('music',surface_ink(self),size=33).pixmap(33,33))
        self.power_summary_button.setText(self.power_summary(self.data.get('power',{})))
    def toggle_connectivity(self,kind):self.action('wifi-enabled' if kind=='wifi' else 'bluetooth-enabled',{'value':not self.data.get(kind,{}).get('enabled',False)})
    def media_command(self,method):self.action('media',{'service':self.data.get('media',{}).get('player',{}).get('service'),'method':method})
    def update_bluetooth(self):
        data=self.data.get('bluetooth',{});blocker=QtCore.QSignalBlocker(self.bluetooth_toggle);self.bluetooth_toggle.setChecked(data.get('enabled',False));del blocker;self.bluetooth_toggle.setEnabled(bool(data.get('available')) and not self.is_busy('bluetooth'));signature=json.dumps([data,self.is_busy('bluetooth')],sort_keys=True)
        if signature==self.bluetooth_signature:return
        self.bluetooth_signature=signature
        while self.bluetooth_list.count():
            item=self.bluetooth_list.takeAt(0)
            if item.widget():item.widget().deleteLater()
        if not data.get('available'):self.bluetooth_list.addWidget(self.label('未检测到蓝牙适配器',True))
        elif not data.get('enabled'):self.bluetooth_list.addWidget(self.label('蓝牙已关闭',True))
        elif not data.get('devices'):self.bluetooth_list.addWidget(self.label('点击“查找设备”，配对确认由系统处理。',True))
        for device in data.get('devices',[]):
            button=QtWidgets.QPushButton(device['name'].replace('&','&&')+' · '+('断开连接' if device['connected'] else '连接' if device['paired'] else '配对并连接'));button.setEnabled(not self.is_busy('bluetooth'));button.clicked.connect(lambda checked=False,d=device:self.action('bluetooth-device',{'id':d['id']}));self.bluetooth_list.addWidget(button);attach_button(button,self.reduced_motion)
        for i in range(self.bluetooth_list.count()):
            widget=self.bluetooth_list.itemAt(i).widget()
            if widget:widget.show()
    def page_notifications(self,delta):self.notification_page=max(0,self.notification_page+delta);self.notification_signature=None;self.update_notifications()
    def update_notifications(self):
        data=self.data.get('notifications',{});entries=data.get('entries',[]);pages=max(1,math.ceil(len(entries)/2));self.notification_page=min(self.notification_page,pages-1);signature=json.dumps([entries,self.notification_page,data.get('systemCount')],sort_keys=True)
        self.clear_notifications.setEnabled(bool(entries) and not self.is_busy('notifications'));self.notification_prev.setEnabled(self.notification_page>0);self.notification_next.setEnabled(self.notification_page<pages-1);self.notification_count.setText(str(self.notification_page+1)+' / '+str(pages) if entries else '');self.system_notifications.setText('系统通知'+(' · '+str(data['systemCount']) if data.get('systemCount') else ''))
        if signature==self.notification_signature:return
        self.notification_signature=signature
        parts=[]
        for item in entries[self.notification_page*2:self.notification_page*2+2]:
            document=QtGui.QTextDocument();document.setHtml(item.get('body',''))
            body=html.escape(document.toPlainText()).replace('\n','<br>')
            title=html.escape(item.get('app','')+' · '+item.get('title',''))
            ink='#142230' if surface_ink(self)=='#142230' else '#eef3fa'
            parts.append('<p style="margin:0 0 12px;color:'+ink+'"><b>'+title+'</b><br>'+body+'</p>')
        empty='#3c5064' if surface_ink(self)=='#142230' else '#c4cfde'
        self.notification_reader.setHtml(''.join(parts) or '<p style="color:'+empty+'">暂无新通知</p>')
        self.notification_reader.verticalScrollBar().setValue(0)
    def confirm_session(self,action,title):
        detail = {
            'lock': '解锁后可以继续当前工作。',
            'suspend': '电脑将进入睡眠，唤醒后可以继续当前工作。',
            'hibernate': '系统会保存当前会话并进入休眠。',
            'logout': '所有应用将关闭，请先保存工作。',
            'reboot': '系统将关闭所有应用并重新启动，请先保存工作。',
            'poweroff': '电脑将关闭，未保存的内容可能会丢失。',
        }
        if action not in detail or self.dialog_open:
            return
        self.dialog_open = True
        try:
            accepted = prompt_sheet.confirm(self, '确认' + title + '？', detail[action], title,
                                            risky=action in ('logout', 'reboot', 'poweroff'), glass=True)
        finally:
            self.dialog_open = False
        if accepted and self.isVisible() and not self.closing:
            if not self.data.get('session', {}).get('actions', {}).get(action):
                self.status.setText('此操作当前不可用，请刷新后重试。')
                return
            self.action('session', {'action': action})
    def open_system_notifications(self):
        from gi.repository import Gio,GLib
        def call():
            backend=self.backend_factory();return backend.session_call('org.ukui.Sidebar','/org/ukui/Sidebar','org.ukui.Sidebar','showSidebar',GLib.Variant('(s)',('notification',)))
        self.job(call,lambda result:self.hide() if result['ok'] else self.status.setText('系统通知暂未响应'))
    def launch_args(self,program,args):QtCore.QProcess.startDetached(program,args);self.hide()
