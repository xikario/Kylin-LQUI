#include "Drawer.h"
#include "FolderCli.h"
#include "StationIcons.h"
#include "PetEntry.h"
#include <QDBusConnection>
#include "DockPopupMotion.h"
#include "EffectsPolicy.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
#include "PopupStyle.h"
#include "LiquidPopup.h"
#include "StationDrop.h"
#include "UiColors.h"
#include "ChatView.h"
#include "Composer.h"
#include "RegionCapture.h"
#include "CaptureEditor.h"
#include "DropActions.h"
#include <QMimeDatabase>
#include "NextKdeGlassView.h"
#include "LiquidMaterial.h"
#include "LiquidOpticsRenderer.h"
#include <QApplication>
#include <QClipboard>
#include <QScreen>
#include <QWindow>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QCloseEvent>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFile>
#include <QSaveFile>
#include <QFileInfo>
#include <QDir>
#include <QSettings>
#include <QImageReader>
#include <QStandardPaths>
#include <QMenu>
#include <QtMath>
#include <QDateTime>
#include <QDialog>
#include <QDBusConnectionInterface>
#include <QDBusServiceWatcher>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QJsonArray>
#include <QSignalBlocker>
#include <QStyleOptionButton>
#include "ResidentStartup.h"

namespace {
class CompactHeaderButton final:public QPushButton {
public:
    using QPushButton::QPushButton;
    QSize minimumSizeHint()const override{auto size=QPushButton::minimumSizeHint();size.setWidth(40);return size;}
protected:
    void paintEvent(QPaintEvent *)override{
        QStyleOptionButton option;initStyleOption(&option);option.text=fontMetrics().elidedText(text(),Qt::ElideRight,qMax(0,width()-16));
        QPainter painter(this);style()->drawControl(QStyle::CE_PushButton,&option,&painter,this);
    }
};
class ElidedLabel final:public QLabel {
public:
    explicit ElidedLabel(QWidget *parent):QLabel(parent){setMinimumWidth(0);setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);}
protected:
    void paintEvent(QPaintEvent *)override {
        QPainter painter(this);painter.setPen(palette().color(QPalette::WindowText));
        painter.drawText(contentsRect(),Qt::AlignLeft|Qt::AlignVCenter,fontMetrics().elidedText(text(),Qt::ElideRight,contentsRect().width()));
    }
};
constexpr int kCrossfadeMs=180;
constexpr int kEdgeWidth=36,kEdgeHeight=36;
constexpr int kDismissStepTokens=32000;
QString configRoot(){return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);}
QScreen *currentScreen(const QWidget *w){return w->windowHandle()&&w->windowHandle()->screen()?w->windowHandle()->screen():QGuiApplication::primaryScreen();}
QPushButton *toolButton(const QString &tip,QWidget *parent) {
    auto *b=new QPushButton(parent);b->setToolTip(tip);b->setFixedSize(32,32);
    b->setCursor(Qt::PointingHandCursor);b->setFocusPolicy(Qt::TabFocus);return b;
}
QString wallpaperPath() {
    QFile f(configRoot()+"/kyfences/layout.json");
    if(f.open(QIODevice::ReadOnly)) {
        const auto path=QJsonDocument::fromJson(f.readAll()).object().value("wallpaperPath").toString();
        if(QFileInfo(path).isFile())return path;
    }
    return {};
}
QString kilo(qint64 tokens){return tokens<=0?QStringLiteral("—"):QString::number(qMax<qint64>(1,qRound64(tokens/1000.)))+"K";}
}
static QImage wallpaperTile(const QString &path,const QRect &area,const QRect &screen,qreal dpr) {
    const QSize pixels(qRound(area.width()*dpr),qRound(area.height()*dpr));
    QImage result(pixels,QImage::Format_ARGB32_Premultiplied);result.fill(QColor("#17392f"));
    QImageReader reader(path);reader.setDecideFormatFromContent(true);reader.setAutoTransform(true);const QSize source=reader.size();
    if(!source.isEmpty()) {
        const qreal factor=qMax(screen.width()*dpr/source.width(),screen.height()*dpr/source.height());
        const QSize scaled(qCeil(source.width()*factor),qCeil(source.height()*factor));
        const QPoint offset((scaled.width()-qRound(screen.width()*dpr))/2,(scaled.height()-qRound(screen.height()*dpr))/2);
        const QRect clip(QPoint(qRound((area.x()-screen.x())*dpr),qRound((area.y()-screen.y())*dpr))+offset,pixels);
        reader.setScaledSize(scaled);reader.setScaledClipRect(clip);
        const auto tile=reader.read();if(!tile.isNull()){QPainter p(&result);p.drawImage(result.rect(),tile);}
    }
    result.setDevicePixelRatio(dpr);return result;
}
QImage drawerWallpaper(const QRect &area,const QRect &screen,qreal dpr){return wallpaperTile(wallpaperPath(),area,screen,dpr);}

// The small handle at the screen edge. It shows a pulsing dot while Codex is
// replying in the background and a steady one for an unread reply.
class Edge:public QWidget {
public:
    explicit Edge(Drawer *drawer):QWidget(nullptr,Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint),owner(drawer) {
        setObjectName("cliEdge");setWindowTitle("AI小站");setWindowIcon(qApp->windowIcon());
        setAttribute(Qt::WA_TranslucentBackground);setAttribute(Qt::WA_ShowWithoutActivating);
        setCursor(Qt::PointingHandCursor);setToolTip("AI小站 · 右键设置");
        pulse.setParent(this);pulse.setObjectName("edgeBusyPulse");pulse.setInterval(520);QObject::connect(&pulse,&QTimer::timeout,this,[this]{dim=!dim;update();});
    }
    void refresh(){if(isVisible()&&owner->backend->busy()){if(!pulse.isActive())pulse.start();}else{pulse.stop();dim=false;}update();}
protected:
    void showEvent(QShowEvent *event)override{QWidget::showEvent(event);refresh();}
    void hideEvent(QHideEvent *event)override{pulse.stop();dim=false;QWidget::hideEvent(event);}
    void mousePressEvent(QMouseEvent *e)override {
        if(e->button()==Qt::LeftButton)owner->Toggle();
        if(e->button()==Qt::RightButton) {
            auto *menu=new QMenu(this);menu->setAttribute(Qt::WA_DeleteOnClose);
            menu->addAction("打开对话",owner,&Drawer::Show);menu->addAction("设置…",owner,&Drawer::Preferences);
            menu->addSeparator();menu->addAction("退出",owner,&Drawer::Quit);menu->popup(e->globalPos());
        }
    }
    void paintEvent(QPaintEvent *)override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        windowIcon().paint(&p,rect());
        const int cx=width()/2,cy=height()/2;
        if(owner->backend->busy()||owner->unread) {
            p.setPen(Qt::NoPen);p.setBrush(QColor(150,240,196,owner->backend->busy()&&dim?90:240));
            p.drawEllipse(QPointF(cx,cy+13),3,3);
        }
    }
private: Drawer *owner;QTimer pulse;bool dim=false;
};

Drawer::Drawer(Settings config,QString conversationFolder):QWidget(nullptr,Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint),
    settings(std::move(config)),history(std::move(conversationFolder)) {
    Q_INIT_RESOURCE(resources);
    qApp->setWindowIcon(stationIcon(QStringLiteral("app")));
    LiquidPopup::install(*qApp);
    setObjectName("liquidCliDrawer");setWindowTitle("AI小站");setWindowIcon(qApp->windowIcon());
    setAttribute(Qt::WA_TranslucentBackground);setAttribute(Qt::WA_ShowWithoutActivating);
    setFont(QFont("Noto Sans CJK SC",10));
    quickReply=settings.backend=="codex"&&settings.defaultReplyMode=="quick";
    history.useBackend(settings.backend,quickReply);history.load();backend=createAgentClient(effectiveSettings(),this);backend->setThreadId(history.threadId);
    buildInterface();connectClient();
    folderCliRetry.setSingleShot(true);
    connect(&folderCliRetry,&QTimer::timeout,this,&Drawer::syncFolderCli);
    syncFolderCli();
    loadDraft();input->setBackendName(settings.cliName);
    view->setTextPoint(settings.fontSize);view->reset(history.messages());
    QFont inputFont=input->editor()->font();inputFont.setPointSize(settings.fontSize);input->editor()->setFont(inputFont);updateContext();
    hideTimer.setSingleShot(true);connect(&hideTimer,&QTimer::timeout,this,[this]{
        if(pinned||capturing||(preferences&&preferences->isVisible())||QApplication::activePopupWidget()||QApplication::activeModalWidget())return;
        if(geometry().contains(QCursor::pos()))return;
        if(engaged&&isActiveWindow())return;
        Hide();
    });
    connect(&motion,&QVariantAnimation::valueChanged,this,[this](const QVariant &v){setProgress(v.toReal());});
    connect(&motion,&QVariantAnimation::finished,this,[this]{
        if(!opened){QWidget::hide();setWindowOpacity(1);fadeAnimation.stop();previousMaterial={};fade=1;}
        else setProgress(1);
    });
    edge=new Edge(this);positionEdge();
    auto *panelWatcher=new QDBusServiceWatcher("org.ukui.AiStationPanel",QDBusConnection::sessionBus(),QDBusServiceWatcher::WatchForOwnerChange,this);
    connect(panelWatcher,&QDBusServiceWatcher::serviceOwnerChanged,this,[this](const QString &,const QString &,const QString &owner){
        panelHosted=!owner.isEmpty();syncPanelEntry();
    });
    auto *interface=QDBusConnection::sessionBus().interface();
    panelHosted=interface&&interface->isServiceRegistered("org.ukui.AiStationPanel").value();
    syncPanelEntry();
    for(auto *screen:QGuiApplication::screens())
        connect(screen,&QScreen::availableGeometryChanged,this,[this]{positionEdge();if(opened){motion.stop();positionDrawer();setProgress(1);rebuildGlass();}});
    connect(qApp,&QGuiApplication::screenAdded,this,[this]{positionEdge();});
    connect(qApp,&QGuiApplication::screenRemoved,this,[this]{positionEdge();if(opened){motion.stop();positionDrawer();setProgress(1);rebuildGlass();}});
    // Crossfade from the instant stand-in to the rendered glass.
    connect(&fadeAnimation,&QVariantAnimation::valueChanged,this,[this](const QVariant &v){fade=v.toReal();update();});
    connect(&fadeAnimation,&QVariantAnimation::finished,this,[this]{fade=1;previousMaterial=QImage();update();});
    qApp->installEventFilter(this);
    LquiEffects::onChanged(this, [this]{
        if (isVisible() && !lastCapture.isNull()) {
            rebuildGlass();
        } else {
            const bool targetLight = LquiEffects::lightGlass();
            refreshColors(targetLight ? 1 : 0);
            if (materialLightSurface != targetLight || LquiEffects::tone() == LquiEffects::Tone::Auto) {
                ++openSerial;
                fadeAnimation.stop(); fade = 1;
                material = QImage(); previousMaterial = QImage();
                lastSignature.clear();
                materialSize = QSize();
            }
        }
        update();
    });
}
Drawer::~Drawer(){quitting=true;delete preferences.data();backend->disconnect(this);backend->stop();persist();delete edge;}

void Drawer::buildInterface() {
    auto *outer=new QVBoxLayout(this);outer->setContentsMargins(18,14,16,14);outer->setSpacing(8);
    outer->setSizeConstraint(QLayout::SetNoConstraint);
    auto *header=new QHBoxLayout;header->setSpacing(4);
    auto *title=new QLabel("AI小站",this);title->setObjectName("drawerTitle");
    statusLabel=new ElidedLabel(this);statusLabel->setObjectName("cliStatus");
    petPortrait=new QLabel(this);petPortrait->setObjectName("petPortrait");petPortrait->setFixedSize(46,46);
    petPortrait->setAlignment(Qt::AlignCenter);petPortrait->hide();header->addWidget(petPortrait);
    identityLayout=new QBoxLayout(QBoxLayout::LeftToRight);identityLayout->setSpacing(6);
    identityLayout->addWidget(title);identityLayout->addWidget(statusLabel,1);header->addLayout(identityLayout,1);
    newConversationButton=new QPushButton("+",this);newConversationButton->setObjectName("newConversation");newConversationButton->setFixedSize(30,30);
    newConversationButton->setAccessibleName("新对话");newConversationButton->setToolTip("新对话 · 保留旧记录，输入框草稿可继续使用");newConversationButton->setCursor(Qt::PointingHandCursor);
    header->addWidget(newConversationButton);connect(newConversationButton,&QPushButton::clicked,this,[this]{startNewConversation();});
    contextButton=new CompactHeaderButton(this);contextButton->setObjectName("contextButton");contextButton->setCursor(Qt::PointingHandCursor);
    contextButton->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    contextButton->setToolTip("当前上下文用量 · 点击压缩");header->addWidget(contextButton);
    connect(contextButton,&QPushButton::clicked,this,[this]{
        QMenu menu(this);auto *now=menu.addAction("压缩上下文",[this]{backend->setThreadId(history.threadId);backend->compact();showCompactNotice();});
        now->setEnabled(!history.messages().isEmpty()&&!backend->compacting()&&backend->supportsCompaction());
        menu.exec(contextButton->mapToGlobal(QPoint(0,contextButton->height())));
    });
    pin=toolButton("固定展开",this);pin->setObjectName("pinDrawer");pin->setCheckable(true);
    auto *gear=toolButton("设置",this);gear->setObjectName("preferences");
    auto *collapse=toolButton("收起（Esc）",this);collapse->setObjectName("collapseDrawer");
    petTools=new QPushButton(this);petTools->setObjectName("petTools");
    petTools->setToolTip("对话工具");petTools->setAccessibleName("对话工具");petTools->setFixedSize(32,32);
    petTools->setCursor(Qt::PointingHandCursor);petTools->hide();
    connect(petTools,&QPushButton::clicked,this,[this]{
        QMenu menu(this);
        auto *keep=menu.addAction("固定对话");keep->setCheckable(true);keep->setChecked(pin->isChecked());
        connect(keep,&QAction::triggered,pin,&QPushButton::setChecked);
        auto *context=menu.addAction(contextButton->text()+" · 压缩");context->setEnabled(contextButton->isEnabled());
        connect(context,&QAction::triggered,contextButton,&QPushButton::click);
        menu.addAction("助手设置…",this,&Drawer::Preferences);
        menu.exec(petTools->mapToGlobal(QPoint(0,petTools->height())));
    });
    header->addWidget(pin);header->addWidget(gear);header->addWidget(petTools);header->addWidget(collapse);outer->addLayout(header);
    connect(pin,&QPushButton::toggled,this,[this](bool on){pinned=on;if(on)hideTimer.stop();else scheduleHide();});
    connect(gear,&QPushButton::clicked,this,&Drawer::Preferences);connect(collapse,&QPushButton::clicked,this,&Drawer::Hide);
    folderCliLabel=new QLabel(this);
    folderCliLabel->setObjectName("folderCliLink");
    folderCliLabel->setTextFormat(Qt::PlainText);
    outer->addWidget(folderCliLabel);
    replyModeRow=new QWidget(this);
    auto *modeLayout=new QHBoxLayout(replyModeRow);modeLayout->setContentsMargins(0,0,0,0);
    replyModeLabel=new ElidedLabel(replyModeRow);replyModeLabel->setObjectName("replyModeLabel");
    quickReplyButton=new QPushButton("快问快答",replyModeRow);quickReplyButton->setObjectName("quickReplyMode");
    quickReplyButton->setCheckable(true);quickReplyButton->setCursor(Qt::PointingHandCursor);
    quickReplyButton->setToolTip("快问快答使用独立对话和模型配置；普通思考使用原模型设置。两种模式及启动默认值可在设置中选择。");
    modeLayout->addWidget(replyModeLabel,1);modeLayout->addWidget(quickReplyButton);outer->addWidget(replyModeRow);
    connect(quickReplyButton,&QPushButton::clicked,this,[this](bool checked){setQuickReply(checked);});
    updateReplyMode();
    view=new ChatView(this);outer->addWidget(view,1);
    notices=new QVBoxLayout;notices->setSpacing(6);outer->addLayout(notices);
    input=new Composer(this);outer->addWidget(input);
    connect(input,&Composer::submit,this,&Drawer::submit);
    connect(input,&Composer::stopRequested,this,[this]{backend->interrupt();});
    connect(input,&Composer::captureRequested,this,&Drawer::beginCapture);
    connect(input,&Composer::imagePasted,this,&Drawer::attachImage);
    connect(input,&Composer::imageFileDropped,this,[this](const QString &path){QImageReader r(path);r.setAutoTransform(true);attachImage(r.read());});
    setStatus(history.messages().isEmpty()?QStringLiteral("随时开始"):QStringLiteral("对话已保留"));refreshColors();
}

void Drawer::connectClient() {
    connect(backend,&AgentClient::status,this,&Drawer::setStatus);
    connect(backend,&AgentClient::threadReady,this,[this](const QString &id,bool resumed){
        if(!resumed&&!history.threadId.isEmpty()&&history.threadId!=id) {
            ChatMessage note{"note","之前的模型上下文无法恢复，已从新上下文继续；聊天记录仍保留在这里。",{},{},0};
            history.append(note);view->append(note);
        }
        history.threadId=id;persist();
    });
    connect(backend,&AgentClient::answer,this,[this](const QString &text){
        notifyPdf();
        if(answerIndex<0) {
            ChatMessage m{"assistant",text,{},{},0};answerIndex=history.append(m);view->append(history.messages().at(answerIndex));
        } else {
            auto m=history.messages().at(answerIndex);m.text=text;history.replace(answerIndex,m);view->updateLast(m);
        }
    });
    connect(backend,&AgentClient::turnFinished,this,[this](const QString &state,const QString &error,const QString &summary){
        QStringList meta;if(state=="interrupted")meta<<"已停止";if(state=="failed")meta<<"未完成";if(!summary.isEmpty())meta<<summary;
        if(answerIndex>=0) {
            auto m=history.messages().at(answerIndex);m.meta=meta.join(QStringLiteral(" · "));history.replace(answerIndex,m);view->updateLast(m);
        }
        if (answerIndex < 0 && !summary.isEmpty()) {
            history.append(ChatMessage{"note",summary,{},{},0});
            view->append(history.messages().last());
        }
        if(!error.isEmpty()||(answerIndex<0&&state!="completed")) {
            ChatMessage note{"note",error.isEmpty()?QStringLiteral("已停止，没有收到回复"):"没有完成："+error,{},{},0};
            history.append(note);view->setTyping(false);view->append(history.messages().last());
        }
        if(!turnCharacter.isEmpty()) {
            reactPet(state=="completed"?"reply":"error",answerIndex>=0?history.messages().at(answerIndex).text:QString());
            turnCharacter.clear();
        }
        answerIndex=-1;view->setTyping(false);input->setBusy(backend->busy());persist();
        if(!opened)unread=true;edge->refresh();
    });
    connect(backend,&AgentClient::contextUsage,this,[this](qint64 tokens,qint64 window){
        history.contextTokens=tokens;history.contextWindow=window;updateContext();
    });
    connect(backend,&AgentClient::compactionFinished,this,[this](bool ok,const QString &error){
        if(compactNotice)compactNotice->deleteLater();
        if(ok){history.contextTokens=0;compactDismissedAt=0;}
        ChatMessage note{"note",ok?QStringLiteral("已压缩上下文：较早的内容整理成了摘要，聊天记录不变。"):"压缩没有完成："+error,{},{},0};
        history.append(note);view->append(note);updateContext();persist();
        view->setTyping(backend->busy()&&answerIndex>=0);input->setBusy(backend->busy());edge->refresh();
    });
    connect(backend,&AgentClient::approvalRequested,this,&Drawer::addApproval);
    connect(backend,&AgentClient::approvalClosed,this,[this](const QJsonValue &id){
        for(auto *card:findChildren<QFrame*>("notice"))if(card->property("requestId").toJsonValue()==id)card->deleteLater();
    });
}

void Drawer::setChatCharacter(const QString &id) {
    if(chatCharacter==id)return;
    chatCharacter=id;
    paperSurface={};
    const QString name=PetEntry::label(id);
    const QString title=name.isEmpty()?QStringLiteral("AI小站"):name;
    findChild<QLabel*>("drawerTitle")->setText(title);
    setWindowTitle(name.isEmpty()?title:QStringLiteral("和%1聊天").arg(name));
    if(name.isEmpty())setWindowIcon(qApp->windowIcon());
    const bool pet=!name.isEmpty();
    identityLayout->setDirection(pet?QBoxLayout::TopToBottom:QBoxLayout::LeftToRight);
    identityLayout->setSpacing(pet?1:6);
    petTools->setVisible(pet);petPortrait->setVisible(pet);pin->setVisible(!pet);
    contextButton->setVisible(!pet);findChild<QPushButton*>("preferences")->setVisible(!pet);
    if(pet) {
        const qreal dpr=devicePixelRatioF();const QSize size=petPortrait->size();
        QPixmap portrait(size*dpr);portrait.setDevicePixelRatio(dpr);portrait.fill(Qt::transparent);
        QPainter brush(&portrait);brush.setRenderHint(QPainter::Antialiasing);brush.setRenderHint(QPainter::SmoothPixmapTransform);
        const auto colors=UiColors::chat(true,id);const QRectF face=QRectF(QPointF(),size).adjusted(1,1,-1,-1);
        QPainterPath circle;circle.addEllipse(face);brush.setClipPath(circle);brush.fillPath(circle,QColor(colors.userBubble));
        QImageReader reader(PetEntry::icon(id));
        const QSize original=reader.size();
        const int limit=qMax(256,qRound(128*dpr));
        if(original.width()>limit||original.height()>limit)
            reader.setScaledSize(original.scaled(limit,limit,Qt::KeepAspectRatio));
        const QImage art=reader.read();
        setWindowIcon(stationIcon(art));
        brush.drawImage(face,art,QRectF(art.rect()));
        brush.setClipping(false);brush.setBrush(Qt::NoBrush);brush.setPen(QPen(QColor(colors.border),1));brush.drawEllipse(face);
        brush.end();petPortrait->setPixmap(portrait);
    }
    refreshColors();update();
}
void Drawer::PetChatAt(const QString &id,int x,int y,int width,int height) {
    if(PetEntry::label(id).isEmpty()||capturing)return;
    const QRect anchor(x,y,width,height);
    if(!anchor.isValid()||width>=4096||height>=4096||!QGuiApplication::screenAt(anchor.center()))return;
    if(opened&&chatCharacter==id){Hide();return;}
    revealChatAt(id,anchor);
}
void Drawer::revealChatAt(const QString &character,const QRect &anchor) {
    setChatCharacter(PetEntry::label(character).isEmpty()?QString():character);
    reveal(true,anchor);
}
void Drawer::reactPet(const QString &phase,const QString &text) {
    auto call=QDBusMessage::createMethodCall("org.ukui.AiPet","/Pet","org.ukui.AiPet","React");
    call.setAutoStartService(false);call.setArguments({turnCharacter,phase,text.left(36)});
    QDBusConnection::sessionBus().call(call,QDBus::NoBlock);
}

void Drawer::submit(const QString &text,const QStringList &images) {sendMessage(text,images,true,chatCharacter);}
void Drawer::sendMessage(const QString &text,const QStringList &images,bool clearComposer,const QString &character,const QString &pdfContext) {
    if(!history.canSave()){setStatus("原聊天记录读取失败，已保留原件；请恢复文件或在设置中开始新对话。");return;}
    if(backend->busy()||(text.isEmpty()&&images.isEmpty()))return;
    ChatMessage m{"user",text,images,{},0};history.append(m);view->append(history.messages().last());
    view->followBottom();if(clearComposer)input->clear();answerIndex=-1;view->setTyping(true);input->setBusy(true);
    QString prompt=text;
    turnCharacter=character;
    if(!turnCharacter.isEmpty()){
        const QString name=PetEntry::label(turnCharacter);
        prompt=QString("【桌宠对话 · %1】本条消息请以%1的身份回答。\n%2").arg(name,text);
        reactPet("thinking");
    }
    if(!pdfContext.isEmpty())prompt+=QStringLiteral("\n\n")+pdfContext;
    backend->setThreadId(history.threadId);backend->send(prompt,images);
    persist();edge->refresh();
}
void Drawer::attachImage(const QImage &image) {
    if(image.isNull()){setStatus("无法读取这张图片");return;}
    QString error;const QString path=history.storeImage(image,&error);
    if(path.isEmpty()){setStatus(error);return;}
    input->addImage(path);input->setHint("图片已附上 · 补充说明后按 Enter 发送，不会自动发送");
}
void Drawer::updateContext() {
    const int limitK=effectiveSettings().contextLimitK;
    const qint64 limit=qint64(limitK)*1000;const qint64 tokens=history.contextTokens;
    contextButton->setText("上下文 "+kilo(tokens)+" / "+QString::number(limitK)+"K");
    contextButton->setToolTip(contextButton->text()+" · 点击压缩");
    contextButton->setStyleSheet(tokens>=limit?(lightSurface?"color:#b45309;":"color:#ffd59a;"):"");
    if(tokens>=limit&&tokens>=compactDismissedAt+kDismissStepTokens&&!backend->compacting())showCompactNotice();
}
void Drawer::showCompactNotice() {
    if(compactNotice){compactNotice->raise();return;}
    auto *card=new QFrame(this);card->setObjectName("notice");card->setProperty("kind","compact");compactNotice=card;
    auto *layout=new QVBoxLayout(card);layout->setContentsMargins(14,10,14,10);layout->setSpacing(8);
    auto *text=new QLabel(card);text->setWordWrap(true);layout->addWidget(text);
    auto *buttons=new QHBoxLayout;buttons->addStretch();
    auto *later=new QPushButton("稍后",card);auto *now=new QPushButton("立即压缩",card);now->setObjectName("primary");
    buttons->addWidget(later);buttons->addWidget(now);layout->addLayout(buttons);
    auto refresh=[this,text,now,later]{
        const bool running=backend->compacting();
        text->setText(running?QStringLiteral("正在压缩上下文…"):
            QString("上下文已用 %1，超过 %2K。可将较早内容整理成摘要，聊天记录仍保留。").arg(kilo(history.contextTokens)).arg(effectiveSettings().contextLimitK));
        now->setEnabled(!running&&backend->supportsCompaction());later->setVisible(!running);
        if(!running&&!backend->supportsCompaction())text->setText(QString("上下文已用 %1。当前后台未提供压缩入口，可在设置里开始新对话。").arg(kilo(history.contextTokens)));
    };
    refresh();
    connect(later,&QPushButton::clicked,card,[this,card]{compactDismissedAt=history.contextTokens;card->deleteLater();});
    connect(now,&QPushButton::clicked,card,[this,refresh]{
        backend->setThreadId(history.threadId);backend->compact();input->setBusy(backend->busy());refresh();
    });
    connect(backend,&AgentClient::status,card,[refresh]{refresh();});
    connect(backend,&AgentClient::capabilitiesChanged,card,[refresh]{refresh();});
    notices->addWidget(card);
}
void Drawer::addApproval(const QJsonValue &id,const QString &title,const QString &detail) {
    auto *card=new QFrame(this);card->setObjectName("notice");card->setProperty("requestId",QVariant::fromValue(id));
    auto *layout=new QVBoxLayout(card);layout->setContentsMargins(14,10,14,10);layout->setSpacing(6);
    auto *heading=new QLabel(title,card);heading->setStyleSheet("font-weight:600;");layout->addWidget(heading);
    auto *body=new QPlainTextEdit(card);body->setReadOnly(true);body->setPlainText(detail);
    body->setAccessibleName(QStringLiteral("完整审批内容"));
    body->setMinimumHeight(70);body->setMaximumHeight(180);
    body->setStyleSheet("font-family:'Sarasa Fixed SC',monospace;font-size:12px;");layout->addWidget(body);
    if(detail.size()>600){auto *hint=new QLabel(QStringLiteral("完整内容共 %1 字，可滚动查看或全选复制。请确认后再批准。").arg(detail.size()),card);hint->setWordWrap(true);layout->addWidget(hint);}
    auto *buttons=new QHBoxLayout;buttons->addStretch();
    const auto choices=backend->approvalOptions(id);
    for(const auto &choice:choices) {
        auto *b=new QPushButton(choice.first,card);if(choice.second=="accept")b->setObjectName("primary");
        connect(b,&QPushButton::clicked,card,[this,card,id,decision=choice.second]{backend->answerApproval(id,decision);card->deleteLater();});
        buttons->addWidget(b);
    }
    layout->addLayout(buttons);notices->addWidget(card);
    if(!opened)reveal(false);unread=!opened;edge->refresh();
}
void Drawer::setStatus(const QString &text){notifyPdf();statusLabel->setText(text);statusLabel->setToolTip(text);updateReplyMode();if(edge)edge->refresh();}
void Drawer::loadDraft() {
    input->clear();
    QFile draft(history.folder()+"/draft.json");
    if(draft.open(QIODevice::ReadOnly)) {
        const auto saved=QJsonDocument::fromJson(draft.readAll()).object();input->editor()->setPlainText(saved.value("text").toString());
        for(const auto &value:saved.value("images").toArray()){const QString path=value.toString();if(QFileInfo(path).isFile()&&QFileInfo(path).absolutePath()==history.folder()+"/images")input->addImage(path);}
    }
}
bool Drawer::persist() {
    notifyPdf();
    QString error;if(!history.save(&error)){if(statusLabel)statusLabel->setText("聊天记录保存失败："+error);return false;}
    if(!input)return true;
    const QString path=history.folder()+"/draft.json";
    if(input->editor()->toPlainText().isEmpty()&&input->images().isEmpty()){
        if(!QFileInfo::exists(path)||QFile::remove(path))return true;
        setStatus("草稿无法保存，未切换对话。");return false;
    }
    const auto data=QJsonDocument(QJsonObject{{"text",input->editor()->toPlainText()},{"images",QJsonArray::fromStringList(input->images())}}).toJson(QJsonDocument::Compact);
    QSaveFile draft(path);
    if(draft.open(QIODevice::WriteOnly)){
        draft.setPermissions(QFile::ReadOwner|QFile::WriteOwner);
        if(draft.write(data)==data.size()&&draft.commit())return true;
    }
    setStatus("草稿无法保存："+draft.errorString());return false;
}
void Drawer::clearConversation() {
    backend->stop();if(!history.clear()){setStatus("无法保留原聊天记录，未开始新对话。");return;}input->clear();persist();backend->setThreadId({});answerIndex=-1;compactDismissedAt=0;
    for(auto *card:findChildren<QFrame*>("notice"))card->deleteLater();
    view->setTyping(false);view->reset({});input->clear();input->setBusy(false);updateContext();setStatus("已清空，下一条消息开始新对话");
}
bool Drawer::startNewConversation() {
    if(backend->busy()||backend->compacting()||capturing){setStatus("请等待当前任务结束，再开始新对话。");return false;}
    if(!persist())return false;
    QString archive,error;if(!history.startNew(&archive,&error)){setStatus(error);return false;}
    backend->stop();backend->setThreadId({});answerIndex=-1;compactDismissedAt=0;unread=false;
    for(auto *card:findChildren<QFrame*>("notice"))card->deleteLater();compactNotice.clear();
    view->setTyping(false);view->reset({});input->setBusy(false);updateContext();
    setStatus(archive.isEmpty()?QString("已开启新对话"):QString("已开启新对话 · 旧记录已归档"));input->focusInput();return true;
}

QWidget *Drawer::edgeWidget() const{return edge;}
QRect Drawer::targetGeometry() const {
    return placementFor(QSize(settings.width,settings.height),panelAnchor);
}

QString Drawer::PreviewGeometry(int width,int height,int x,int y,int aw,int ah) const {
    const QRect orb(x,y,aw,ah);
    const bool usable=orb.isValid() && aw<4096 && ah<4096 && QGuiApplication::screenAt(orb.center());
    // An open chat can have been called from a pet on another monitor.
    const QRect anchor=!opened && usable ? orb : panelAnchor;
    const QRect target=placementFor(QSize(qBound(360,width,1000),qBound(420,height,1400)),anchor);
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"x",target.x()},{"y",target.y()},
        {"width",target.width()},{"height",target.height()}}).toJson(QJsonDocument::Compact));
}

QRect Drawer::placementFor(const QSize &requested,const QRect &anchor) const {
    const auto *screen=anchor.isValid()?QGuiApplication::screenAt(anchor.center()):currentScreen(this);
    if(!screen)screen=QGuiApplication::primaryScreen();
    const QRect available=screen?screen->availableGeometry():QRect(0,0,1280,800);
    int height=available.height()-28;
    const bool below=anchor.isValid()&&anchor.center().y()<available.center().y();
    if(anchor.isValid())height=qMin(height,below?available.bottom()-anchor.bottom()-16:anchor.top()-available.top()-16);
    const QSize size(qMin(requested.width(),qMax(280,available.width()-20)),qMin(requested.height(),qMax(240,height)));
    if(anchor.isValid()) {
        const int x=qBound(available.left()+8,anchor.right()-size.width()+1,available.right()-size.width()-7);
        const int y=qBound(available.top()+8,below?anchor.bottom()+PopupStyle::Gap:anchor.top()-size.height()-PopupStyle::Gap,available.bottom()-size.height()-7);
        return QRect(QPoint(x,y),size);
    }
    return QRect(QPoint(available.right()-size.width()-9,available.center().y()-size.height()/2),size);
}
void Drawer::syncPanelEntry() {
    edge->setVisible(!panelHosted&&!capturing);
}
void Drawer::positionEdge() {
    const auto *screen=currentScreen(this);const QRect area=screen?screen->availableGeometry():QRect(0,0,1280,800);
    edge->setGeometry(area.right()-kEdgeWidth-8,area.bottom()-kEdgeHeight-8,kEdgeWidth,kEdgeHeight);
}
// Called before the drawer is shown, so the screen grab holds what lies behind it.
void Drawer::captureBackdrop() {
    if(!chatCharacter.isEmpty())return;
    if(!(LquiEffects::liveCapture()&&LquiEffects::glassMaterial())){
        ++openSerial;fadeAnimation.stop();fade=1;material=QImage();previousMaterial=QImage();lastCapture=QImage();lastSignature.clear();
        refreshColors(LquiEffects::lightGlass()?1:0);return;
    }
    const QRect target=targetGeometry();
    QScreen *screen=QGuiApplication::screenAt(target.center());if(!screen)screen=currentScreen(this);
    if(!screen){material=QImage();return;}
    const QRect screenGeo=screen->geometry();
    const qreal dpr=qMin(2.,devicePixelRatioF());
    const QSize physical(qRound(target.width()*dpr),qRound(target.height()*dpr));
    QImage capture=screen->grabWindow(0,target.x()-screenGeo.x(),target.y()-screenGeo.y(),target.width(),target.height()).toImage();
    if(capture.isNull()){material=QImage();previousMaterial=QImage();lastCapture=QImage();lastSignature.clear();refreshColors(LquiEffects::lightGlass()?1:0);update();return;}
    if(capture.size()!=physical)capture=capture.scaled(physical,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
    capture.setDevicePixelRatio(dpr);lastCapture=capture;
    const QByteArray sig=PopupStyle::backdropSignature(capture);
    const bool targetLight=LquiEffects::resolvePopupLight(LiquidMaterial::sampleImageLuminance(capture),lastPopupLight);
    lastPopupLight=targetLight?1:0;
    if(lightSurface!=targetLight)refreshColors(targetLight?1:0);
    if(!material.isNull()&&materialSize==physical&&materialLightSurface==targetLight&&PopupStyle::signatureClose(sig,lastSignature)){update();return;}
    startGlass(capture,sig,physical,dpr,targetLight?1:0);
}
void Drawer::rebuildGlass() {
    if(lastCapture.isNull())return;
    const QRect target=targetGeometry();const qreal dpr=qMin(2.,devicePixelRatioF());
    const QSize physical(qRound(target.width()*dpr),qRound(target.height()*dpr));
    QImage capture=lastCapture.size()==physical?lastCapture:lastCapture.scaled(physical,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
    capture.setDevicePixelRatio(dpr);lastSignature.clear();
    const bool targetLight=LquiEffects::resolvePopupLight(LiquidMaterial::sampleImageLuminance(capture),lastPopupLight);
    lastPopupLight=targetLight?1:0;
    if(lightSurface!=targetLight)refreshColors(targetLight?1:0);
    startGlass(capture,PopupStyle::backdropSignature(capture),physical,dpr,targetLight?1:0);
}
void Drawer::startGlass(const QImage &capture,const QByteArray &signature,const QSize &physical,qreal dpr,int forcedLight) {
    const quint64 serial=++openSerial;
    const bool targetLight=forcedLight>=0?(forcedLight!=0):LquiEffects::resolvePopupLight(LiquidMaterial::sampleImageLuminance(capture),lastPopupLight);
    lastPopupLight=targetLight?1:0;
    fadeAnimation.stop();fade=1;previousMaterial=QImage();
    materialLightSurface=targetLight;
    material=PopupStyle::standIn(capture,physical,dpr,PopupStyle::Radius,targetLight);materialSize=physical;
    if(!launcherMaterial)launcherMaterial=std::make_unique<NextKdeGlassView>(this);
    launcherMaterial->setRadius(PopupStyle::Radius);++builds;
    launcherMaterial->setLightSurface(targetLight);
    launcherMaterial->setBackdropAsync(capture,false,[owner=QPointer<Drawer>(this),serial,signature]{
        if(owner&&owner->openSerial==serial)owner->adoptGlass(signature);
    });
    update();
}
void Drawer::adoptGlass(const QByteArray &signature) {
    if(!launcherMaterial||launcherMaterial->image().isNull())return;
    previousMaterial=material;material=launcherMaterial->image();lastSignature=signature;
    const int duration=DockPopupMotion::scaled(kCrossfadeMs);
    if(!opened||duration<=0||previousMaterial.isNull()){previousMaterial=QImage();fade=1;update();return;}
    fadeAnimation.stop();fadeAnimation.setDuration(duration);fadeAnimation.setStartValue(0.);fadeAnimation.setEndValue(1.);fade=0;fadeAnimation.start();update();
}
void Drawer::refreshColors(int forcedLight) {
    lightSurface=forcedLight>=0?(forcedLight!=0):LquiEffects::lightGlass();
    const bool pet=!chatCharacter.isEmpty();
    const auto c=UiColors::chat(lightSurface,chatCharacter);setPalette(c.palette(palette()));
    const QString hover=lightSurface?QStringLiteral("rgba(15,118,110,26)"):QStringLiteral("rgba(130,190,170,35)");
    const QString pressed=lightSurface?QStringLiteral("rgba(15,118,110,40)"):QStringLiteral("rgba(130,190,170,65)");
    const QString noticeBtn=lightSurface?QStringLiteral("rgba(15,118,110,26)"):QStringLiteral("rgba(130,190,170,45)");
    const QString scroll=lightSurface?QStringLiteral("rgba(20,38,58,85)"):QStringLiteral("rgba(145,175,185,100)");
    setStyleSheet(QString(
        "QWidget#liquidCliDrawer{color:%1;} QLabel{background:transparent;color:%1;}"
        "QLabel#folderCliLink{color:%2;font-size:12px;} QLabel#drawerTitle{font-size:17px;font-weight:600;} QLabel#cliStatus{color:%2;font-size:11px;padding-top:3px;}"
        "QPushButton{background:transparent;border:0;border-radius:9px;padding:4px 8px;color:%1;}"
        "QPushButton:hover{background:%6;} QPushButton:pressed,QPushButton:checked{background:%7;}"
        "QPushButton:disabled{color:%2;background:transparent;}"
        "QPushButton:focus{border:1px solid %3;} QPushButton#earlierMessages{color:%2;font-size:12px;}"
        "QPushButton#contextButton{color:%2;font-size:11px;padding:3px 8px;border-radius:10px;}"
        "QFrame#notice{background:%4;border:1px solid %5;border-radius:14px;}"
        "QFrame#notice QPushButton{background:%8;border-radius:9px;padding:5px 10px;}"
        "QScrollArea,QWidget#chatViewport,QWidget#chatContent{background:transparent;border:0;}"
        "QScrollBar:vertical{background:transparent;width:7px;} QScrollBar::handle:vertical{background:%9;min-height:24px;border-radius:3px;}"
        "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;} QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:transparent;}")
        .arg(c.text,c.muted,c.accent,c.field,c.border,hover,pressed,noticeBtn,scroll));
    if(pet)setStyleSheet(styleSheet()+QString(
        "QLabel#drawerTitle{color:%1;font-weight:700;font-size:18px;}"
        "QLabel#cliStatus{color:%2;font-size:11px;padding:0;}"
        "QPushButton#petTools,QPushButton#newConversation{color:%2;font-weight:bold;}"
        "QPushButton:hover,QPushButton:checked,QFrame#notice QPushButton{background:%3;}"
        "QScrollBar::handle:vertical{background:%4;}"
        "QPlainTextEdit{color:%1;background:%5;}")
        .arg(c.text,c.muted,c.userBubble,c.border,c.field));
    if(pet) {
        QImage dots(QSize(18,18)*devicePixelRatioF(),QImage::Format_ARGB32_Premultiplied);dots.setDevicePixelRatio(devicePixelRatioF());dots.fill(Qt::transparent);
        QPainter painter(&dots);painter.setRenderHint(QPainter::Antialiasing);painter.setBrush(QColor(c.muted));painter.setPen(Qt::NoPen);
        for(const int x:{4,9,14})painter.drawEllipse(QPointF(x,9),1.55,1.55);
        painter.end();petTools->setIcon(stationIcon(dots));
    }
    view->setColors(pet||lightSurface,chatCharacter);input->setColors(pet||lightSurface,chatCharacter);
    // SVG strokes must follow the same foreground as the labels.
    for(const auto &pair:QList<QPair<QString,QString>>{{"pinDrawer","pin"},{"preferences","settings"},{"collapseDrawer","collapse"}}) {
        auto *button=findChild<QPushButton*>(pair.first);if(!button)continue;
        button->setIcon(stationIcon(pair.second,QColor(c.text)));
    }
}
void Drawer::paintEvent(QPaintEvent *) {
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.setCompositionMode(QPainter::CompositionMode_Source);p.fillRect(rect(),Qt::transparent);p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    DockPopupMotion::applyPaintTransform(p, QRectF(rect()), popupEdge, shown);
    if(!chatCharacter.isEmpty()) {
        const qreal dpr = devicePixelRatioF();
        const QSize pixels(qCeil(width()*dpr), qCeil(height()*dpr));
        if (paperSurface.size() != pixels || paperSurface.devicePixelRatio() != dpr) {
            const auto c = UiColors::chat(true, chatCharacter);
            const QRectF frame(rect());
            paperSurface = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
            paperSurface.setDevicePixelRatio(dpr);
            paperSurface.fill(Qt::transparent);
            QPainter sheet(&paperSurface);
            sheet.setRenderHint(QPainter::Antialiasing);
            QLinearGradient paper(frame.topLeft(), QPointF(frame.width()*.6, frame.bottom()));
            paper.setColorAt(0, QColor(c.wash));
            paper.setColorAt(.36, QColor(c.paper));
            paper.setColorAt(1, QColor(c.paper));
            sheet.fillPath(PopupStyle::shape(frame, PopupStyle::Radius), paper);
            sheet.setPen(QPen(c.paperEdge(), 1));
            sheet.drawPath(PopupStyle::shape(frame.adjusted(.5,.5,-.5,-.5), PopupStyle::Radius-.5));
            QLinearGradient light(frame.topLeft(), frame.bottomLeft());
            light.setColorAt(0, QColor(255,255,255,90));
            light.setColorAt(.65, QColor(255,255,255,0));
            sheet.setPen(QPen(QBrush(light), 1));
            sheet.drawPath(PopupStyle::shape(frame.adjusted(1.5,1.5,-1.5,-1.5), PopupStyle::Radius-1.5));
        }
        p.drawImage(QPointF(), paperSurface);
        return;
    }
    if(!material.isNull()) {
        if(fade<1&&!previousMaterial.isNull())p.drawImage(rect(),previousMaterial);
        p.setOpacity(previousMaterial.isNull()?1.:fade);p.drawImage(rect(),material);p.setOpacity(1);
        PopupStyle::paintEdge(p,QRectF(rect()),PopupStyle::Radius,lightSurface);
    } else PopupStyle::paintFallback(p,QRectF(rect()),PopupStyle::Radius,lightSurface);
}

QRect Drawer::openingAnchor(const QRect &supplied) const {
    auto usable=[](const QRect &r){
        return r.isValid() && r.width()<4096 && r.height()<4096 && QGuiApplication::screenAt(r.center());
    };
    if(usable(supplied))return supplied;
    auto message=QDBusMessage::createMethodCall("org.ukui.AiStationPanel","/AiStation","org.ukui.AiStationPanel","State");
    message.setAutoStartService(false);
    // Shortcut and external Show calls have no click coordinates. Bound the wait
    // so a stopped panel still allows the drawer to open in its fallback position.
    const QDBusReply<QString> reply=QDBusConnection::sessionBus().call(message,QDBus::Block,180);
    if(!reply.isValid())return {};
    const auto orbs=QJsonDocument::fromJson(reply.value().toUtf8()).object().value("orbs").toArray();
    const auto *preferred=QGuiApplication::screenAt(QCursor::pos());
    QRect first;
    for(const auto &value:orbs){
        const auto o=value.toObject();
        const QRect r(o["x"].toInt(),o["y"].toInt(),o["width"].toInt(),o["height"].toInt());
        if(!o["visible"].toBool() || !usable(r))continue;
        if(QGuiApplication::screenAt(r.center())==preferred)return r;
        if(first.isEmpty())first=r;
    }
    return first;
}

void Drawer::reveal(bool activate,const QRect &anchor) {
    if(capturing)return;
    hideTimer.stop();
    if(!opened){
        syncFolderCli();
        QRect next=openingAnchor(anchor);
        // Reversing a fade without a panel keeps the surface already on screen.
        if(next.isEmpty() && isVisible() && motion.state()==QAbstractAnimation::Running)next=panelAnchor;
        const bool moved=next!=panelAnchor;
        panelAnchor=next;opened=true;
        if(!isVisible() || moved)captureBackdrop();
        animate(true);
    }else if(anchor.isValid() && anchor!=panelAnchor){
        panelAnchor=openingAnchor(anchor);motion.stop();positionDrawer();setProgress(1);rebuildGlass();
    }
    if(activate){engaged=true;raise();activateWindow();input->focusInput();}
    unread=false;edge->refresh();
}
void Drawer::Show(){ShowAt(0,0,0,0);}
void Drawer::ShowAt(int x,int y,int width,int height) {
    if(!capturing)revealChatAt(PetEntry::activeCharacter(),QRect(x,y,width,height));
}
void Drawer::Hide(){if(capturing)return;hideTimer.stop();if(!opened)return;opened=false;engaged=false;animate(false);}
void Drawer::Toggle(){ToggleAt(0,0,0,0);}
void Drawer::ToggleAt(int x,int y,int width,int height) {
    if(capturing)return;
    const auto character=PetEntry::activeCharacter();
    if(opened&&shown>.5&&chatCharacter==character){Hide();return;}
    revealChatAt(character,QRect(x,y,width,height));
}
void Drawer::CaptureAt(int x,int y,int width,int height) {
    if(capturing)return;
    setChatCharacter(PetEntry::activeCharacter());
    const QRect next(x,y,width,height);
    if(!opened || next.isValid())panelAnchor=openingAnchor(next);
    beginCapture();
}
bool Drawer::ImportDropAt(const QString &manifest,int x,int y,int width,int height) {
    const auto payload=StationDrop::read(manifest);if(payload.isEmpty())return false;
    revealChatAt(payload.value("character").toString(),QRect(x,y,width,height));QStringList paths;
    for(const auto &value:payload.value("files").toArray()) {
        const QString path=value.toString();if(!QDir::isAbsolutePath(path))continue;
        paths<<path;
        if(!QImageReader::imageFormat(path).isEmpty()){QImageReader reader(path);reader.setAutoTransform(true);attachImage(reader.read());}
    }
    const QString image=payload.value("image").toString();
    if(StationDrop::owns(image)){QImageReader reader(image);reader.setAutoTransform(true);attachImage(reader.read());}
    const QString text=payload.value("text").toString();if(!text.isEmpty())paths<<text;
    input->appendText(paths.join('\n'));StationDrop::discard(manifest);input->setHint("已放入输入区 · 检查后按 Enter 发送");persist();return true;
}
bool Drawer::ImportDropActionAt(const QString &manifest,const QString &action,int x,int y,int width,int height) {
    const auto payload=StationDrop::read(manifest);if(payload.isEmpty())return false;
    if(action=="insert"||DropActions::prompt(action,settings.translationLanguage,QStringLiteral("x"),false).isEmpty())
        return ImportDropAt(manifest,x,y,width,height);
    if(backend->busy()||!history.canSave()) {
        const bool ok=ImportDropAt(manifest,x,y,width,height);
        if(ok)input->setHint("AI 正在回复，内容已放入输入框；稍后按 Enter 发送");return ok;
    }
    // Images are copied into the conversation; small text files are inlined so
    // that HTTP backends see their content too; other files are referenced.
    constexpr qint64 InlineTextBytes=256*1024;
    QStringList images,parts;QString error;
    auto keepImage=[&](const QString &path){QImageReader reader(path);reader.setAutoTransform(true);const auto stored=history.storeImage(reader.read(),&error);if(!stored.isEmpty())images<<stored;};
    const QString staged=payload.value("image").toString();if(StationDrop::owns(staged))keepImage(staged);
    const QMimeDatabase types;
    for(const auto &value:payload.value("files").toArray()) {
        const QString path=value.toString();if(!QDir::isAbsolutePath(path))continue;const QFileInfo info(path);
        if(info.isFile()&&StationDrop::isImageFile(path)){keepImage(path);continue;}
        bool inlined = false;
        if(info.isFile()&&!info.isSymLink()&&types.mimeTypeForFile(info).inherits("text/plain")) {
            const QByteArray encoded=QFile::encodeName(path);
            const int fd=::open(encoded.constData(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
            if(fd>=0) {
                struct stat st{};
                if(::fstat(fd,&st)==0 && S_ISREG(st.st_mode) && st.st_size>=0 && st.st_size<=InlineTextBytes) {
                    QByteArray raw;raw.reserve(int(st.st_size));char buf[8192];bool ok=true;
                    while(raw.size()<=InlineTextBytes) {
                        const ssize_t n=::read(fd,buf,sizeof(buf));
                        if(n>0){if(raw.size()+n>InlineTextBytes){ok=false;break;}raw.append(buf,int(n));}
                        else if(n==0)break;
                        else if(errno==EINTR)continue;
                        else{ok=false;break;}
                    }
                    if(ok){parts<<"【文件："+info.fileName()+"】\n"+QString::fromUtf8(raw);inlined=true;}
                }
                ::close(fd);
            }
        }
        if(!inlined) parts<<"文件："+path;
    }
    const QString text=payload.value("text").toString();if(!text.isEmpty())parts.prepend(text);
    const QString prompt=DropActions::prompt(action,settings.translationLanguage,parts.join("\n\n"),!images.isEmpty());
    StationDrop::discard(manifest);
    if(prompt.isEmpty()||(images.isEmpty()&&parts.isEmpty())){setStatus(error.isEmpty()?QStringLiteral("没有可处理的内容"):error);return false;}
    revealChatAt(payload.value("character").toString(),QRect(x,y,width,height));
    sendMessage(prompt,images,false,chatCharacter);return true;
}
void Drawer::positionDrawer() {
    const QRect target=targetGeometry();
    popupEdge=panelAnchor.isValid() && panelAnchor.center().y()<target.center().y() ? 2 : 3;
    if(qAbs(width()-target.width())>1||qAbs(height()-target.height())>1)resize(target.size());
    if((pos()-target.topLeft()).manhattanLength()>2)move(target.topLeft());
}
void Drawer::setProgress(qreal value) {
    shown=value;
    DockPopupMotion::apply(this,value);
}
void Drawer::animate(bool show) {
    motion.stop();const qreal from=isVisible()?shown:0.;
    if(show)positionDrawer();
    if(show&&!isVisible()){
        // Preserve fractional-DPI settled dimensions and let the normal expose
        // paint fill the backing store once; no animation mask needs priming.
        if(!mask().isEmpty())clearMask();setWindowOpacity(0);
        QWidget::show();layout()->activate();
        positionDrawer(); // The window manager may adjust placement when mapping.
        setProgress(from);raise();
    }
    const bool reduced=LquiEffects::reducedMotion(QSettings("org.ukui","style").value("reduceAnimation",false).toBool());
    const int fullDuration=DockPopupMotion::scaled(show?DockPopupMotion::OpenMs:DockPopupMotion::CloseMs);
    if(reduced||fullDuration<=0){setProgress(show?1:0);if(show)repaint();else{QWidget::hide();setWindowOpacity(1);}return;}
    // Reversing mid-way continues from the current point with the remaining time.
    motion.setDuration(qMax(40,qRound(fullDuration*qAbs((show?1.:0.)-from))));
    motion.setEasingCurve(show?QEasingCurve::OutCubic:QEasingCurve::InCubic);
    motion.setStartValue(from);motion.setEndValue(show?1.:0.);motion.start();
}
void Drawer::enterEvent(QEvent *){hideTimer.stop();}
void Drawer::scheduleHide(){if(opened&&!pinned&&!capturing&&!(preferences&&preferences->isVisible()))hideTimer.start(settings.hideDelay);}
void Drawer::leaveEvent(QEvent *){if(!engaged)scheduleHide();}
void Drawer::keyPressEvent(QKeyEvent *e){if(e->key()==Qt::Key_Escape){Hide();return;}QWidget::keyPressEvent(e);}
bool Drawer::eventFilter(QObject *watched,QEvent *event) {
    auto *w=qobject_cast<QWidget*>(watched);const bool inside=w&&(w==this||isAncestorOf(w));
    if(inside&&(event->type()==QEvent::MouseButtonPress||event->type()==QEvent::KeyPress)) {
        // A click or keystroke means the user is working here: stop treating
        // the drawer as a hover preview, and take keyboard focus if needed.
        if(!engaged){engaged=true;if(event->type()==QEvent::MouseButtonPress&&!isActiveWindow())activateWindow();}
        hideTimer.stop();
    }
    if(event->type()==QEvent::WindowDeactivate&&watched==this){engaged=false;scheduleHide();}
    if(preferences&&watched==preferences&&event->type()==QEvent::Hide)QTimer::singleShot(0,this,[this]{scheduleHide();});
    return QWidget::eventFilter(watched,event);
}
void Drawer::closeEvent(QCloseEvent *event){if(quitting)event->accept();else{event->ignore();Hide();}}

void Drawer::beginCapture() {
    if(capturing)return;
    restoreCaptureDrawer=opened;
    const bool wasVisible=isVisible()||edge->isVisible();
    hideTimer.stop();motion.stop();capturing=true;opened=false;QWidget::hide();edge->hide();
    updateReplyMode();
    // Bounded settling wait lets KWin remove both surfaces before reading screen pixels.
    QTimer::singleShot(wasVisible?140:0,this,[this]{RegionCapture::beginWithGeometry([owner=QPointer<Drawer>(this)](QImage image,QRect selection){if(owner)owner->acceptCapture(image,selection);});});
}
void Drawer::acceptCapture(const QImage &image,const QRect &selection) {
    if(!capturing)restoreCaptureDrawer=opened;
    if(image.isNull()){
        capturing=false;updateReplyMode();syncPanelEntry();shown=0;
        if(restoreCaptureDrawer){reveal(true,panelAnchor);setStatus("已取消截图");}
        return;
    }
    capturing=true;QWidget::hide();edge->hide();
    hideTimer.stop();motion.stop();opened=false;
    auto *editor=new CaptureEditor(image,this,selection);editor->setAttribute(Qt::WA_DeleteOnClose);editor->setProcessingAvailable(!backend->busy());
    connect(backend,&AgentClient::turnFinished,editor,[this,editor]{editor->setProcessingAvailable(!backend->busy());});
    connect(editor,&QDialog::finished,this,[this,editor](int result){
        const auto image=editor->resultImage();const auto action=editor->selectedAction();
        QTimer::singleShot(0,this,[this,image,action,result]{
            capturing=false;updateReplyMode();syncPanelEntry();shown=0;
            const bool accepted=result==QDialog::Accepted;
            if(restoreCaptureDrawer||(accepted&&action!="copy"))reveal(true,panelAnchor);
            if(!accepted){if(restoreCaptureDrawer)setStatus("已取消截图编辑");return;}
            processCapture(image,action);
        });
    });
    editor->show();editor->raise();editor->activateWindow();
}
void Drawer::processCapture(const QImage &image,const QString &action) {
    if(image.isNull())return;
    if(action=="copy"){QApplication::clipboard()->setImage(image);if(opened)setStatus("截图已复制到剪贴板");return;}
    if(action=="insert"){attachImage(image);persist();return;}
    if(backend->busy()){attachImage(image);input->setHint("当前回复尚未结束；截图已放入输入框。");persist();return;}
    QString error;const QString path=history.storeImage(image,&error);if(path.isEmpty()){setStatus(error);return;}
    sendMessage(CaptureEditor::actionPrompt(action,settings.translationLanguage),{path},false,chatCharacter);
}
Settings Drawer::effectiveSettings() const {
    Settings effective=settings;
    if(settings.backend=="codex")effective.serviceTierForTurn=settings.normalFast?"fast":"default";
    if(quickReply&&settings.backend=="codex"){
        effective.model=settings.quickModel;effective.reasoningEffort=settings.quickReasoningEffort;
        effective.serviceTierForTurn=settings.quickFast?"fast":"default";
        effective.contextLimitK=qMin(settings.contextLimitK,64);
    }
    return effective;
}
void Drawer::syncFolderCli() {
    const auto selection=effectiveSettings();
    const auto result=FolderCli::sync(selection);
    folderCliRetry.stop();
    folderCliLabel->setVisible(result!=FolderCli::Link::Absent);
    if (result==FolderCli::Link::Linked) {
        folderCliLabel->setText(QStringLiteral("与文件夹CLI一致"));
        const QString model=selection.model.isEmpty()?QStringLiteral("跟随工具默认模型"):selection.model;
        folderCliLabel->setToolTip(selection.cliName+" · "+model+"\n新打开的文件夹 CLI 使用这项选择。");
    } else {
        QString text;
        if (result==FolderCli::Link::Custom) text="文件夹 CLI 使用自定义命令";
        if (result==FolderCli::Link::Error) text="文件夹 CLI 配置读写失败";
        if (result==FolderCli::Link::InvalidCommand) text="文件夹 CLI 启动命令无效";
        if (result==FolderCli::Link::Locked) {
            text="正在同步文件夹 CLI…";
            folderCliRetry.start(500);
        }
        folderCliLabel->setText(text);
        folderCliLabel->setToolTip(result==FolderCli::Link::InvalidCommand?Settings::invalidCommandMessage():QString());
    }
}
void Drawer::updateReplyMode() {
    if(!replyModeRow)return;
    replyModeRow->setVisible(settings.backend=="codex");
    const QSignalBlocker block(quickReplyButton);quickReplyButton->setChecked(quickReply);
    quickReplyButton->setEnabled(!backend->busy()&&!backend->compacting()&&!capturing);
    if(newConversationButton)newConversationButton->setEnabled(!backend->busy()&&!backend->compacting()&&!capturing);
    QString normal="普通思考";
    if(settings.model=="gpt-6-luna")normal+=" · Luna "+(settings.reasoningEffort.isEmpty()?QString("默认强度"):settings.reasoningEffort);
    if(settings.normalFast)normal+=" · Fast";
    QString quickName=settings.quickModel=="gpt-6-luna"?QString("Luna"):settings.quickModel;
    replyModeLabel->setText(quickReply?QString("独立对话 · %1 %2%3").arg(quickName,settings.quickReasoningEffort.isEmpty()?QString("默认强度"):settings.quickReasoningEffort,settings.quickFast?QString(" · Fast"):QString()):normal);
    replyModeLabel->setToolTip(replyModeLabel->text());
    quickReplyButton->setText(quickReply?QString("切回普通思考"):QString("快问快答"));
}
bool Drawer::setQuickReply(bool enabled) {
    if(enabled==quickReply){updateReplyMode();return true;}
    if(settings.backend!="codex"||backend->busy()||backend->compacting()||capturing){
        updateReplyMode();setStatus("请等待当前任务结束，再切换问答模式。");return false;
    }
    Conversation next=history;next.useBackend(settings.backend,enabled);next.load();
    if(!next.canSave()){updateReplyMode();setStatus("目标对话读取失败，已保留当前对话及原文件。");return false;}
    if(!persist()){updateReplyMode();return false;}
    backend->disconnect(this);backend->stop();delete backend;
    for(auto *card:findChildren<QFrame*>("notice"))delete card;
    compactNotice.clear();answerIndex=-1;compactDismissedAt=0;unread=false;
    quickReply=enabled;history=std::move(next);
    backend=createAgentClient(effectiveSettings(),this);backend->setThreadId(history.threadId);connectClient();
    view->setTyping(false);view->reset(history.messages());input->setBusy(false);loadDraft();
    syncFolderCli();updateReplyMode();updateContext();setStatus(quickReply?QString("快问快答 · 独立上下文"):QString("已返回普通对话"));
    return true;
}
void Drawer::applySettings(Settings value) {
    notifyPdf();
    if(backend->busy()&&(settings.backend!=value.backend||settings.command!=value.command||settings.directory!=value.directory||settings.permissions!=value.permissions)) {
        setStatus("请先停止当前回复，再更改后台、命令、目录或权限。");return;
    }
    value.normalize();const bool geometryChanged=settings.width!=value.width||settings.height!=value.height;
        const bool switched=settings.backend!=value.backend;
    if(switched&&(backend->busy()||backend->compacting())){setStatus("请先停止当前回复再切换后台");return;}
    if(switched) {
        if(!persist())return;
        backend->disconnect(this);backend->stop();delete backend;
        for(auto *card:findChildren<QFrame*>("notice"))delete card;
        compactNotice.clear();answerIndex=-1;compactDismissedAt=0;unread=false;
        quickReply=false;settings=value;history.useBackend(settings.backend);history.load();backend=createAgentClient(effectiveSettings(),this);backend->setThreadId(history.threadId);connectClient();
        view->setTyping(false);view->reset(history.messages());input->setBusy(false);loadDraft();
        setStatus(settings.cliName+" · "+(history.messages().isEmpty()?QString("随时开始"):QString("对话已保留")));
    } else {
        if(!backend->busy()&&(settings.command!=value.command||settings.directory!=value.directory||settings.permissions!=value.permissions))backend->stop();
        settings=value;backend->configure(effectiveSettings());
    }
    syncFolderCli();updateReplyMode();
    input->setBackendName(settings.cliName);positionEdge();view->setTextPoint(settings.fontSize);QFont font=input->editor()->font();font.setPointSize(settings.fontSize);input->editor()->setFont(font);updateContext();
    if(opened){motion.stop();positionDrawer();setProgress(1);if(geometryChanged)rebuildGlass();}
}
void Drawer::Reload(){if(preferences&&!preferences->isVisible()&&!QApplication::activeModalWidget())delete preferences.data();applySettings(Settings::load(settings.file));}
QString Drawer::State() const {
    QJsonObject state{{"expanded",opened},{"progress",shown},{"capturing",capturing},{"busy",backend->busy()},{"sessionRunning",backend->running()},
        {"backend",settings.backend},{"backendName",settings.cliName},{"messages",history.messages().size()},{"hasThread",!history.threadId.isEmpty()},{"contextTokens",double(history.contextTokens)},
        {"residentOnLogin",ResidentStartup::enabled()},{"glassBuilds",builds},{"status",statusLabel->text()},{"pid",double(QCoreApplication::applicationPid())},{"unread",unread},
        {"x",x()},{"y",y()},{"width",width()},{"height",height()},{"edgeX",edge->x()},{"edgeY",edge->y()},
        {"panelHosted",panelHosted},{"edgeVisible",edge->isVisible()},{"mouseGrabbed",QWidget::mouseGrabber()!=nullptr},
        {"settingsVisible",preferences&&preferences->isVisible()},{"draftCharacters",input->editor()->toPlainText().size()},{"draftImages",input->images().size()}};
    state["chatCharacter"]=chatCharacter;
    state["replyMode"]=quickReply?"quick":"normal";
    state["defaultReplyMode"]=settings.defaultReplyMode;
    state["effectiveModel"]=effectiveSettings().model;state["effectiveEffort"]=effectiveSettings().reasoningEffort;
    state["requestedServiceTier"]=effectiveSettings().serviceTierForTurn;
    if(preferences) {state["settingsX"]=preferences->x();state["settingsY"]=preferences->y();state["settingsWidth"]=preferences->width();state["settingsHeight"]=preferences->height();if(preferences->isVisible())state["settingsWindowId"]=QString::number(preferences->winId());}
    return QString::fromUtf8(QJsonDocument(state).toJson(QJsonDocument::Compact));
}
// Reading the pane never connects a model. Only an explicit PDF question enters
// the same turn path as the station composer, including tool approval and idle stop.
static QString pdfPrefix(const QString &uri) {
    return QStringLiteral("〔PDF〕 ")+uri+QStringLiteral("\n");
}
void Drawer::notifyPdf() {
    if(pdfUpdateQueued)return;
    pdfUpdateQueued=true;
    QTimer::singleShot(180,this,[this]{pdfUpdateQueued=false;emit PdfChanged();});
}
QVariantMap Drawer::PdfSnapshot(const QString &uri) const {
    const auto effective=effectiveSettings();
    const auto pet=PetEntry::activeCharacter();
    const auto colors=UiColors::chat(!pet.isEmpty()||lightSurface,pet);
    QVariantMap state{{"backend",settings.cliName},{"model",effective.model},
        {"mode",quickReply?QStringLiteral("快问快答"):QStringLiteral("普通思考")},
        {"busy",backend->busy()||backend->compacting()},{"status",statusLabel->text()},
        {"font",settings.fontSize},{"width",settings.width},{"character",pet},
        {"avatar",PetEntry::icon(pet)},{"ink",colors.text},{"accent",colors.accent},
        {"paper",colors.paper.isEmpty()?(lightSurface?"#f3f6f7":"#19232a"):colors.paper}};
    if(uri.isEmpty())return state;
    const QString prefix=pdfPrefix(uri);
    const auto &rows=history.messages();
    for(int i=rows.size()-1;i>=0;--i){
        if(rows[i].role!="user"||!rows[i].text.startsWith(prefix))continue;
        state["question"]=rows[i].text.mid(prefix.size());
        QStringList answer;
        for(int j=i+1;j<rows.size()&&rows[j].role!="user";++j){
            if(!rows[j].text.isEmpty())answer<<rows[j].text;
            if(!rows[j].meta.isEmpty())answer<<rows[j].meta;
        }
        state["answer"]=answer.join(QStringLiteral("\n")).right(96000);
        break;
    }
    return state;
}
QString Drawer::PdfAsk(const QString &uri,const QString &question,const QString &context) {
    if(!QUrl(uri).isLocalFile()||uri.size()>8192||question.trimmed().isEmpty()||
       question.size()>8192||context.isEmpty()||context.size()>524288)
        return QStringLiteral("文档、问题或选取的原文无效，请缩小范围。");
    if(backend->busy()||backend->compacting())return QStringLiteral("小站正在处理上一项任务，请稍后发送。");
    if(!history.canSave())return QStringLiteral("当前小站会话无法保存，请在小站中查看。");
    sendMessage(pdfPrefix(uri)+question.trimmed(),{},false,PetEntry::activeCharacter(),context);
    notifyPdf();
    return {};
}
void Drawer::Quit(){quitting=true;backend->stop();persist();qApp->quit();}
