"""Compact settings tokens; no backend/config access and no DPR font multiplication."""
COLORS = {'window': '#F5F5F7', 'sidebar': '#ECEEF2', 'surface': '#FFFFFF',
          'text': '#1D1D1F', 'secondary': '#64676D', 'border': '#D7D9DF',
          'divider': '#E7E8EC', 'accent': '#007AFF', 'selected': '#DCEBFF',
          'selectedText': '#095DB5', 'hover': '#F0F3F8', 'pressed': '#E5EBF3',
          'disabledText': '#8C9098', 'error': '#B42318', 'warning': '#925A00', 'primary': '#0066D6'}
_LIGHT = dict(COLORS, saveMode='#355D78', comboBorder='#C4CDD8', primaryText='#FFFFFF',
              primaryHover='#005BC2', primaryPressed='#004DA5', disabledSurface='#F4F4F6',
              scrollbar='#BFC3CC', switchOff='#B8BDC7', switchThumb='#FFFFFF', sliderThumb='#FFFFFF',
              symbol='#30343B', running='#237764', guideText='#18567A', guideHover='#E4EFF4')
DARK_COLORS = {
    'window': '#141C25', 'sidebar': '#19232F', 'surface': '#1D2836', 'text': '#EEF3FA',
    'secondary': '#A9BACB', 'border': '#2E4054', 'divider': '#243344', 'accent': '#5CA9FF',
    'selected': '#223A52', 'selectedText': '#A0E7CE', 'hover': '#223041', 'pressed': '#2A3B50',
    'disabledText': '#8799AC', 'error': '#F28B82', 'warning': '#F6C177', 'primary': '#2D7FF9',
    'saveMode': '#7ED2C2', 'comboBorder': '#50687E', 'primaryText': '#06101E',
    'primaryHover': '#5396FF', 'primaryPressed': '#347EF1', 'disabledSurface': '#202D3B',
    'scrollbar': '#647B92', 'switchOff': '#657B92', 'switchThumb': '#141C25', 'sliderThumb': '#D7E6F5',
    'symbol': '#EEF3FA', 'running': '#7ED2C2', 'guideText': '#A0E7CE', 'guideHover': '#223A52',
}


def theme_colors(theme):
    return DARK_COLORS if theme == 'dark' else _LIGHT


def widget_colors(widget):
    # Custom painters also serve standalone widgets. Resolve at paint time so
    # newly reparented rows and already-visible delegates follow their window.
    return theme_colors(widget.window().property('settingsTheme')) if widget is not None else _LIGHT


SPACING = (4, 8, 12, 16, 20)
RADII = {'popup': 24, 'card': 16, 'item': 10, 'control': 8, 'pill': 999}
PREVIEW_BYTES = 2 * 1024 * 1024
PREVIEW_PIXELS = 1360 * 800


def px(size, scale=1):
    return max(1, round(size * scale))


def application_scale(font, explicit=None):
    # UKUI's 10pt general font is the nominal 14px design baseline. Font
    # enlargement adjusts the generated stylesheet itself, not just app.font.
    return max(.85, min(3., float(explicit) if explicit is not None else font.pointSizeF() / 10.))


def sidebar_width(width, metrics):
    preferred = 196 if width < 900 else 208
    required = metrics.horizontalAdvance('文件管理与扩展') + 80
    return min(max(preferred, required), max(184, width - 320))


def build_settings_style(scale=1, theme='light'):
    c = theme_colors(theme)
    return '''
QMainWindow{color:%(text)s;}
QWidget#body{background:transparent;}
QWidget{font-family:"Noto Sans CJK SC","Noto Sans",sans-serif;font-size:%(body)spx;color:%(text)s;}
QFrame#sidebar{background:%(sidebar)s;border:0;border-right:1px solid %(divider)s;border-bottom-left-radius:11px;}
QDialog{background:%(window)s;}
QWidget#pageCanvas,QScrollArea,QScrollArea>QWidget>QWidget{background:transparent;border:0;}
QLabel{background:transparent;}
QLabel#saveMode{color:%(saveMode)s;font-size:%(section)spx;font-weight:600;}
QLabel#title{font-size:%(title)spx;font-weight:600;}
QLabel#integratedBrand{font-size:%(body)spx;font-weight:600;}
QLabel#subtitle,QLabel[note="true"],QLabel[secondary="true"]{font-size:%(small)spx;color:%(secondary)s;}
QLabel[section="true"]{font-size:%(section)spx;font-weight:600;}
QLabel[warning="true"]{color:%(warning)s;}
QLabel[error="true"]{color:%(error)s;}
QFrame#appearancePeek{background:%(surface)s;border:1px solid %(border)s;border-radius:%(r_card)spx;}
QLabel#appearancePreviewTitle{font-weight:600;}
QLabel[running="true"]{color:%(running)s;}
QLabel[running="false"]{color:%(secondary)s;}
QFrame#windowMotionSurface{background:%(surface)s;border:0;border-radius:%(r_card)spx;}
QFrame[card="true"]{background:%(surface)s;border:1px solid %(border)s;border-radius:%(r_card)spx;}
QFrame#appearanceSurface[card="true"]{background:%(surface)s;border:0;border-radius:%(r_card)spx;}
QWidget[settingRow="true"]{background:transparent;border:0;}
QListWidget#navigation{background:transparent;border:0;padding:4px;}
QListWidget#navigation::item{border:0;border-radius:%(r_item)spx;}
QLineEdit,QComboBox,QPlainTextEdit,QListWidget{background:%(surface)s;border:1px solid %(border)s;border-radius:%(r_control)spx;padding:4px 8px;selection-background-color:%(selected)s;selection-color:%(selectedText)s;}
QLineEdit,QComboBox{min-height:%(control)spx;}
QLineEdit#search{background:%(surface)s;min-height:22px;padding:3px 8px;border-radius:%(r_control)spx;}
QLineEdit:focus,QComboBox:focus,QPlainTextEdit:focus,QListWidget:focus{border-radius:%(r_control)spx;border:2px solid %(accent)s;padding:3px 7px;}
QLineEdit#search:focus{border-radius:%(r_control)spx;border:2px solid %(accent)s;padding:2px 7px;}
QComboBox{padding-right:24px;}QComboBox::drop-down{border:0;width:22px;}
QListView#settingsComboList{background:%(surface)s;border:1px solid %(comboBorder)s;border-radius:%(r_control)spx;padding:3px;outline:0;selection-color:%(selectedText)s;}
QComboBox QAbstractItemView{background:%(surface)s;selection-background-color:%(selected)s;color:%(text)s;border:0;}
QPushButton,QToolButton{background:%(surface)s;color:%(text)s;border:1px solid %(border)s;border-radius:%(r_control)spx;min-height:%(button)spx;padding:4px 10px;}
QPushButton[quietAction="true"]{background:transparent;color:%(selectedText)s;border:0;min-height:22px;padding:2px 4px;}
QPushButton[quietAction="true"]:hover{background:%(hover)s;border:0;}
QPushButton[quietAction="true"]:focus{background:%(hover)s;border:1px solid %(accent)s;border-radius:%(r_control)spx;padding:1px 3px;}
QPushButton[quietAction="true"]:disabled{color:%(disabledText)s;background:transparent;border:0;}
QPushButton:hover,QToolButton:hover{background:%(hover)s;}
QPushButton:pressed,QToolButton:pressed{background:%(pressed)s;}
QPushButton:checked{background:%(selected)s;color:%(selectedText)s;border-color:%(accent)s;}
QPushButton[tabNav="true"]{background:%(surface)s;color:%(text)s;border:1px solid %(border)s;border-radius:%(r_control)spx;min-height:%(tabButton)spx;padding:4px 10px;}
QPushButton[tabNav="true"]:hover{background:%(hover)s;}
QPushButton[tabNav="true"]:checked{background:%(selected)s;color:%(selectedText)s;border:1px solid %(accent)s;font-weight:600;}
QPushButton[tabNav="true"]:focus{border-radius:%(r_control)spx;border:2px solid %(accent)s;padding:3px 9px;}
QPushButton:focus,QToolButton:focus{border-radius:%(r_control)spx;border:2px solid %(accent)s;padding:3px 9px;}
QPushButton[primary="true"]{background:%(primary)s;border-color:%(primary)s;color:%(primaryText)s;}
QPushButton[primary="true"]:focus{border:2px solid %(text)s;border-radius:%(r_control)spx;padding:3px 9px;}
QPushButton[primary="true"]:hover{background:%(primaryHover)s;}QPushButton[primary="true"]:pressed{background:%(primaryPressed)s;}
QPushButton[destructive="true"]{color:%(error)s;}
QPushButton:disabled,QToolButton:disabled,QLineEdit:disabled,QComboBox:disabled,QPlainTextEdit:disabled{color:%(disabledText)s;background:%(disabledSurface)s;border-color:%(divider)s;}
QRadioButton::indicator{width:12px;height:12px;border-radius:7px;border:1px solid %(scrollbar)s;background:%(surface)s;}
QRadioButton::indicator:checked{width:6px;height:6px;border-radius:7px;border:4px solid %(accent)s;background:%(surface)s;}
QRadioButton::indicator:disabled{border-color:%(disabledText)s;}
QRadioButton:disabled{color:%(disabledText)s;}
QToolButton[guideAction="true"]{color:%(guideText)s;background:transparent;border:0;padding:3px 7px;}
QToolButton[guideAction="true"]:hover{background:%(guideHover)s;}
QToolButton[guideAction="true"]:focus{background:%(guideHover)s;border:1px solid %(accent)s;border-radius:%(r_control)spx;padding:2px 6px;}
QToolButton[disclosure="true"]{border:0;background:transparent;text-align:left;padding:0;}
QToolButton[disclosure="true"]:focus{background:%(hover)s;border:1px solid %(accent)s;border-radius:%(r_control)spx;padding:0;}
QToolButton[windowControl="true"]{background:transparent;border:0;padding:0;min-height:30px;}
QToolButton[windowControl="true"]:hover{background:%(pressed)s;}
QToolButton[windowControl="true"]:focus{border:2px solid %(accent)s;padding:0;}
QSlider::groove:horizontal{height:4px;background:%(divider)s;border-radius:2px;}
QSlider::sub-page:horizontal{background:%(accent)s;border-radius:2px;}
QSlider::handle:horizontal{width:16px;margin:-6px 0;background:%(sliderThumb)s;border:1px solid %(border)s;border-radius:%(r_control)spx;}
QSlider::handle:horizontal:focus{border:2px solid %(accent)s;}
QSlider::sub-page:horizontal:disabled{background:%(scrollbar)s;}
QSlider::handle:horizontal:disabled{background:%(disabledText)s;}
QSlider:focus{border:0;outline:0;}
QScrollBar:horizontal{height:8px;background:transparent;margin:2px;}
QScrollBar::handle:horizontal{background:%(scrollbar)s;min-width:28px;border-radius:3px;}
QScrollBar::add-line:horizontal,QScrollBar::sub-line:horizontal{width:0;}
QScrollBar::add-page:horizontal,QScrollBar::sub-page:horizontal{background:transparent;}
QScrollBar:vertical{width:8px;background:transparent;margin:2px;}
QScrollBar::handle:vertical{background:%(scrollbar)s;min-height:28px;border-radius:3px;}
QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:transparent;}
QListWidget#searchHits{background:%(surface)s;border:1px solid %(border)s;padding:3px;outline:0;}
QListWidget#searchHits::item{padding:7px 4px;border-radius:6px;}
QListWidget#searchHits::item:selected{background:%(selected)s;color:%(selectedText)s;}
QListWidget::indicator{width:15px;height:15px;border:1px solid %(scrollbar)s;background:%(surface)s;border-radius:5px;}
QListWidget::indicator:checked{background:#1475d8;border-color:#1475d8;}
QListWidget::indicator:disabled{background:%(disabledSurface)s;border-color:%(border)s;}
QListWidget::item:!selected:hover{background:%(hover)s;}
QMenu{padding:5px;}
QMenu::item{padding:6px 18px;border-radius:6px;}
QMenu::item:disabled{color:%(disabledText)s;}
QMenu::separator{height:1px;background:%(divider)s;margin:4px 8px;}
QToolTip,QMenu,QMessageBox{background:%(surface)s;color:%(text)s;border:1px solid %(border)s;border-radius:%(r_control)spx;font-size:%(body)spx;}
QToolTip{padding:8px;}QMenu::item:selected{background:%(selected)s;color:%(selectedText)s;}
''' % dict(c, body=px(14, scale), title=px(20, scale), small=px(12, scale),
           section=px(13, scale), control=max(22, px(14, scale)+6), button=max(22, px(14, scale)+6),
           tabButton=max(20, px(14, scale)+4), r_popup=RADII['popup'], r_card=RADII['card'],
           r_item=RADII['item'], r_control=RADII['control'], r_pill=RADII['pill'])
