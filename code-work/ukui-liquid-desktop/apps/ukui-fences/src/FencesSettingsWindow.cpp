#include "OptionalDesktopSettings.h"
#include "LiquidDialog.h"
#include "FencesSettingsWindow.h"
#include "DesktopCanvas.h"
#include "DesktopSessionSettings.h"
#include "DesktopWidgets.h"
#include "SystemMonitor.h"
#include "CalendarDesklet.h"
#include "MusicDesklet.h"
#include "MprisPlayer.h"
#include "MusicClientsSettings.h"
#include "ActivityRecorder.h"
#include "FenceWidget.h"
#include "FenceIconPicker.h"
#include "GlassFinish.h"
#include "LiquidOpticsRenderer.h"
#include "LiquidMaterialPreparation.h"
#include "LiquidPopup.h"
#include "SettingsComboPopup.h"
#include "SettingsBridge.h"
#include <QDesktopServices>
#include <QUrl>
#include <QTimer>
#include <QTabWidget>
#include <QTabBar>
#include <QStyleFactory>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDialog>
#include <QColorDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QDir>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QProcess>
#include <QScrollArea>
#include <QScreen>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSizeGrip>
#include <QSpinBox>
#include <QSlider>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <memory>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#undef None
#undef Status

namespace {
struct Page { const char *id; const char *name; };
const Page pages[] = {{"appearance","液态外观"},{"wallpaper","壁纸与配色"},
    {"icons","图标与文字"},{"layout","分区与布局"},{"widgets","桌面小组件"},
    {"topbar","    顶部资源条"},{"monitor","    系统监视"},{"clock","    时钟与倒计时"},
    {"activity","    活动统计"},{"music","    音乐播放器"},{"calendar","    日历与待办"},
    {"sync","文件同步"},{"session","桌面与恢复"},{"help","帮助与维护"}};
QPushButton *button(QVBoxLayout *layout, const QString &text, const std::function<void()> &fn,
                    const QString &id = {}) {
    auto *b=new QPushButton(text,layout->parentWidget());b->setObjectName(id);
    b->setCursor(Qt::PointingHandCursor); b->setMinimumHeight(34);
    layout->addWidget(b); QObject::connect(b,&QPushButton::clicked,b,fn);return b;
}
QLabel *hint(QVBoxLayout *layout,const QString &text) {
    auto *label=new QLabel(text,layout->parentWidget());label->setWordWrap(true);
    label->setProperty("hint",true);layout->addWidget(label);return label;
}
QVBoxLayout *card(QVBoxLayout *layout, const QString &title) {
    auto *frame=new QFrame(layout->parentWidget());frame->setObjectName("settingsCard");
    auto *inner=new QVBoxLayout(frame);inner->setContentsMargins(16,14,16,14);inner->setSpacing(10);
    if(!title.isEmpty()){auto *l=new QLabel(title,frame);l->setObjectName("cardHeading");inner->addWidget(l);}
    layout->addWidget(frame);return inner;
}
}
FencesSettingsWindow::FencesSettingsWindow(DesktopCanvas *canvas)
    : QWidget(nullptr),m_canvas(canvas),m_optics(new LiquidOpticsRenderer) {
    setObjectName("fencesSettingsWindow");
    LiquidDialog::installMotion(this);setWindowTitle("Kylin-LQUI 设置");
    setWindowRole("fences-settings");
    const QIcon source(":/settings/ukui-fences-settings.svg");
    QIcon icon;
    for(int side:{16,24,32,48,64,128,256})icon.addPixmap(source.pixmap(side,side));
    setWindowIcon(icon);
    setWindowFlags(Qt::Window|Qt::FramelessWindowHint|Qt::WindowMinimizeButtonHint
        |Qt::WindowCloseButtonHint);setAttribute(Qt::WA_TranslucentBackground);
    QPalette colors=palette();
    colors.setColor(QPalette::Window,QColor("#1c3044"));colors.setColor(QPalette::Base,QColor("#172b40"));
    colors.setColor(QPalette::Text,QColor("#edf5ff"));colors.setColor(QPalette::WindowText,QColor("#edf5ff"));
    colors.setColor(QPalette::ButtonText,QColor("#edf5ff"));colors.setColor(QPalette::PlaceholderText,QColor("#9bb0c6"));
    m_content=new QWidget(this);m_content->setObjectName("fencesSettingsSurface");m_content->setPalette(colors);
    auto *outer=new QVBoxLayout(this);outer->setContentsMargins(0,0,0,0);outer->addWidget(m_content);
    setAttribute(Qt::WA_DeleteOnClose);setMinimumSize(740,480);
    auto *primary=QGuiApplication::primaryScreen();
    const QRect available=primary?primary->availableGeometry():QRect(0,0,1280,800);
    resize(QSize(1020,730).boundedTo(available.size()-QSize(32,32)));
    move(available.center()-rect().center());
    auto *root=new QVBoxLayout(m_content);root->setContentsMargins(20,16,20,10);root->setSpacing(14);
    auto *titlebar=new QWidget(this);titlebar->setObjectName("settingsTitlebar");titlebar->installEventFilter(this);
    auto *titleRow=new QHBoxLayout(titlebar);titleRow->setContentsMargins(0,0,0,0);
    auto *title=new QLabel("Fences 设置",titlebar);title->setObjectName("settingsHeading");title->installEventFilter(this);
    titleRow->addWidget(title,1);
    auto *minimize=new QPushButton("−",titlebar);minimize->setAccessibleName("最小化");minimize->setFixedSize(34,30);
    minimize->setObjectName("settingsMinimize");
    minimize->setProperty("liquidButtonGlyph","minimize");
    connect(minimize,&QPushButton::clicked,this,&QWidget::showMinimized);titleRow->addWidget(minimize);
    auto *closeButton=new QPushButton("×",titlebar);closeButton->setAccessibleName("关闭设置");closeButton->setFixedSize(34,30);
    closeButton->setObjectName("settingsClose");
    closeButton->setProperty("liquidButtonGlyph","close");
    connect(closeButton,&QPushButton::clicked,this,&QWidget::close);titleRow->addWidget(closeButton);root->addWidget(titlebar);
    auto *body=new QHBoxLayout;body->setSpacing(16);root->addLayout(body,1);
    m_navigation=new QListWidget(this);m_navigation->setObjectName("settingsNavigation");m_navigation->setFixedWidth(186);
    m_navigation->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    for(const auto &p:pages){auto *item=new QListWidgetItem(QString::fromUtf8(p.name),m_navigation);item->setData(Qt::UserRole,p.id);}
    body->addWidget(m_navigation);
    m_stack=new QStackedWidget(this);m_stack->setObjectName("settingsPages");body->addWidget(m_stack,1);
    auto *bottom=new QHBoxLayout;auto *foot=new QLabel("外观开关即时生效 · 表单修改后请点击应用",this);foot->setProperty("hint",true);
    bottom->addWidget(foot,1);bottom->addWidget(new QSizeGrip(this));root->addLayout(bottom);
    m_content->setStyleSheet(R"(
        QWidget { color:#edf5ff; font-size:14px; }
        QWidget[settingsSurface=true], QStackedWidget { background:transparent; }
        QLabel#settingsHeading { font-size:24px; font-weight:600; }
        QLabel#pageHeading { font-size:21px; font-weight:600; }
        QLabel#cardHeading { font-size:15px; font-weight:600; }
        QLabel[hint=true] { color:#c2d4e6; font-size:12px; }
        QScrollArea,QWidget#settingsPage,QWidget#settingsViewport,QScrollArea#settingsPageScroll { background:transparent; border:0; }
        QListWidget#settingsNavigation { background:rgba(14,25,39,125); border:1px solid rgba(220,240,255,35); border-radius:14px; padding:7px; outline:0; }
        QListWidget#settingsNavigation::item { padding:8px 7px; border-radius:8px; }
        QListWidget#settingsNavigation::item:selected { background:rgba(102,207,198,95); }
        QListWidget#settingsNavigation::item:hover { background:rgba(222,239,255,23); }
        QFrame#settingsCard { background:rgba(14,24,40,172); border:1px solid rgba(220,240,255,35); border-radius:13px; }
        QPushButton { background:rgba(218,238,255,22); border:1px solid rgba(225,245,255,50); border-radius:8px; padding:6px 10px; }
        QPushButton:hover { background:rgba(119,215,209,65); }
        QPushButton:pressed { background:rgba(90,190,185,95); }
        QPushButton:disabled { color:#758598; }
        QLineEdit,QSpinBox,QComboBox,QListWidget,QTextEdit,QPlainTextEdit,QTextBrowser { background:rgba(12,22,38,180); color:#edf5ff; border:1px solid rgba(225,245,255,42); border-radius:7px; padding:5px; selection-background-color:#367f86; }
        QComboBox QAbstractItemView { background:#243749; color:#edf5ff; }
        QComboBox { padding-right:26px; }
        QComboBox::drop-down { width:24px; border:0; background:transparent; }
        QCheckBox { spacing:8px; }
        QScrollBar:vertical {background:rgba(18,31,45,80);width:9px;margin:0;}
        QScrollBar::handle:vertical {background:rgba(182,215,233,100);border-radius:4px;min-height:28px;}
        QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical {height:0;}
        QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical {background:transparent;}
        QScrollBar:horizontal {background:rgba(18,31,45,80);height:9px;margin:0;}
        QScrollBar::handle:horizontal {background:rgba(182,215,233,100);border-radius:4px;min-width:28px;}
        QScrollBar::add-line:horizontal,QScrollBar::sub-line:horizontal {width:0;}
        QScrollBar::add-page:horizontal,QScrollBar::sub-page:horizontal {background:transparent;}
        QTabWidget::pane { border:0; background:transparent; }
        QTabBar::tab { padding:8px; color:#d4e9fa; background:rgba(20,35,50,170); }
        QTabBar::tab:selected { background:rgba(70,139,144,150); }
    )");
    auto *escape=new QShortcut(QKeySequence(Qt::Key_Escape),this);
    connect(escape,&QShortcut::activated,this,[this]{
        if(auto *popup=QApplication::activePopupWidget()){popup->close();return;}
        close();
    });

    connect(canvas,&DesktopCanvas::desktopVisibilityChanged,this,&FencesSettingsWindow::refreshStates);
    // Give the panel a distinct application identity as well as an explicit
    // multi-resolution window icon; do not change the desktop canvas identity.
    if(QGuiApplication::platformName()=="xcb")if(Display *display=XOpenDisplay(nullptr)) {
        const Window window=static_cast<Window>(winId());
        QByteArray identity("ukui-fences-settings");
        XClassHint hint{identity.data(),identity.data()};XSetClassHint(display,window,&hint);
        XChangeProperty(display,window,XInternAtom(display,"_KDE_NET_WM_DESKTOP_FILE",False),
                        XInternAtom(display,"UTF8_STRING",False),8,PropModeReplace,
                        reinterpret_cast<const unsigned char *>(identity.constData()),identity.size());
        XSync(display,False);XCloseDisplay(display);
    }
    connect(m_navigation,&QListWidget::currentRowChanged,this,[this](int row){
        if(row>=0)openPage(m_navigation->item(row)->data(Qt::UserRole).toString());
    });
}
FencesSettingsWindow::~FencesSettingsWindow() = default;
void FencesSettingsWindow::openPage(const QString &requested) {
    QString id=requested.isEmpty()?QSettings().value("settingsWindow/page","appearance").toString():requested;
    if(id.startsWith("fence:")) {
        bool found=false;for(int i=0;i<m_navigation->count();++i)found|=m_navigation->item(i)->data(Qt::UserRole).toString()==id;
        if(!found) {auto *f=m_canvas->fenceById(id.mid(6));if(f){auto *item=new QListWidgetItem("    "+f->title(),m_navigation);item->setData(Qt::UserRole,id);}}
    }
    int row=0;for(int i=0;i<m_navigation->count();++i)if(m_navigation->item(i)->data(Qt::UserRole).toString()==id){row=i;break;}
    id=m_navigation->item(row)->data(Qt::UserRole).toString();
    {QSignalBlocker block(m_navigation);m_navigation->setCurrentRow(row);}
    if (m_pages.value(id)) {
        bool dirty=false;
        for(auto *w:m_pages[id]->findChildren<QWidget *>())dirty|=w->property("settingsDirty").toBool();
        if(!dirty && m_stack->currentWidget()!=m_pages[id]) {
            auto *old=m_pages.take(id).data();m_stack->removeWidget(old);delete old;
        }
    }
    if(!m_pages.value(id)) {
        m_pages[id]=buildPage(id);m_stack->addWidget(m_pages[id]);
    }
    m_stack->setCurrentWidget(m_pages[id]);refreshStates();
    QSettings().setValue("settingsWindow/page",id);

}
void FencesSettingsWindow::refreshMaterial() {
    if(!m_material.isNull() || m_materialPreparing || !m_canvas || !isVisible())return;
    const qreal dpr=devicePixelRatioF();
    QImage wall=m_canvas->wallpaperBackdrop(QRect(mapToGlobal(QPoint()),size()),dpr);
    if(wall.isNull()){wall=QImage(size()*dpr,QImage::Format_RGB32);wall.setDevicePixelRatio(dpr);wall.fill(QColor("#293c50"));}
    if(!m_preparation)m_preparation=new LiquidMaterial::Preparation(this);
    m_materialPreparing=true;
    const QSize requestedSize=size();
    m_preparation->request(wall,[this,requestedSize](const LiquidMaterial::Prepared &material){
        m_materialPreparing=false;
        const auto &theme=LiquidPopup::theme();m_optics->setOptics(theme.refraction,theme.tint,theme.highlight,1.0);
        m_optics->setPreparedWallpaper(material);m_material=m_optics->renderPanel(QRect(QPoint(),requestedSize),22);
        setProperty("materialBuilds",++m_materialBuilds);setProperty("opticalGpu",m_optics->usedGpu());
        if (!m_material.isNull()) m_optics.reset(); // Frozen for this window lifetime, including drag/resize/wallpaper changes.
        update();
    });
}
void FencesSettingsWindow::showEvent(QShowEvent *e) {
    QWidget::showEvent(e);
    if(m_material.isNull())QTimer::singleShot(0,this,&FencesSettingsWindow::refreshMaterial);
}
void FencesSettingsWindow::paintEvent(QPaintEvent *) {
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.setRenderHint(QPainter::SmoothPixmapTransform);
    if(m_material.isNull()){p.setPen(Qt::NoPen);p.setBrush(QColor(28,43,59,240));p.drawRoundedRect(QRectF(rect()),22,22);}
    else p.drawImage(QRectF(rect()),m_material,QRectF(m_material.rect()));
}
bool FencesSettingsWindow::hasDrafts() const {
    for(auto *w:findChildren<QWidget *>())if(w->property("settingsDirty").toBool())return true;
    return false;
}
void FencesSettingsWindow::closeEvent(QCloseEvent *e) {
    if(hasDrafts()) {
        LiquidDialog::Dialog confirmation(this);confirmation.setObjectName("settingsDiscardDialog");
        confirmation.setWindowTitle("尚有未应用的修改");

        auto *layout=new QVBoxLayout(&confirmation);
        auto *label=new QLabel("关闭并放弃未应用的修改？",&confirmation);layout->addWidget(label);
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Discard|QDialogButtonBox::Cancel,&confirmation);
        layout->addWidget(buttons);
        buttons->button(QDialogButtonBox::Discard)->setText("放弃修改");
        buttons->button(QDialogButtonBox::Cancel)->setText("继续编辑");
        buttons->button(QDialogButtonBox::Discard)->setAutoDefault(false);
        buttons->button(QDialogButtonBox::Cancel)->setDefault(true);
        buttons->button(QDialogButtonBox::Cancel)->setFocus();
        connect(buttons->button(QDialogButtonBox::Discard),&QPushButton::clicked,&confirmation,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&confirmation,&QDialog::reject);
        if(confirmation.exec()!=QDialog::Accepted){e->ignore();return;}
    }
    e->accept();
}
void FencesSettingsWindow::changeEvent(QEvent *e) {
    QWidget::changeEvent(e);
    if(e->type()==QEvent::ActivationChange && isActiveWindow())refreshStates();
}
bool FencesSettingsWindow::eventFilter(QObject *o,QEvent *e) {
    if(e->type()==QEvent::MouseButtonPress){auto *m=static_cast<QMouseEvent *>(e);if(m->button()==Qt::LeftButton){m_dragging=true;m_dragOffset=m->globalPos()-pos();return true;}}
    if(e->type()==QEvent::MouseMove && m_dragging){auto *m=static_cast<QMouseEvent *>(e);move(m->globalPos()-m_dragOffset);return true;}
    if(e->type()==QEvent::MouseButtonRelease)m_dragging=false;
    return QWidget::eventFilter(o,e);
}
void FencesSettingsWindow::attachForm(QVBoxLayout *layout,QWidget *form) {
    layout->addWidget(form);form->setProperty("settingsForm",true);
    form->setPalette(m_content->palette());
    // QTabWidget sets autoFillBackground on ordinary page widgets in the UKUI
    // style. Clearing only scroll viewports leaves a white tab-sized rectangle.
    for(auto *tabs:form->findChildren<QTabWidget *>()){
        // UKUI's DefaultSlideAnimator creates opaque snapshot pages even when
        // the real pages are transparent. Use a local non-animated tab style.
        auto *tabStyle=QStyleFactory::create("Fusion");tabStyle->setParent(form);
        tabs->setStyle(tabStyle);tabs->tabBar()->setStyle(tabStyle);
        for(auto *stack:tabs->findChildren<QStackedWidget *>())stack->setStyle(tabStyle);
        for(int i=0;i<tabs->count();++i){
            auto *page=tabs->widget(i);page->setAutoFillBackground(false);
            page->setProperty("settingsSurface",true);
        }
    }
    for(auto *area:form->findChildren<QScrollArea *>()){
        area->viewport()->setObjectName("settingsViewport");area->viewport()->setAutoFillBackground(false);
        if(area->widget())area->widget()->setAutoFillBackground(false);
    }
    for(auto *box:form->findChildren<QDialogButtonBox *>()){
        if(auto *apply=box->button(QDialogButtonBox::Apply)){apply->setText("应用");apply->setIcon(QIcon());}
        if(auto *restore=box->button(QDialogButtonBox::RestoreDefaults)){restore->setText("恢复默认");restore->setIcon(QIcon());}
    }
    if(form->property("settingsManagesDraft").toBool())return;
    auto dirty=[form]{form->setProperty("settingsDirty",true);};
    for(auto *c:form->findChildren<QCheckBox *>())connect(c,&QCheckBox::toggled,form,dirty);
    for(auto *c:form->findChildren<QComboBox *>())connect(c,QOverload<int>::of(&QComboBox::currentIndexChanged),form,dirty);
    for(auto *c:form->findChildren<QSpinBox *>())connect(c,QOverload<int>::of(&QSpinBox::valueChanged),form,dirty);
    for(auto *c:form->findChildren<QSlider *>())connect(c,&QSlider::valueChanged,form,dirty);
    for(auto *c:form->findChildren<QLineEdit *>())connect(c,&QLineEdit::textEdited,form,dirty);
    for(auto *c:form->findChildren<QListWidget *>()){
        connect(c,&QListWidget::itemChanged,form,dirty);
        connect(c->model(),&QAbstractItemModel::rowsInserted,form,dirty);
        connect(c->model(),&QAbstractItemModel::rowsRemoved,form,dirty);
    }
    for(auto *b:form->findChildren<QPushButton *>())if(!qobject_cast<QDialogButtonBox *>(b->parentWidget()) && !b->property("settingsImmediate").toBool())
        connect(b,&QPushButton::clicked,form,dirty);
}
void FencesSettingsWindow::refreshStates() {
    if(!m_canvas)return;
    if(auto *toggle=findChild<QPushButton *>("desktopVisibilityButton"))
        toggle->setText(m_canvas->fencesDesktopVisible()?"切换到系统桌面":"切换回 Fences 桌面");
    if(auto *edit=findChild<QPushButton *>("layoutEditButton"))edit->setText(m_canvas->globalEditMode()?"退出布局编辑":"进入布局编辑");
    for(auto *check:findChildren<QCheckBox *>()){
        const QString id=check->property("visibilityKey").toString();
        const QString startup=check->property("startupKey").toString();
        QSignalBlocker block(check);
        if(!id.isEmpty()) {
            bool on=id=="monitor"?m_canvas->systemMonitorVisible():
                id=="clock"?m_canvas->clockWidgetVisible():id=="activity"?m_canvas->activityWidgetVisible():
                id=="music"?m_canvas->musicWidgetVisible():m_canvas->calendarWidgetVisible();check->setChecked(on);
        } else if(!startup.isEmpty()) {
            const bool on=startup=="monitor"?SystemMonitor::autoStartEnabled():LiquidDesklet::autoStartEnabled(startup);
            check->setChecked(on);check->setText(on?"随 Fences 启动：已开启":"随 Fences 启动：未开启");
        } else if(check->objectName()=="fenceLiquidGlass")check->setChecked(m_canvas->fenceLiquidGlassEnabled());
        else if(check->objectName()=="reduceMotion")check->setChecked(m_canvas->reduceMotion());
        else if(check->objectName()=="wallpaperMagnet")check->setChecked(m_canvas->wallpaperMagnetEnabled());
        else if(check->objectName()=="fenceLocked") {
            if(auto *f=m_canvas->fenceById(check->property("fenceId").toString()))check->setChecked(f->locked());
        }
    }
}
QWidget *FencesSettingsWindow::buildPage(const QString &id) {
    auto *scroll=new QScrollArea(this);scroll->setObjectName("settingsScroll");scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);scroll->viewport()->setObjectName("settingsViewport");
    scroll->viewport()->setAutoFillBackground(false);
    auto *page=new QWidget;page->setObjectName("settingsPage");page->setAutoFillBackground(false);scroll->setWidget(page);
    auto *layout=new QVBoxLayout(page);layout->setContentsMargins(4,4,8,4);layout->setSpacing(12);
    QString name;for(const auto &p:pages)if(id==p.id)name=QString::fromUtf8(p.name).trimmed();
    auto *heading=new QLabel(name,page);heading->setObjectName("pageHeading");layout->addWidget(heading);
    if(id.startsWith("fence:")) {
        if(auto *f=m_canvas->fenceById(id.mid(6))) {
            heading->setText(f->title());
            QPointer<FenceWidget> fence=f;
            auto *c=card(layout,"分区外观");
            auto *titleEdit=new QLineEdit(f->title(),page);titleEdit->setObjectName("fenceTitleEdit");c->addWidget(titleEdit);
            connect(f,&FenceWidget::titleChanged,page,[this,id,heading,titleEdit](const QString &title){
                heading->setText(title);titleEdit->setText(title);
                for(int i=0;i<m_navigation->count();++i)if(m_navigation->item(i)->data(Qt::UserRole).toString()==id)
                    m_navigation->item(i)->setText("    "+title);
            });
            button(c,"修改分区名称",[fence,titleEdit]{if(fence && !titleEdit->text().trimmed().isEmpty())fence->setTitle(titleEdit->text().trimmed());});
            button(c,"分区颜色…",[this,fence]{if(!fence)return;QColor selected=LiquidDialog::getColor(fence->fenceColor(),this,"分区颜色",QColorDialog::ShowAlphaChannel);if(fence && selected.isValid()){fence->setFenceColor(selected);emit fence->geometryChanged();}});
            auto *alpha=new QSpinBox(page);alpha->setRange(0,100);alpha->setSuffix("%  不透明度");alpha->setValue(qRound(f->fenceColor().alphaF()*100));c->addWidget(alpha);
            connect(alpha,QOverload<int>::of(&QSpinBox::valueChanged),page,[fence](int n){if(fence){QColor color=fence->fenceColor();color.setAlphaF(n/100.);fence->setFenceColor(color);emit fence->geometryChanged();}});
            alpha->setObjectName("fenceOpacity");
            connect(f,&FenceWidget::fenceColorChanged,alpha,[alpha](const QColor &color){
                QSignalBlocker block(alpha);alpha->setValue(qRound(color.alphaF()*100));
            });
            if (!f->hasEmbeddedWidget()) {
                auto *view = new QComboBox(page);
                view->setObjectName("fenceViewMode");
                view->setAccessibleName("分区视图");
                view->addItems({"网格视图", "纵向列表", "横向分栏"});
                view->setCurrentIndex(static_cast<int>(f->viewMode()));
                c->addWidget(view);
                connect(view,QOverload<int>::of(&QComboBox::currentIndexChanged),page,[fence](int i) {
                    if (fence) fence->setViewMode(static_cast<FenceWidget::ViewMode>(i));
                });
                connect(f,&FenceWidget::viewModeChanged,view,[f,view] {
                    const QSignalBlocker block(view);view->setCurrentIndex(static_cast<int>(f->viewMode()));
                });
                auto *key = new QComboBox(page);
                key->setObjectName("fenceSortBy");key->setAccessibleName("排列依据");
                key->addItems({"手动排列","按名称","按类型","按修改时间"});c->addWidget(key);
                auto *direction = new QComboBox(page);
                direction->setObjectName("fenceSortOrder");direction->setAccessibleName("排序方向");
                direction->addItems({"升序","降序"});c->addWidget(direction);
                auto *folders = new QCheckBox("文件夹在前",page);
                folders->setObjectName("fenceFoldersFirst");c->addWidget(folders);
                const auto sync = [f,key,direction,folders] {
                    const QSignalBlocker a(key), b(direction), c(folders);
                    key->setCurrentIndex(static_cast<int>(f->sortMode()));
                    direction->setCurrentIndex(f->sortOrder() == Qt::DescendingOrder ? 1 : 0);
                    direction->setEnabled(f->sortMode() != FenceWidget::SortMode::Manual);
                    folders->setChecked(f->foldersFirst());
                };
                sync();connect(f,&FenceWidget::sortOptionsChanged,page,sync);
                connect(key,QOverload<int>::of(&QComboBox::currentIndexChanged),page,[fence](int i) {
                    if (fence) fence->setSortMode(static_cast<FenceWidget::SortMode>(i));
                });
                connect(direction,QOverload<int>::of(&QComboBox::currentIndexChanged),page,[fence](int i) {
                    if (fence) fence->setSortOptions(fence->sortMode(),i?Qt::DescendingOrder:Qt::AscendingOrder,fence->foldersFirst());
                });
                connect(folders,&QCheckBox::toggled,page,[fence](bool on) {
                    if (fence) fence->setSortOptions(fence->sortMode(),fence->sortOrder(),on);
                });
            }
            auto *locked=new QCheckBox("锁定分区位置和内容",page);
            locked->setObjectName("fenceLocked");locked->setChecked(f->locked());c->addWidget(locked);
            locked->setProperty("fenceId",f->fenceId());
            connect(locked,&QCheckBox::toggled,page,[fence](bool on){if(fence){fence->setLocked(on);emit fence->geometryChanged();}});
            c=card(layout,"分区标题图标");
            auto *iconPreview=new QLabel(page);iconPreview->setObjectName("fenceTitleIconPreview");c->addWidget(iconPreview);
            auto *iconStatus=new QLabel(page);iconStatus->setObjectName("fenceTitleIconStatus");iconStatus->setWordWrap(true);iconStatus->setTextFormat(Qt::PlainText);c->addWidget(iconStatus);
            button(c,"系统与默认图标…",[this,fence]{
                if(!fence)return;
                const auto choice=FenceIconPicker::choose(this,fence->titleIconThemeName(),fence->titleIconPath());
                if(!fence || !choice.accepted)return;
                if(!choice.themeName.isEmpty())fence->setTitleIconThemeName(choice.themeName);
                else fence->setTitleIconPath(choice.path);
            },"fenceChooseLibraryIcon");
            button(c,"从图片文件选择…",[this,fence]{if(!fence)return;QString file=LiquidDialog::getOpenImageName(this,"选择分区图标",QString(),"图片 (*.png *.jpg *.jpeg *.svg *.ico);;所有文件 (*)");if(fence && !file.isEmpty())fence->setTitleIconPath(file);},"fenceChooseFileIcon");
            auto *clearIcon=button(c,"清除分区图标…",[this,fence]{if(fence)fence->confirmClearTitleIcon(this);},"fenceClearTitleIcon");
            const auto refreshIcon=[fence,iconPreview,iconStatus,clearIcon]{
                if(!fence)return;
                const auto name=fence->titleIconThemeName();
                const auto path=fence->titleIconPath();
                QIcon icon;
                if(!name.isEmpty()) {
                    icon=QIcon::fromTheme(name,QIcon(":/fence-icons/orbit.svg"));
                    iconStatus->setText("系统图标："+name+"（随系统图标主题变化）");
                } else if(!path.isEmpty()) {
                    icon=QIcon(path);
                    const auto label=FenceIconPicker::defaultIconLabel(path);
                    iconStatus->setText(!label.isEmpty()?"内置默认："+label:"图片文件："+QFileInfo(path).fileName());
                } else iconStatus->setText("未设置标题图标（显示圆点）");
                iconPreview->setPixmap(icon.pixmap(32,32));
                clearIcon->setEnabled(fence->hasTitleIcon());
            };
            connect(f,&FenceWidget::titleIconChanged,page,refreshIcon);refreshIcon();
            auto *resetAppearance=button(c,"恢复颜色、材质与标题图标默认值",[this,fence,refreshIcon]{
                if(!fence||!m_canvas)return;
                fence->setFenceColor(m_canvas->m_defaultFenceColor);
                fence->setLiquidGlassEnabled(m_canvas->effectiveFenceLiquidGlass());
                fence->setTitleIconThemeName(QString());
                const auto defaults=FenceIconPicker::defaultIconPaths();
                const int index=m_canvas->m_fences.indexOf(fence);
                fence->setTitleIconPath(defaults.isEmpty()?QString():defaults.at(qMax(0,index)%defaults.size()));
                refreshIcon();emit fence->geometryChanged();
            },"fenceAppearanceResetDefaults");
            resetAppearance->setToolTip("恢复当前桌面主题的分区颜色、玻璃开关和此分区默认标题图标；名称、锁定状态、文件内容、位置及用户图标文件都保留。字体可用下方各自的恢复按钮重置。");
            hint(c,"系统图标库可搜索当前主题及其继承图标；内置默认图标无需安装额外主题。");
            attachForm(card(layout,"内部图标字体"),f->createFontSettingsPage(page));
            attachForm(card(layout,"分区标题字体"),f->createTitleFontSettingsPage(page));
            connect(f,&QObject::destroyed,scroll,[scroll]{scroll->deleteLater();});
        } else hint(layout,"此分区已移除。");
    } else if(id=="appearance") {
        auto *c=card(layout,"分区液态玻璃");
        c->parentWidget()->setProperty("settingsUiGroup","glass");
        auto *glass=new QCheckBox("启用分区液态玻璃",page);glass->setObjectName("fenceLiquidGlass");
        glass->setChecked(m_canvas->fenceLiquidGlassEnabled());glass->setProperty("settingsImmediate",true);c->addWidget(glass);
        connect(glass,&QCheckBox::toggled,m_canvas,&DesktopCanvas::setFenceLiquidGlassEnabled);
        hint(c,"分区采用壁纸折射与边缘高光。此开关只控制分区，小组件保留各自皮肤。");
        c->itemAt(c->count()-1)->widget()->setObjectName("fenceGlassHelp");
        auto *scrim=new QComboBox(page);scrim->setObjectName("glassScrim");scrim->setAccessibleName("玻璃通透档位");
        scrim->addItems({"易读","均衡","通透","轻透"});scrim->setCurrentIndex(m_canvas->glassScrim());
        scrim->setProperty("settingsImmediate",true);c->addWidget(scrim);
        connect(scrim,QOverload<int>::of(&QComboBox::currentIndexChanged),m_canvas,&DesktopCanvas::setGlassScrim);
        hint(c,"从易读到轻透，壁纸细节逐渐增加。亮处自动压暗，方便阅读文件名。");
        c->itemAt(c->count()-1)->widget()->setObjectName("glassScrimHelp");
        auto *motion=new QCheckBox("减少动态效果",page);motion->setObjectName("reduceMotion");
        motion->setChecked(m_canvas->reduceMotion());motion->setProperty("settingsImmediate",true);c->addWidget(motion);
        connect(motion,&QCheckBox::toggled,m_canvas,&DesktopCanvas::setReduceMotion);
        hint(c,"关闭弹出、折叠和排序动画，状态立即切换。");
        c->itemAt(c->count()-1)->widget()->setObjectName("reduceMotionHelp");
        button(c,"刷新壁纸与液态材质",[this]{m_canvas->refreshAll();},"refreshMaterialButton");
        auto *resetAppearance=button(c,"恢复液态外观默认值",[this,glass,scrim,motion]{
            m_canvas->setFenceLiquidGlassEnabled(false);
            m_canvas->setGlassScrim(int(GlassFinish::Scrim::Balanced));
            m_canvas->setReduceMotion(false);
            {const QSignalBlocker block(glass);glass->setChecked(false);}
            {const QSignalBlocker block(scrim);scrim->setCurrentIndex(int(GlassFinish::Scrim::Balanced));}
            {const QSignalBlocker block(motion);motion->setChecked(false);}
        },"fencesAppearanceResetDefaults");
        resetAppearance->setToolTip("恢复分区玻璃关闭、均衡通透度和标准动态效果；不修改壁纸、分区或小组件内容。");
    } else if(id=="wallpaper") {
        auto *wallpaperCard=card(layout,"Fences 壁纸");wallpaperCard->parentWidget()->setProperty("settingsUiGroup","wallpaper");
        attachForm(wallpaperCard,m_canvas->createWallpaperSettingsPage(page));
        button(wallpaperCard,"打开系统壁纸设置",[this]{m_canvas->openSystemWallpaper();},"openSystemWallpaper");
    } else if(id=="icons") {
        attachForm(card(layout,"图标底座"),m_canvas->createIconSettingsPage(page));
        auto *fontCard=card(layout,"桌面字体");
        auto fontForm=std::make_shared<QPointer<QWidget>>(m_canvas->createFontSettingsPage(page));attachForm(fontCard,fontForm->data());
        auto *resetFont=button(fontCard,"恢复桌面字体默认值",[this,page,fontCard,fontForm]{
            m_canvas->m_fontFamily.clear();m_canvas->m_fontSize=11;m_canvas->m_fontBold=false;
            m_canvas->m_fontItalic=false;m_canvas->m_fontColor=Qt::white;
            m_canvas->applyFontToAll();m_canvas->saveLayout();
            const int index=fontCard->indexOf(fontForm->data());
            QTimer::singleShot(0,page,[this,page,fontCard,fontForm,index]{
                if(!m_canvas||fontForm->isNull())return;
                auto *previous=fontForm->data();
                fontCard->removeWidget(previous);previous->hide();previous->deleteLater();
                auto *replacement=m_canvas->createFontSettingsPage(page);SettingsComboPopup::install(replacement,m_canvas);attachForm(fontCard,replacement);
                fontCard->removeWidget(replacement);fontCard->insertWidget(qMax(1,index),replacement);
                *fontForm=replacement;
            });
        },"desktopFontResetDefaults");
        resetFont->setToolTip("系统默认字体、11 px、常规字重、白色文字；应用到没有单独字体覆盖的桌面和分区图标，不移动图标或分区。");
    } else if(id=="sync") {
        attachForm(card(layout,"新文件收纳"),m_canvas->createSyncSettingsPage(page));
    } else if(id=="layout") {
        auto *c=card(layout,"编辑与磁吸");
        button(c,"切换布局编辑状态",[this]{m_canvas->setGlobalEditMode(!m_canvas->globalEditMode());refreshStates();},"layoutEditButton");
        auto *magnet=new QCheckBox("壁纸磁性画线",page);magnet->setObjectName("wallpaperMagnet");c->addWidget(magnet);
        connect(magnet,&QCheckBox::toggled,m_canvas,&DesktopCanvas::setWallpaperMagnetEnabled);
        hint(c,"壁纸磁性画线沿明暗边界调整分区轮廓；组件之间的矩形边缘磁吸在布局编辑时自动工作。");
        auto *gridCard=card(layout,"桌面网格");
        auto gridForm=std::make_shared<QPointer<QWidget>>(m_canvas->createGridSettingsPage(page));attachForm(gridCard,gridForm->data());
        auto *resetGrid=button(gridCard,"恢复桌面网格与图标尺寸默认值",[this,page,gridCard,gridForm]{
            m_canvas->applyIconScale(1.0);m_canvas->applyDesktopGrid(18,11,1.0);
            const int index=gridCard->indexOf(gridForm->data());
            QTimer::singleShot(0,page,[this,page,gridCard,gridForm,index]{
                if(!m_canvas||gridForm->isNull())return;
                auto *previous=gridForm->data();
                gridCard->removeWidget(previous);previous->hide();previous->deleteLater();
                auto *replacement=m_canvas->createGridSettingsPage(page);SettingsComboPopup::install(replacement,m_canvas);attachForm(gridCard,replacement);
                gridCard->removeWidget(replacement);gridCard->insertWidget(qMax(1,index),replacement);
                *gridForm=replacement;
            });
        },"desktopGridResetDefaults");
        resetGrid->setToolTip("恢复推荐网格 18×11 和 100% 图标尺寸。保留所有分区、文件、位置和排列方式。");
        c=card(layout,"分区");
        for(auto *f:m_canvas->m_fences){QPointer<FenceWidget> fence=f;auto *locked=new QCheckBox(f->title()+" · 锁定",page);locked->setChecked(f->locked());c->addWidget(locked);
            connect(locked,&QCheckBox::toggled,page,[fence](bool on){if(fence){fence->setLocked(on);emit fence->geometryChanged();}});
            button(c,f->title()+" · 分区设置",[this,fence]{if(fence)m_canvas->showSettingsPage("fence:"+fence->fenceId());});}
        c=card(layout,"布局备份");button(c,"导出布局…",[this]{m_canvas->exportLayout();});button(c,"导入布局…",[this]{m_canvas->importLayout();});
        button(c,"重置布局…",[this]{m_canvas->resetLayoutSettings();});
    } else if(id=="widgets") {
        hint(layout,"当前显示与随 Fences 启动分别设置。打开专项设置不会自动启动隐藏组件。");
        for(const QString key:{"monitor","clock","activity","music","calendar"}) {
            QString title;for(const auto &p:pages)if(key==p.id)title=QString::fromUtf8(p.name).trimmed();
            auto *c=card(layout,title);auto *visible=new QCheckBox("当前显示",page);visible->setProperty("visibilityKey",key);c->addWidget(visible);
            connect(visible,&QCheckBox::toggled,page,[this,key](bool on){
                if(key=="monitor")m_canvas->setSystemMonitorVisible(on);
                else if(key=="clock")m_canvas->setClockWidgetVisible(on);else if(key=="activity")m_canvas->setActivityWidgetVisible(on);
                else if(key=="music")m_canvas->setMusicWidgetVisible(on);
                else m_canvas->setCalendarWidgetVisible(on);
            });
            auto *startup=new QCheckBox(page);startup->setProperty("startupKey",key);c->addWidget(startup);
            connect(startup,&QCheckBox::toggled,page,[this,key](bool on){
                if(key=="monitor" && m_canvas->m_monitor)m_canvas->m_monitor->setAutoStart(on);
                else if(key=="monitor"){QSettings s;s.setValue("systemMonitor/autoStart",on);s.sync();}
                else LiquidDesklet::setAutoStart(key,on);refreshStates();
            });
            button(c,"专项设置",[this,key]{m_canvas->showSettingsPage(key);});
        }
    } else if(id=="monitor") {
        auto *c=card(layout,"专项配置");QWidget *editor=nullptr;
        if(id=="monitor" && m_canvas->m_monitor)editor=m_canvas->m_monitor->createSettingsPage(page);
        if(editor) {
            editor->setStyleSheet(QString());
            attachForm(c,editor);
            QPointer<SystemMonitor> monitor=m_canvas->m_monitor;
            auto *resetVisual=button(c,"恢复小组件视觉默认值",[monitor,editor]{if(monitor)monitor->resetVisualDefaults(editor);},"monitorVisualResetDefaults");
            resetVisual->setToolTip("恢复样式、卡片尺寸、标题、字体、透明度和光感；保留采样、排序、框架显示、自启动与位置。");
            // A component may be removed via the desktop shortcut while its
            // form is open. Remove that page together with its model.
            connect(editor,&QObject::destroyed,scroll,[scroll]{scroll->deleteLater();});
        } else {
            hint(c,"组件当前未启用。启用后可在此配置；仅查看此页不会启动采样或索引。");
            button(c,"启用组件并配置",[this,id,scroll]{m_canvas->setSystemMonitorVisible(true);m_pages.remove(id);scroll->deleteLater();openPage(id);});
        }
    } else if(id=="calendar") {
        auto *c=card(layout,"待办与节假日");
        auto *collapsed=new QCheckBox("折叠待办列表",page);collapsed->setChecked(QSettings().value("desklets/calendar/agendaCollapsed",true).toBool());c->addWidget(collapsed);
        connect(collapsed,&QCheckBox::toggled,page,[this](bool on){if(m_canvas->m_calendarWidget)m_canvas->m_calendarWidget->setAgendaCollapsed(on,true);else QSettings().setValue("desklets/calendar/agendaCollapsed",on);});
        hint(c,"点击日历下方的「！」可管理系统待办。完成状态保存在桌面；农历和已发布的节假日可手动同步。");
        auto *b=button(c,"同步最新农历和节假日",[this]{if(m_canvas->m_calendarWidget)m_canvas->m_calendarWidget->syncCalendarData();});b->setEnabled(m_canvas->calendarWidgetVisible());
    } else if(id=="activity") {
        auto *c=card(layout,"应用时长记录");auto *recording=new QCheckBox("记录前台应用时间",page);c->addWidget(recording);
        c->parentWidget()->setProperty("settingsUiGroup","recording");
        recording->setObjectName("activityRecordingEnabled");
        auto *recorder=m_canvas->findChild<ActivityRecorder *>();recording->setChecked(recorder?recorder->isRecording():QSettings().value("desklets/activity/recording",true).toBool());
        connect(recording,&QCheckBox::toggled,page,[this](bool on){if(auto *r=m_canvas->findChild<ActivityRecorder *>())r->setRecording(on);else QSettings().setValue("desklets/activity/recording",on);});
        hint(c,"只统计前台应用停留时间，锁屏、暂停及没有前台窗口时不累计应用时间。");
        c->itemAt(c->count()-1)->widget()->setObjectName("activityRecordingHelp");
        c=card(layout,"前五应用 · 资源指标");
        c->parentWidget()->setProperty("settingsUiGroup","metrics");
        auto *metrics=new QCheckBox("记录 CPU、内存与采样峰值",page);metrics->setObjectName("activityMetricsEnabled");metrics->setChecked(recorder?recorder->metricsEnabled():QSettings().value("desklets/activity/metricsEnabled",true).toBool());c->addWidget(metrics);
        auto *row=new QWidget(page);auto *rowLayout=new QHBoxLayout(row);rowLayout->setContentsMargins(0,0,0,0);auto *intervalLabel=new QLabel("采样间隔",row);rowLayout->addWidget(intervalLabel);
        auto *interval=new QSlider(Qt::Horizontal,row);interval->setObjectName("activityMetricsInterval");interval->setRange(5,60);interval->setSingleStep(5);interval->setValue(recorder?recorder->metricsIntervalSeconds():QSettings().value("desklets/activity/metricsInterval",10).toInt());rowLayout->addWidget(interval,1);
        auto *seconds=new QLabel(QString::number(interval->value())+" 秒",row);seconds->setMinimumWidth(48);rowLayout->addWidget(seconds);c->addWidget(row);
        interval->setAccessibleName("采样间隔");interval->setProperty("settingsSuffix"," 秒");intervalLabel->setBuddy(interval);
        intervalLabel->setProperty("settingsUiRole","label");intervalLabel->setProperty("settingsUiFor","activityMetricsInterval");seconds->setProperty("sliderValue",true);
        auto *retention=new QComboBox(page);retention->setObjectName("activityLogRetention");for(int days:{1,3,7,14,30})retention->addItem(QString("详细日志保留 %1 天").arg(days),days);
        retention->setAccessibleName("详细日志保留");for(int i=0;i<retention->count();++i)retention->setItemText(i,QString("%1 天").arg(retention->itemData(i).toInt()));
        retention->setCurrentIndex(qMax(0,retention->findData(recorder?recorder->logRetentionDays():QSettings().value("desklets/activity/logRetentionDays",7).toInt())));c->addWidget(retention);
        auto applyMetrics=[=]{const int days=retention->currentData().toInt();if(auto *r=m_canvas->findChild<ActivityRecorder *>())r->configureMetrics(metrics->isChecked(),interval->value(),days);else {QSettings s;s.setValue("desklets/activity/metricsEnabled",metrics->isChecked());s.setValue("desklets/activity/metricsInterval",interval->value());s.setValue("desklets/activity/logRetentionDays",days);s.sync();}interval->setEnabled(metrics->isChecked());};
        interval->setEnabled(metrics->isChecked());
        connect(metrics,&QCheckBox::toggled,page,[=]{applyMetrics();});connect(retention,QOverload<int>::of(&QComboBox::currentIndexChanged),page,[=]{applyMetrics();});
        connect(interval,&QSlider::valueChanged,page,[=](int value){seconds->setText(QString::number(value)+" 秒");if(!interval->isSliderDown())applyMetrics();});connect(interval,&QSlider::sliderReleased,page,applyMetrics);
        auto *resetSampling=button(c,"恢复采样默认值",[=]{
            if(recorder)recorder->setRecording(true);
            else {QSettings settings;settings.setValue("desklets/activity/recording",true);settings.sync();}
            {const QSignalBlocker block(recording);recording->setChecked(true);}
            {const QSignalBlocker block(metrics);metrics->setChecked(true);}
            {const QSignalBlocker block(interval);interval->setValue(10);}
            if(recorder)recorder->configureMetrics(true,10,retention->currentData().toInt());
            else {QSettings settings;settings.setValue("desklets/activity/metricsEnabled",true);settings.setValue("desklets/activity/metricsInterval",10);settings.sync();}
            seconds->setText("10 秒");interval->setEnabled(true);
        },"activitySamplingResetDefaults");
        resetSampling->setToolTip("恢复应用记录和资源采样开启、10 秒间隔；保留现有历史和详细日志保留期限。");
        hint(c,"采样设置即时保存。统计今日前五应用可关联的窗口进程及子进程；CPU 按单核 100% 计，RSS 共享页可能重复。暂停记录或锁屏时停止采样。");
        c->itemAt(c->count()-1)->widget()->setObjectName("activityMetricsDetails");
        hint(c,"日汇总保留 60 天；详细日志按上方天数滚动清理，约每分钟批量写入。旧记录的使用时长保留，资源指标从启用后开始累计。");
        c->itemAt(c->count()-1)->widget()->setObjectName("activityStorageDetails");
        button(c,recorder?"查看历史、指标与导出":"启用活动统计并查看记录",[this]{auto *r=m_canvas->findChild<ActivityRecorder *>();if(!r){m_canvas->setActivityWidgetVisible(true);r=m_canvas->findChild<ActivityRecorder *>();}if(r)r->showDetails(this);},"activityHistoryDetails");
    } else if(id=="music") {
        auto *c=card(layout,"音乐客户端与自动接入");
        auto *editor=new MusicClientsSettings(page);
        connect(editor,&MusicClientsSettings::configurationApplied,page,[this]{
            if(auto *music=m_canvas->findChild<MusicDesklet *>())music->player()->reloadConfiguration();
        });
        attachForm(c,editor);

    } else if(id=="clock" || id=="topbar") {
        const bool clock=id=="clock";
        auto *c=card(layout,QString());
        c->parentWidget()->setProperty("settingsUiGroup","options");
        attachForm(c,clock?clockStyleSettings(m_canvas,page):resourceBarSettings(m_canvas,page));
        scroll->setProperty("settingsUiVersion",1);
        scroll->setProperty("settingsUiGroups",QVariantList{QVariantMap{{"key","options"},{"title",""},{"order",1},{"columns",1}}});
        scroll->setProperty("settingsCommit",clock?"clockStyleApply":"resourceBarApply");
        scroll->setProperty("lquiDiscardOnLeave",true);
    } else if(id=="session") {
        card(layout,"桌面与恢复")->addWidget(createDesktopSessionSettings(m_canvas,page));
    } else if(id=="help") {
        scroll->setProperty("settingsUiVersion",1);
        QVariantList groups;
        const auto section = [&](const QString &key,const QString &title) {
            groups.append(QVariantMap{{"key",key},{"title",title},{"order",groups.size()*10},{"columns",1}});
            auto *box=card(layout,title);
            box->parentWidget()->setProperty("settingsUiGroup",key);
            return box;
        };
        const auto topic = [](QVBoxLayout *box,const QString &key,const QString &title,
                              const QString &summary,const QString &steps) {
            auto *heading=new QLabel(title,box->parentWidget());
            heading->setObjectName("cardHeading");heading->setProperty("settingsUiRole","heading");
            box->addWidget(heading);
            auto *body=hint(box,steps);
            body->setObjectName(key);body->setAccessibleName(title);body->setToolTip(summary);
            body->setProperty("settingsUiLabel",title);
            body->setProperty("settingsUiRow",key);body->setProperty("settingsUiRole","detail");
            body->setProperty("settingsUiComponent","guide-topic");
        };
        const auto link = [](QVBoxLayout *box,const QString &key,const QString &title,const QString &target) {
            auto *b=button(box,title,[target] {
                if(target.startsWith("https://")) QDesktopServices::openUrl(QUrl(target));
                else LquiSettings::open(target);
            });
            b->setProperty("settingsUiRow",key);b->setProperty("settingsUiRole","action");
        };
        auto *desktop=section("guideDesktop","桌面与小组件");
        topic(desktop,"guideFiles","整理分区里的文件","新建、排序与横向浏览",
              "建分区　右键桌面空白处，选「新建 → 普通分区」，再把文件拖进来。单击分区标题可折叠。\n"
              "排顺序　右键分区标题，在「排序」选名称、类型或修改时间，再选升序或降序。勾选「文件夹在前」会分组排列。\n"
              "看长列表　选「视图 → 横向分栏」，拖底部滚动条即可左右翻看。");
        link(desktop,"guideFiles","打开分区与布局","fences:layout");
        topic(desktop,"guideLayout","移动分区与备份布局","调整位置、大小，保存一份布局",
              "移动或缩放　右键桌面开启「编辑分区布局」，拖标题移动、拖边缘缩放，完成后退出编辑。\n"
              "备份与恢复　在「分区与布局」导出布局文件。恢复前先导出当前布局，再导入需要的版本。");
        link(desktop,"guideLayout","打开布局备份","fences:layout");
        topic(desktop,"guideWidgets","使用桌面小组件","显示、自启动与日常操作",
              "选择组件　系统监视、时钟、活动统计、音乐和日历都在「桌面小组件」。当前显示和随 Fences 启动可以分别设置。\n"
              "看资源与用时　系统监视查看本机 CPU、内存和进程；活动统计查看应用用时，按需启用资源采样或导出历史。\n"
              "日常使用　在时钟面板设置倒计时；在日历里处理待办、同步节假日；在音乐页选择要接入的播放器。");
        link(desktop,"guideWidgets","选择桌面小组件","fences:widgets");
        topic(desktop,"guideLooks","调整壁纸与图标","壁纸、分区配色和文字",
              "换壁纸　在「壁纸与配色」选择图片或视频，查看预览后点「应用」。选择「跟随系统」可恢复系统壁纸。\n"
              "调外观　在「图标与文字」调整图标底座、字体和字号。只想修改一个分区，可在它的右键菜单打开「分区设置」。");
        link(desktop,"guideLooks","打开壁纸与配色","fences:wallpaper");
        link(desktop,"guideLooks","打开图标与文字","fences:icons");
        auto *apps=section("guideApps","任务栏与应用");
        topic(apps,"guideLauncher","任务栏与开始菜单","固定常用应用，调整 Dock",
              "固定应用　右键桌面或开始菜单中的应用，选「固定到任务栏」。重复固定同一应用只保留一个入口。\n"
              "调整入口　在「Dock 与托盘」设长度与排列；在「开始菜单」换开始按钮样式或字体。");
        link(apps,"guideLauncher","调整 Dock","panel:layout");
        link(apps,"guideLauncher","设置开始菜单","launcher:general");
        topic(apps,"guideAi","AI 小站与本地检索","聊天、截图与查找自己的资料",
              "打开小站　点任务栏 AI 入口打开聊天，截图或拖入文件可以作为消息附件。\n"
              "调整窗口　在「任务栏 AI 助手」调整宽度、高度与字号，拖动时可看外观预览；后台、命令、工作目录和权限按「应用」保存。\n"
              "查本地资料　在「AI 空间」选择索引目录，再打开检索。");
        link(apps,"guideAi","设置 AI 小站","ai:general");
        link(apps,"guideAi","设置 AI 空间","space:general");
        topic(apps,"guideTools","输入法与文件管理","候选窗、右键菜单与终端",
              "输入法　在「输入法」调整候选词排版、字体和颜色，查看示例后应用。\n"
              "文件管理　在「文件管理与扩展」调整右键菜单、嵌入终端和插件。");
        link(apps,"guideTools","设置输入法","input:general");
        link(apps,"guideTools","设置文件管理","peony:general");
        auto *more=section("guideMore","参考与维护");
        topic(more,"guideKeys","常用快捷键","文件操作速查",
              "Ctrl+A　全选　　 Ctrl+C / X / V　复制、剪切、粘贴\n"
              "F2　重命名　　 Enter　打开　　 Delete　移到回收站\n"
              "Ctrl+滚轮　缩放桌面图标");
        topic(more,"guideAbout","关于与开源许可","版本、项目文档与第三方来源",
              QString("Fences 核心 %1 · Qt 5 / UKUI X11\n"
                      "部分玻璃效果适配自 NextKde，着色器来源为 NextKde-kylinos。时钟、活动与日历参考 NextKde DeskCenter 设计，以 Qt 5 实现。\n"
                      "项目采用 GPL-3.0-or-later，第三方文件保留各自署名与许可。").arg(qApp->applicationVersion()));
        link(more,"guideAbout","项目与使用指南","https://github.com/xikario/Kylin-LQUI");
        link(more,"guideAbout","NextKde 上游","https://github.com/SuceV587/NextKde");
        link(more,"guideAbout","第三方来源与许可","https://github.com/xikario/Kylin-LQUI/blob/main/code-work/ukui-liquid-desktop/THIRD_PARTY_NOTICES.md");
        topic(more,"guideSession","切换或退出桌面","当前会话的运行操作",
              "切换桌面可临时查看系统桌面；退出 Fences 会关闭桌面分区与小组件。需要测试桌面接管或恢复原生桌面时，请打开「桌面与恢复」。");
        link(more,"guideSession","打开桌面与恢复","fences:session");
        auto *toggle=button(more,"切换到系统桌面",[this]{
            if(m_canvas->fencesDesktopVisible())m_canvas->hideFences();else m_canvas->showAndActivate();
            refreshStates();
        },"desktopVisibilityButton");
        toggle->setProperty("settingsUiRow","guideSession");
        auto *quit=button(more,"退出 Fences",[this]{m_canvas->quitApp();},"quitFencesButton");
        quit->setProperty("settingsUiRow","guideSession");
        scroll->setProperty("settingsUiGroups",groups);
    }
    // Only explicitly migrated forms opt in. Other modules/pages retain the
    // legacy Bridge traversal and labels until individually migrated.
    if(id=="appearance"||id=="wallpaper"||id=="monitor"||id=="activity"){
        scroll->setProperty("settingsUiVersion",1);
        QVariantList groups;
        const auto group=[&](QString key,QString title,int order){groups.append(QVariantMap{{"key",key},{"title",title},{"order",order},{"columns",1}});};
        const auto mark=[&](QString name,QString key,int order,QString role="control",QString owner=QString()){
            if(auto *w=page->findChild<QWidget*>(name)){
                w->setProperty("settingsUiGroup",key);w->setProperty("settingsUiOrder",order);w->setProperty("settingsUiRole",role);
                if(!owner.isEmpty())w->setProperty("settingsUiFor",owner);
            }
        };
        if(id=="appearance"){
            group("glass","分区液态玻璃",10);group("motion","动态效果",20);group("actions","",30);
            mark("fenceLiquidGlass","glass",10);mark("fenceGlassHelp","glass",11,"help","fenceLiquidGlass");
            mark("glassScrim","glass",20);mark("glassScrimHelp","glass",21,"help","glassScrim");
            mark("reduceMotion","motion",10);mark("reduceMotionHelp","motion",11,"help","reduceMotion");
            mark("refreshMaterialButton","actions",10,"action");mark("fencesAppearanceResetDefaults","actions",20,"action");
        }else if(id=="monitor"){
            group("appearance","外观",10); group("font","字体与字号",20); group("sampling","进程与采样",30);
            group("options","显示选项",40); group("details","",50);
            mark("monitorTitle","appearance",20);
            mark("monitorOpacity","appearance",30);mark("monitorCardGlow","appearance",40);
            mark("monitorFont","font",10);mark("monitorFontSize","font",20);
            mark("monitorSampleInterval","sampling",10);mark("monitorSortBy","sampling",20);
            mark("monitorCompact","options",10);mark("monitorFramework","options",20);
            mark("monitorMetricsHelp","details",10,"detail");mark("monitorVisualResetDefaults","details",20,"action");
            mark("monitorApply","details",30,"action");
            for(auto &g:groups) {auto m=g.toMap();if(m["key"]=="font"||m["key"]=="sampling"){m["columns"]=2;g=m;}}
        }else if(id=="activity"){
            group("recording","应用记录",10);group("metrics","资源采样",20);group("actions","",30);
            mark("activityRecordingEnabled","recording",10);mark("activityRecordingHelp","recording",11,"help","activityRecordingEnabled");
            mark("activityMetricsEnabled","metrics",10);mark("activityMetricsInterval","metrics",20);mark("activityLogRetention","metrics",30);
            for(const QString &name:{"activityMetricsDetails","activityStorageDetails"}){
                mark(name,"metrics",40,"detail");auto *w=page->findChild<QWidget*>(name);w->setProperty("settingsUiRow","metricsDetails");w->setProperty("settingsUiCollapsible",true);w->setProperty("settingsUiLabel","统计口径与存储说明");
            }
            mark("activityHistoryDetails","actions",10,"action");mark("activitySamplingResetDefaults","actions",20,"action");
        }else{
            group("wallpaper","",10);group("display","",20);group("theme","",30);group("apply","",40);
            mark("wallpaperKind","wallpaper",10);mark("wallpaperPreview","wallpaper",20,"preview");
            mark("wallpaperImagePath","wallpaper",30,"detail");mark("wallpaperChooseImage","wallpaper",40,"action");mark("wallpaperClearImage","wallpaper",41,"action");
            mark("wallpaperImageStatus","wallpaper",31,"status");
            mark("videoWallpaperPath","wallpaper",50);mark("videoWallpaperStart","wallpaper",60,"action");
            mark("wallpaperImageMode","display",10);mark("videoWallpaperExperimentalNotice","apply",10,"warning");
            mark("wallpaperScopeNotice","apply",20,"help");mark("wallpaperCopyDetails","apply",21,"detail");
            if(auto *w=page->findChild<QWidget*>("wallpaperCopyDetails"))w->setProperty("settingsUiCollapsible",true);
            mark("wallpaperApply","apply",30,"action");if(auto *w=page->findChild<QWidget*>("wallpaperApply"))w->setProperty("settingsUiEmphasis","primary");
            int themeOrder=10;for(const QString &name:{"themePreset","wallpaperThemeButton","themeApplyExternal","openSystemWallpaper"}){mark(name,"theme",themeOrder,name=="themePreset"?"control":"action");themeOrder+=10;}
        }
        if ((id=="monitor" && page->findChild<QPushButton*>("monitorApply")) || id=="wallpaper") {
            scroll->setProperty("settingsCommit",id=="wallpaper"?"wallpaperApply":"monitorApply");
            scroll->setProperty("lquiDiscardOnLeave",true);
        }
        scroll->setProperty("settingsUiGroups",groups);
        for(auto *label:page->findChildren<QLabel*>("cardHeading"))label->setProperty("settingsUiRole","heading");
    }
    SettingsComboPopup::install(page,m_canvas);
    layout->addStretch();return scroll;
}

QWidget *FencesSettingsWindow::bridgePage(const QString &id) {openPage(id);return m_pages.value(id);}
QJsonArray FencesSettingsWindow::bridgeCatalog() const {
    QJsonArray result;
    for(int i=0;i<m_navigation->count();++i){auto *item=m_navigation->item(i);const QString id=item->data(Qt::UserRole).toString();if(!id.isEmpty()&&!id.startsWith("fence:")){
        QJsonObject page{{"id",id},{"title",item->text().trimmed()},{"group","桌面"}};
        if(QStringList{"topbar","monitor","clock","activity","music","calendar","sync"}.contains(id))page["parent"]="widgets";
        result.append(page);
    }}
    for(auto *fence:m_canvas->m_fences)if(fence)result.append(QJsonObject{{"id","fence:"+fence->fenceId()},{"title",fence->title()},{"group","分区"},{"parent","layout"}});
    return result;
}
