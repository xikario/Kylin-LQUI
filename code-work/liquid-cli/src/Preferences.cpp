#include <QFileInfo>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QProcessEnvironment>
#include <QProcess>
#include <QRegularExpression>
#include "Drawer.h"
#include "DshCredentials.h"
#include "CommandCodeEndpoint.h"
#include "AcpClient.h"
#include "PetEntry.h"
#include "CodexOptions.h"
#include "SettingsBridge.h"
#include "ResidentStartup.h"
#include <QCheckBox>
#include "LiquidDialog.h"
#include "UiColors.h"
#include "SettingsHelp.h"
#include "WindowIdentity.h"
#include <QComboBox>
#include <QCompleter>
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>
#include <memory>

QImage drawerWallpaper(const QRect &area,const QRect &screen,qreal dpr);

QRect Drawer::preferencesGeometry(QSize size) const {
    auto *screen=panelAnchor.isValid()?QGuiApplication::screenAt(panelAnchor.center()):nullptr;
    if(!screen)screen=windowHandle()&&windowHandle()->screen()?windowHandle()->screen():QGuiApplication::primaryScreen();
    const QRect available=screen->availableGeometry().adjusted(8,8,-8,-8);size=size.boundedTo(available.size());
    const QRect anchor=panelAnchor.isValid()?panelAnchor:targetGeometry();
    const bool below=panelAnchor.isValid()&&anchor.center().y()<available.center().y();
    if(panelAnchor.isValid())size.setHeight(qMin(size.height(),qMax(220,below?available.bottom()-anchor.bottom()-8:anchor.top()-available.top()-8)));
    const int x=qBound(available.left(),anchor.right()-size.width()+1,available.right()-size.width()+1);
    const int y=qBound(available.top(),below?anchor.bottom()+8:anchor.top()-size.height()-8,available.bottom()-size.height()+1);
    return QRect(QPoint(x,y),size);
}
void Drawer::PreferencesAt(int x,int y,int width,int height) {
    const QRect anchor(x,y,width,height);
    if(width>0&&height>0&&width<4096&&height<4096&&QGuiApplication::screenAt(anchor.center()))panelAnchor=anchor;
    Preferences();
}
void Drawer::Preferences() {
    if(LquiSettings::open("ai:general"))return;
    if(!LquiSettings::buildingForm())hideTimer.stop();if(preferences){if(LquiSettings::buildingForm())return;preferences->setGeometry(preferencesGeometry(preferences->size()));preferences->show();preferences->raise();preferences->activateWindow();return;}
    QScreen *screen=panelAnchor.isValid()?QGuiApplication::screenAt(panelAnchor.center()):nullptr;
    if(!screen)screen=windowHandle()&&windowHandle()->screen()?windowHandle()->screen():QGuiApplication::primaryScreen();
    LiquidDialog::Options options;options.colors=false;options.placement=[this](QSize size){return preferencesGeometry(size);};options.backdrop=[](const QRect &area,qreal dpr){auto *screen=QGuiApplication::screenAt(area.center());if(!screen)screen=QGuiApplication::primaryScreen();return drawerWallpaper(area,screen->geometry(),dpr);};
    auto *dialog=new LiquidDialog::Dialog(nullptr,Qt::Window|Qt::WindowStaysOnTopHint,options);preferences=dialog;
    dialog->setFont(font());
    dialog->setObjectName("cliPreferences");
    dialog->setProperty("lquiDiscardOnLeave",true);
    dialog->setAttribute(Qt::WA_DeleteOnClose);dialog->setWindowTitle("AI小站设置");dialog->setWindowIcon(qApp->windowIcon());
    const auto available=screen->availableGeometry();dialog->resize(qMin(540,available.width()-30),qMin(720,available.height()-40));
    const auto colors=UiColors::forSurface(lightSurface);dialog->setPalette(colors.palette(dialog->palette()));
    dialog->setStyleSheet(QString(
        "QDialog#cliPreferences{background:transparent;} QWidget{color:%1;} QLabel{background:transparent;} QLineEdit,QComboBox{background:%4;border:1px solid %5;border-radius:7px;padding:5px 8px;min-height:22px;}"
        "QComboBox QAbstractItemView{background:%4;color:%1;selection-background-color:#397d73;selection-color:white;}"
        "QPushButton{color:%1;border:1px solid %5;border-radius:8px;padding:5px 10px;background:rgba(130,190,170,25);}"
        "QPushButton:hover{background:rgba(130,190,170,55);} QPushButton:focus,QComboBox:focus,QLineEdit:focus{border-color:%3;}"
        "QLabel#cliModelStatus{color:%1;font-size:11px;} QLabel#cliModelReference,QLabel#settingsNote{color:%2;font-size:11px;} QLabel[sliderValue=true]{color:%1;}"
        "QSlider:horizontal{min-height:26px;background:transparent;} QSlider::groove:horizontal{height:4px;background:rgba(140,170,185,70);border-radius:2px;}"
        "QSlider::sub-page:horizontal{background:%3;border-radius:2px;} QSlider::handle:horizontal{width:14px;margin:-5px 0;border-radius:7px;background:%1;border:1px solid %5;}"
        "QSlider::handle:horizontal:focus{border:2px solid %3;} QSlider:disabled{color:%2;}"
        "QScrollArea#cliSettingsScroll,QWidget#cliSettingsViewport,QWidget#cliSettingsFields{background:transparent;border:0;}")
        .arg(colors.text,colors.muted,colors.accent,colors.field,colors.border));
    auto *layout=new QVBoxLayout(dialog);auto *scroll=new QScrollArea(dialog);scroll->setObjectName("cliSettingsScroll");scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *scrollbar=scroll->verticalScrollBar();scrollbar->setObjectName("cliSettingsScrollBar");scrollbar->setAutoFillBackground(false);
    scrollbar->setStyleSheet(QString(
        "QScrollBar:vertical{background:transparent;border:0;width:8px;margin:2px 0;}"
        "QScrollBar::handle:vertical{background:rgba(145,175,185,100);min-height:30px;border:0;border-radius:3px;margin:0 1px;}"
        "QScrollBar::handle:vertical:hover{background:rgba(145,195,185,170);}"
        "QScrollBar::handle:vertical:pressed{background:%1;}"
        "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;width:0;border:0;background:transparent;}"
        "QScrollBar::up-arrow:vertical,QScrollBar::down-arrow:vertical{height:0;width:0;background:transparent;}"
        "QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:transparent;}").arg(colors.accent));
    auto *fields=new QWidget(scroll);fields->setObjectName("cliSettingsFields");fields->setAutoFillBackground(false);
    auto *form=new QFormLayout(fields);form->setVerticalSpacing(10);form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);scroll->setWidget(fields);
    scroll->viewport()->setObjectName("cliSettingsViewport");scroll->viewport()->setAutoFillBackground(false);layout->addWidget(scroll,1);
    auto number=[&](const QString &label,const QString &name,int value,int low,int high,const QString &suffix,int step=1){
        auto *row=new QWidget(fields);auto *line=new QHBoxLayout(row);line->setContentsMargins(0,0,0,0);line->setSpacing(10);
        auto *w=new QSlider(Qt::Horizontal,row);w->setObjectName(name);w->setRange(low,high);w->setSingleStep(step);w->setPageStep(step*5);w->setValue(value);w->setProperty("settingsSuffix",suffix);w->setAccessibleName(label);w->setFocusPolicy(Qt::StrongFocus);
        auto *readout=new QLabel(row);readout->setObjectName(name+"Value");readout->setProperty("sliderValue",true);readout->setMinimumWidth(66);readout->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        const auto update=[=](int v){readout->setText(name=="settingIdleStop"&&v==0?QString("不休眠"):QString::number(v)+suffix);w->setAccessibleDescription(readout->text());};
        connect(w,&QSlider::valueChanged,row,update);update(value);line->addWidget(w,1);line->addWidget(readout);form->addRow(label,row);return w;
    };
    auto choice=[&](const QString &label,const QString &name,const QList<QPair<QString,QString>> &items,const QString &current){
        auto *w=new QComboBox(fields);w->setObjectName(name);for(const auto &i:items)w->addItem(i.first,i.second);
        w->setCurrentIndex(qMax(0,w->findData(current)));form->addRow(label,w);return w;
    };
    QSettings entry(PetEntry::path(),QSettings::IniFormat);
    auto *entryMode=choice("入口模式","settingCornerEntry",{{"AI 小站","station"},{"AI 宠物","pet"}},entry.value("entry/mode","station").toString());
    auto *character=choice("宠物形象","settingPetCharacter",PetEntry::characters(),entry.value("entry/character","claude").toString());
    auto *idleMotion=new QCheckBox(fields);
    idleMotion->setObjectName("settingTaskbarPetIdleMotion");
    idleMotion->setChecked(entry.value(PetEntry::idleMotionKey,false).toBool());
    form->addRow("右侧宠物空闲动画",idleMotion);
    auto *petAssetStatus=new QLabel(fields);
    petAssetStatus->setObjectName("petAssetStatus");
    petAssetStatus->setWordWrap(true);
    petAssetStatus->setTextFormat(Qt::PlainText);
    petAssetStatus->setStyleSheet(QString("color:%1;").arg(colors.muted));
    form->addRow(QString(),petAssetStatus);
    character->setEnabled(entryMode->currentData()=="pet");
    idleMotion->setEnabled(character->isEnabled());
    const auto updatePetAssetStatus=[entryMode,character,petAssetStatus] {
        const bool pet=entryMode->currentData()=="pet";
        const QString id=character->currentData().toString();
        if(pet&&PetEntry::icon(id).isEmpty()) {
            petAssetStatus->setText(QString("未检测到「%1」头像素材（~/.local/share/kylin-ai-pets/%2/avatar.png），任务栏将暂时回退为默认 AI 小球。").arg(PetEntry::label(id),id));
            petAssetStatus->show();
        } else {
            petAssetStatus->clear();
            petAssetStatus->hide();
        }
    };
    updatePetAssetStatus();
    connect(idleMotion,&QCheckBox::toggled,dialog,[](bool on){
        QSettings saved(PetEntry::path(),QSettings::IniFormat);
        saved.setValue(PetEntry::idleMotionKey,on);saved.sync();
    });
    const auto saveEntry=[this,entryMode,character,idleMotion,updatePetAssetStatus] {
        const bool pet=entryMode->currentData()=="pet";
        character->setEnabled(pet);
        idleMotion->setEnabled(pet);
        updatePetAssetStatus();
        QSettings saved(PetEntry::path(),QSettings::IniFormat);
        saved.setValue("entry/mode",entryMode->currentData());saved.setValue("entry/character",character->currentData());saved.sync();
        if(opened||!chatCharacter.isEmpty())setChatCharacter(PetEntry::activeCharacter(saved));
    };
    connect(entryMode,QOverload<int>::of(&QComboBox::activated),dialog,saveEntry);
    connect(character,QOverload<int>::of(&QComboBox::activated),dialog,saveEntry);
    auto draft=std::make_shared<Settings>(settings);
    auto *backendChoice=choice("AI 后台","settingBackend",{{"Codex","codex"},{"Claude Code","claude"},{"DeepSeek Harness","deepseek"},{"Command Code","commandcode-cli"},{"WorkBuddy Code","workbuddy"}},settings.backend);
    // What the selected backend can do, and whether its program is installed.
    auto *capability=new QLabel(fields);capability->setObjectName("backendCapability");capability->setWordWrap(true);capability->setTextFormat(Qt::PlainText);
    form->addRow(QString(),capability);
    auto *harnessRow=new QWidget(fields);auto *harnessButtons=new QHBoxLayout(harnessRow);harnessButtons->setContentsMargins(0,0,0,0);
    auto *dshCredentials=new QPushButton("配置阿里云 API Key…",harnessRow);dshCredentials->setObjectName("configureDshAliKey");
    auto *officialCredentials=new QPushButton("配置 DeepSeek 官方 API…",harnessRow);officialCredentials->setObjectName("configureDshOfficialKey");
    harnessButtons->addWidget(dshCredentials);harnessButtons->addWidget(officialCredentials);harnessButtons->addStretch();
    form->addRow("模型服务",harnessRow);
    auto *cmdEndpoint=new QPushButton("配置 API 地址与模型…",fields);
    cmdEndpoint->setObjectName("configureCommandCodeEndpoint");form->addRow("模型服务",cmdEndpoint);
    auto *replyDefault=choice("默认问答模式","settingDefaultReplyMode",{{"普通思考","normal"},{"快问快答","quick"}},settings.defaultReplyMode);
    replyDefault->setAccessibleName("默认问答模式");
    auto *replyHelp=new QLabel("默认模式下次启动生效。普通思考与快问快答分别保存模型配置和聊天上下文。",fields);
    replyHelp->setObjectName("replyModeHelp");replyHelp->setWordWrap(true);form->addRow(QString(),replyHelp);
    auto *modelRow=new QWidget(fields);auto *modelLayout=new QHBoxLayout(modelRow);modelLayout->setContentsMargins(0,0,0,0);modelLayout->setSpacing(6);
    auto *model=new QComboBox(modelRow);model->setObjectName("settingModel");model->setMinimumContentsLength(12);model->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);model->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    auto *refresh=new QPushButton("刷新",modelRow);refresh->setObjectName("refreshModels");modelLayout->addWidget(model,1);modelLayout->addWidget(refresh);form->addRow("模型版本",modelRow);
    auto *effort=number("思考强度","settingEffort",0,0,0,"");auto *effortLabel=fields->findChild<QLabel*>("settingEffortValue");
    auto *normalFast=new QCheckBox("启用 Fast",fields);normalFast->setObjectName("settingNormalFast");normalFast->setChecked(settings.normalFast);normalFast->setEnabled(false);form->addRow("普通 Fast 模式",normalFast);
    auto *sessionMode=choice("会话模式","settingSessionMode",{{"跟随会话配置",""}},settings.sessionMode);
    auto *modelStatus=new QLabel(fields);modelStatus->setObjectName("cliModelStatus");modelStatus->setWordWrap(true);form->addRow(QString(),modelStatus);
    auto *modelReference=new QLabel(fields);modelReference->setObjectName("cliModelReference");modelReference->setWordWrap(true);modelReference->hide();form->addRow(QString(),modelReference);
    auto *quickModel=choice("快问快答模型","settingQuickModel",{{settings.quickModel,settings.quickModel}},settings.quickModel);
    quickModel->setMinimumContentsLength(12);quickModel->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    quickModel->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);quickModel->setEnabled(false);
    auto *quickEffort=number("快问思考强度","settingQuickEffort",0,0,0,"");auto *quickEffortLabel=fields->findChild<QLabel*>("settingQuickEffortValue");
    auto *quickFast=new QCheckBox("启用 Fast",fields);quickFast->setObjectName("settingQuickFast");quickFast->setChecked(settings.quickFast);quickFast->setEnabled(false);form->addRow("快问 Fast 模式",quickFast);
    auto *quickStatus=new QLabel(fields);quickStatus->setObjectName("quickModelStatus");quickStatus->setWordWrap(true);form->addRow(QString(),quickStatus);
    auto *width=number("窗口宽度","settingWidth",settings.width,360,1000," px",10);auto *height=number("窗口高度","settingHeight",settings.height,420,1400," px",10);
    auto *delay=number("失焦后收起","settingDelay",settings.hideDelay,200,3000," ms",50);
    auto *font=number("文字大小","settingFont",settings.fontSize,8,20," pt");
    auto *translation=new QComboBox(fields);
    translation->setObjectName("settingTranslationLanguage");
    translation->setEditable(true);
    translation->setInsertPolicy(QComboBox::NoInsert);
    translation->addItems({"简体中文","繁体中文","英语","日语","韩语","法语","德语","西班牙语",
                           "俄语","阿拉伯语","葡萄牙语","越南语","泰语"});
    translation->lineEdit()->setMaxLength(80);
    translation->lineEdit()->setPlaceholderText("搜索或输入自定义语言");
    translation->completer()->setCompletionMode(QCompleter::PopupCompletion);
    translation->completer()->setFilterMode(Qt::MatchContains);
    translation->setCurrentText(settings.translationLanguage);
    form->addRow("截图翻译语言",translation);
    auto *dictationNote=new QLabel("Codex 听写暂未接入。当前桌面客户端单次上限为 9 分 55 秒（26.928.21956 版本）。",fields);dictationNote->setObjectName("dictationAvailability");dictationNote->setWordWrap(true);form->addRow("语音听写",dictationNote);
    auto *directory=new QLineEdit(settings.directory,fields);directory->setObjectName("settingDirectory");form->addRow("工作目录",directory);
    auto *command=new QLineEdit(settings.command,fields);command->setObjectName("settingCommand");form->addRow("CLI 命令",command);
    auto *permissions=choice("执行权限","settingPermissions",{{"跟随 Codex 配置","config"},{"每次询问","ask"},{"工作目录内自动","workspace"},{"完全放开","full"}},settings.permissions);
    auto *limit=number("压缩提示","settingContextLimit",settings.contextLimitK,32,765," K",1);
    auto *idle=number("模型后台休眠","settingIdleStop",settings.idleStopMinutes,0,240," 分钟");
    auto *resident=new QCheckBox("登录时常驻，点击小球立即打开",fields);resident->setObjectName("settingResident");resident->setChecked(ResidentStartup::enabled());form->addRow("界面常驻",resident);
    auto *note=new QLabel("外观与日常选项会即时保存。后台切换、CLI 命令、工作目录和权限请编辑完成后点“应用”。\n每个后台分别保留聊天、草稿与会话。",dialog);note->setObjectName("settingsNote");note->setWordWrap(true);layout->addWidget(note);
    auto savedResident=std::make_shared<bool>(resident->isChecked());
    auto appliedTranslation=std::make_shared<QString>(settings.translationLanguage);
    auto immediateDirty=std::make_shared<bool>(false);
    auto applyingImmediate=std::make_shared<bool>(false);
    auto *previewTimer=new QTimer(dialog);previewTimer->setSingleShot(true);previewTimer->setInterval(40);
    auto *saveTimer=new QTimer(dialog);saveTimer->setSingleShot(true);saveTimer->setInterval(180);
    const auto collectImmediate=[=]{
        auto next=settings;
        next.width=width->value();next.height=height->value();next.hideDelay=delay->value();next.fontSize=font->value();
        next.translationLanguage=*appliedTranslation;next.contextLimitK=limit->value();next.idleStopMinutes=idle->value();next.residentOnLogin=resident->isChecked();next.defaultReplyMode=replyDefault->currentData().toString();next.normalize();return next;
    };
    const auto immediateEqual=[](const Settings &a,const Settings &b){
        return a.width==b.width&&a.height==b.height&&a.hideDelay==b.hideDelay&&
            a.fontSize==b.fontSize&&a.translationLanguage==b.translationLanguage&&a.contextLimitK==b.contextLimitK&&
            a.idleStopMinutes==b.idleStopMinutes&&a.residentOnLogin==b.residentOnLogin&&a.defaultReplyMode==b.defaultReplyMode;
    };
    const auto commitImmediate=[=](bool persist){
        if(*applyingImmediate)return;
        auto next=collectImmediate();
        const bool changed=!immediateEqual(next,settings);
        if(changed){*immediateDirty=true;applySettings(next);}
        if(!persist||(!*immediateDirty&&next.residentOnLogin==*savedResident))return;
        QString startupError;
        const bool startupChanged=next.residentOnLogin!=*savedResident;
        const bool startupOk=!startupChanged||ResidentStartup::save(next.residentOnLogin,&startupError);
        if(startupOk&&startupChanged)*savedResident=next.residentOnLogin;
        QString error;
        if(!next.save(&error))note->setText("已即时生效，但设置文件保存失败："+error);
        else if(!startupOk)note->setText("其他日常设置已即时保存；登录常驻保存失败："+startupError);
        else {note->setText("外观与日常设置已即时应用并保存。");*immediateDirty=false;}
    };
    const auto applyImmediate=[=]{
        if(*applyingImmediate)return;
        const auto next=collectImmediate();if(immediateEqual(next,settings)&&!*immediateDirty)return;
        *immediateDirty=true;
        const QList<QSlider*> liveSliders{width,height,delay,font,limit,idle};
        bool dragging=false;for(auto *slider:liveSliders)dragging|=slider->isSliderDown();
        if(dragging){if(!previewTimer->isActive())previewTimer->start();saveTimer->start();return;}
        previewTimer->stop();saveTimer->stop();commitImmediate(true);
    };
    connect(previewTimer,&QTimer::timeout,dialog,[=]{commitImmediate(false);});
    connect(saveTimer,&QTimer::timeout,dialog,[=]{commitImmediate(true);});
    for(auto *slider:QList<QSlider*>{width,height,delay,font,limit,idle})
        connect(slider,&QSlider::sliderReleased,dialog,[=]{previewTimer->stop();saveTimer->stop();commitImmediate(true);});

    struct Catalog {QJsonArray models;QString model,effort;bool ready=false;};auto catalog=std::make_shared<Catalog>();
    auto probe=std::make_shared<QPointer<AgentClient>>();
    const auto updateQuickOptions=[=](const QString &wanted){
        const auto entry=CodexOptions::model(catalog->models,quickModel->currentData().toString());
        const auto defaultEffort=entry.value("defaultReasoningEffort").toString();
        QStringList values{QString()};for(const auto &v:entry.value("supportedReasoningEfforts").toArray())values<<v.toObject().value("reasoningEffort").toString();
        const bool unsupported=!entry.isEmpty()&&!wanted.isEmpty()&&!values.contains(wanted);
        if(!wanted.isEmpty()&&!values.contains(wanted))values<<wanted;
        const QSignalBlocker blocker(quickEffort);quickEffort->setProperty("efforts",values);quickEffort->setProperty("defaultEffort",defaultEffort);
        quickEffort->setRange(0,values.size()-1);quickEffort->setValue(qMax(0,values.indexOf(wanted)));quickEffort->setEnabled(catalog->ready&&values.size()>1);
        auto labels=values;labels[0]=defaultEffort.isEmpty()?QString("模型默认"):QString("默认 ")+defaultEffort;
        if(unsupported)labels[values.indexOf(wanted)]+="（不支持）";
        quickEffort->setProperty("settingsValueLabels",labels);quickEffortLabel->setText(labels.value(quickEffort->value()));
        const bool fastSupported=!CodexOptions::fastTier(entry).isEmpty();
        quickFast->setEnabled(catalog->ready&&(fastSupported||quickFast->isChecked()));
        quickStatus->setText(!catalog->ready?QString("正在读取快问模型选项…"):
            (fastSupported?QString("独立保存，下一条快问消息生效。Fast 会增加额度消耗，不保证网络和工具等待同步缩短。"):
            QString("独立保存，下一条快问消息生效。此模型目录未提供 Fast；如已开启，请关闭后发送。")));
    };
    const auto saveQuick=[=]{
        if(!catalog->ready||draft->backend!="codex")return;
        auto next=settings;next.quickModel=quickModel->currentData().toString();next.quickReasoningEffort=quickEffort->property("efforts").toStringList().value(quickEffort->value());next.quickFast=quickFast->isChecked();
        draft->quickModel=next.quickModel;draft->quickReasoningEffort=next.quickReasoningEffort;draft->quickFast=next.quickFast;
        if(settings.backend!="codex"){updateQuickOptions(next.quickReasoningEffort);quickStatus->setText("点击应用切换到 Codex 后，快问配置生效。");return;}
        QString error;if(!next.save(&error)){quickStatus->setText("快问配置保存失败："+error);return;}
        applySettings(next);updateQuickOptions(next.quickReasoningEffort);
    };
    connect(quickModel,QOverload<int>::of(&QComboBox::activated),dialog,[=]{
        const auto entry=CodexOptions::model(catalog->models,quickModel->currentData().toString());bool supported=false;
        for(const auto &v:entry.value("supportedReasoningEfforts").toArray())supported|=v.toObject().value("reasoningEffort").toString()==draft->quickReasoningEffort;
        updateQuickOptions(supported?draft->quickReasoningEffort:QString());saveQuick();
    });
    connect(quickEffort,&QSlider::valueChanged,dialog,[=]{saveQuick();});
    connect(quickFast,&QCheckBox::toggled,dialog,[=]{saveQuick();});
    const auto modelLabel=[=](const QString &id){
        if(draft->backend=="deepseek"){
            const auto pair=QJsonDocument::fromJson(id.toUtf8()).array();
            if(pair.size()==2&&pair.at(1).isString())return pair.at(1).toString();
        }
        return id;
    };
    const auto followText=[=]{return draft->backend=="codex"?QString("跟随 Codex 配置"):QString("跟随会话配置");};
    auto updateEfforts=[=](const QString &wanted){
        QString selected=model->currentData().toString();const bool follow=selected.isEmpty();if(follow)selected=catalog->model;
        QJsonObject entry;
        for(const auto &v:catalog->models){const auto m=v.toObject();if(m.value("model").toString()==selected){entry=m;break;}if(selected.isEmpty()&&m.value("isDefault").toBool())entry=m;}
        QString defaultEffort=follow&&!catalog->effort.isEmpty()?catalog->effort:entry.value("defaultReasoningEffort").toString();
        QStringList values{QString()};for(const auto &v:entry.value("supportedReasoningEfforts").toArray())values<<v.toObject().value("reasoningEffort").toString();
        if(entry.isEmpty()&&!wanted.isEmpty())values<<wanted;
        const QSignalBlocker block(effort);effort->setProperty("efforts",values);effort->setProperty("defaultEffort",defaultEffort);effort->setRange(0,values.size()-1);
        effort->setValue(qMax(0,values.indexOf(wanted)));effort->setEnabled(values.size()>1);
        QStringList labels=values;labels[0]=defaultEffort.isEmpty()?"跟随":"默认 "+defaultEffort;effort->setProperty("settingsValueLabels",labels);
        effortLabel->setText(effort->value()==0?(defaultEffort.isEmpty()?"跟随":"默认 "+defaultEffort):values[effort->value()]);
    };
    const auto collectSelection=[=]{
        draft->command=command->text();draft->directory=directory->text();draft->model=model->currentData().toString();
        draft->reasoningEffort=effort->property("efforts").toStringList().value(effort->value());
        draft->sessionMode=sessionMode->currentData().toString();draft->permissions=permissions->currentData().toString();
        draft->normalFast=normalFast->isChecked();
    };
    const auto updateModelStatus=[=]{
        if(!catalog->ready)return;
        const QString selected=model->currentData().toString();QString name=model->currentText();
        if(selected.isEmpty()) {
            name=catalog->model;
            for(const auto &v:catalog->models){const auto entry=v.toObject();if(entry.value("model").toString()==catalog->model){name=entry.value("displayName").toString(catalog->model);break;}}
        }
        if(name.isEmpty())name="自动选择模型";
        QString strength=effort->property("efforts").toStringList().value(effort->value());
        if(strength.isEmpty())strength=effort->property("defaultEffort").toString();
        const QString scope=draft->backend=="codex"?QString("普通思考："):(draft->backend==settings.backend?QString("下一条消息："):QString("切换后使用："));
        const auto selectedId=selected.isEmpty()?catalog->model:selected;
        const bool fastSupported=!CodexOptions::fastTier(CodexOptions::model(catalog->models,selectedId)).isEmpty();
        normalFast->setEnabled(draft->backend=="codex"&&(fastSupported||normalFast->isChecked()));
        modelStatus->setText(scope+name+" · "+(strength.isEmpty()?QString("自动强度"):strength)+(draft->backend==settings.backend?QString():"（待应用）")+
            (draft->backend=="codex"&&normalFast->isChecked()?(fastSupported?QString(" · Fast"):QString(" · 目录未提供 Fast，请关闭后发送")):QString()));
        modelReference->setText((draft->backend=="codex"?QString("CLI 默认（仅供参考）："):QString("会话原配置（仅供参考）："))+
            (catalog->model.isEmpty()?QString("自动"):catalog->model)+(catalog->effort.isEmpty()?QString():" · "+catalog->effort));
        modelReference->show();
    };
    const auto saveModel=[=]{
        if(!catalog->ready)return;collectSelection();
        if(draft->backend!=settings.backend){updateModelStatus();return;}
        auto next=settings;next.model=draft->model;next.reasoningEffort=draft->reasoningEffort;next.sessionMode=draft->sessionMode;next.normalFast=draft->normalFast;
        QString error;if(!ResidentStartup::save(resident->isChecked(),&error)){note->setText("启动项保存失败："+error);return;}if(!next.save(&error)){modelStatus->setText("保存失败："+error);return;}
        applySettings(next);updateModelStatus();
    };
    connect(model,QOverload<int>::of(&QComboBox::activated),dialog,[=]{
        updateEfforts(draft->reasoningEffort);saveModel();
        if(draft->backend!="codex")refresh->click(); // Model-dependent ACP options.
    });
    connect(sessionMode,QOverload<int>::of(&QComboBox::activated),dialog,[=]{saveModel();});
    connect(normalFast,&QCheckBox::toggled,dialog,[=]{saveModel();});
    connect(effort,&QSlider::valueChanged,dialog,[=](int value){
        const auto values=effort->property("efforts").toStringList();
        effortLabel->setText(value==0?(effort->property("defaultEffort").toString().isEmpty()?"跟随":"默认 "+effort->property("defaultEffort").toString()):values.value(value));saveModel();
    });
    for(auto *slider:QList<QSlider*>{width,height,delay,font,limit,idle})
        connect(slider,&QSlider::valueChanged,dialog,[=]{applyImmediate();});
    connect(replyDefault,QOverload<int>::of(&QComboBox::activated),dialog,[=]{applyImmediate();});
    auto commitLanguage=[=]{
        QString value=translation->currentText().trimmed();
        if(value.isEmpty())value=Settings().translationLanguage;
        translation->setCurrentText(value);
        if(*appliedTranslation!=value){*appliedTranslation=value;applyImmediate();}
    };
    connect(translation,QOverload<int>::of(&QComboBox::activated),dialog,commitLanguage);
    connect(translation->lineEdit(),&QLineEdit::editingFinished,dialog,commitLanguage);
    connect(resident,&QCheckBox::toggled,dialog,[=]{applyImmediate();});
    const auto resetBackend=[=]{
        modelReference->hide();
        refresh->setEnabled(true);model->setEnabled(true);
        catalog->ready=false;catalog->models={};catalog->model.clear();catalog->effort.clear();
        {const QSignalBlocker block(model);model->clear();model->addItem(followText(),QString());if(!draft->model.isEmpty())model->addItem(draft->model,draft->model);model->setCurrentIndex(qMax(0,model->findData(draft->model)));}
        command->setText(draft->command);directory->setText(draft->directory);permissions->setCurrentIndex(qMax(0,permissions->findData(draft->permissions)));
        const bool codex=draft->backend=="codex";permissions->setVisible(codex);form->labelForField(permissions)->setVisible(codex);
        normalFast->setVisible(codex);form->labelForField(normalFast)->setVisible(codex);normalFast->setEnabled(false);
        replyDefault->setVisible(codex);form->labelForField(replyDefault)->setVisible(codex);replyHelp->setVisible(codex);
        for(auto *w:QList<QWidget*>{quickModel,quickEffort->parentWidget(),quickFast}){w->setVisible(codex);form->labelForField(w)->setVisible(codex);}
        quickStatus->setVisible(codex);quickModel->setEnabled(false);quickEffort->setEnabled(false);quickFast->setEnabled(false);
        if(auto *caption=qobject_cast<QLabel*>(form->labelForField(modelRow)))caption->setText(codex?"普通思考模型":"模型版本");
        if(auto *caption=qobject_cast<QLabel*>(form->labelForField(effort->parentWidget())))caption->setText(codex?"普通思考强度":"思考强度");
        sessionMode->setVisible(!codex);form->labelForField(sessionMode)->setVisible(!codex);
        cmdEndpoint->setVisible(draft->backend=="commandcode-cli");form->labelForField(cmdEndpoint)->setVisible(draft->backend=="commandcode-cli");
        harnessRow->setVisible(draft->backend=="deepseek");form->labelForField(harnessRow)->setVisible(draft->backend=="deepseek");
        {const QSignalBlocker block(sessionMode);sessionMode->clear();sessionMode->addItem("跟随会话配置",QString());if(!draft->sessionMode.isEmpty())sessionMode->addItem(draft->sessionMode,draft->sessionMode);sessionMode->setCurrentIndex(qMax(0,sessionMode->findData(draft->sessionMode)));}
        updateEfforts(draft->reasoningEffort);
        updateQuickOptions(draft->quickReasoningEffort);
    };
    connect(refresh,&QPushButton::clicked,dialog,[=]{
        if(!Settings::splitCommandArgs(command->text(),nullptr)){modelStatus->setText(Settings::invalidCommandMessage());return;}
        if(!QDir(directory->text()).exists()){modelStatus->setText("请先填写存在的工作目录。");return;}
        if(*probe){(*probe)->disconnect(dialog);(*probe)->stop();(*probe)->deleteLater();}
        collectSelection();auto config=*draft;config.directory=directory->text();config.normalize();
        auto *current=createAgentClient(config,dialog);*probe=current;
        catalog->ready=false;modelReference->hide();model->setEnabled(false);effort->setEnabled(false);refresh->setEnabled(false);modelStatus->setText("正在读取 "+config.cliName+" 配置…");
        quickModel->setEnabled(false);quickEffort->setEnabled(false);quickFast->setEnabled(false);normalFast->setEnabled(false);
        connect(current,&AgentClient::modesReady,dialog,[=](const QJsonArray &modes,const QString &currentMode){
            if(*probe!=current)return;const QSignalBlocker block(sessionMode);sessionMode->clear();sessionMode->addItem(currentMode.isEmpty()?"跟随会话配置":"跟随会话 · "+currentMode,QString());
            for(const auto &v:modes){const auto o=v.toObject();sessionMode->addItem(o.value("name").toString(o.value("id").toString()),o.value("id").toString());}
            if(!draft->sessionMode.isEmpty()&&sessionMode->findData(draft->sessionMode)<0)sessionMode->addItem(draft->sessionMode+"（当前配置）",draft->sessionMode);
            sessionMode->setCurrentIndex(qMax(0,sessionMode->findData(draft->sessionMode)));sessionMode->setEnabled(!modes.isEmpty()||!draft->sessionMode.isEmpty());
            const bool visible=!modes.isEmpty()||!draft->sessionMode.isEmpty();sessionMode->setVisible(visible);form->labelForField(sessionMode)->setVisible(visible);
        });
        connect(current,&AgentClient::modelsReady,dialog,[=](const QJsonArray &models,const QString &defaultModel,const QString &strength){
            if(*probe!=current)return;catalog->models=models;catalog->model=defaultModel;catalog->effort=strength;
            {const QSignalBlocker block(model);model->clear();model->addItem(followText()+(defaultModel.isEmpty()?QString():" · "+modelLabel(defaultModel)),QString());
                for(const auto &v:models){const auto m=v.toObject();const QString id=m.value("model").toString();if(id.isEmpty()||m.value("hidden").toBool())continue;model->addItem(m.value("displayName").toString(id),id);model->setItemData(model->count()-1,id,Qt::ToolTipRole);}
                if(!draft->model.isEmpty()&&model->findData(draft->model)<0)model->addItem(modelLabel(draft->model)+"（当前配置）",draft->model);
                model->setCurrentIndex(qMax(0,model->findData(draft->model)));}
            updateEfforts(draft->reasoningEffort);catalog->ready=true;model->setEnabled(true);refresh->setEnabled(true);
            if(draft->backend=="codex"){
                const QSignalBlocker blocker(quickModel);quickModel->clear();
                for(const auto &v:models){const auto m=v.toObject();const auto id=m.value("model").toString();if(!id.isEmpty()&&!m.value("hidden").toBool()){quickModel->addItem(m.value("displayName").toString(id),id);quickModel->setItemData(quickModel->count()-1,id,Qt::ToolTipRole);}}
                if(quickModel->findData(draft->quickModel)<0)quickModel->addItem(draft->quickModel+"（已保存）",draft->quickModel);
                quickModel->setCurrentIndex(quickModel->findData(draft->quickModel));quickModel->setEnabled(true);updateQuickOptions(draft->quickReasoningEffort);
            }
            updateModelStatus();
        });
        connect(current,&AgentClient::modelsFailed,dialog,[=](const QString &error){if(*probe!=current)return;modelStatus->setText("读取失败："+error.left(220));refresh->setEnabled(true);model->setEnabled(true);});
        current->discoverModels();
    });
    auto loginCheck=std::make_shared<int>(0);
    const auto updateCapability=[=]{
        const QString id=draft->backend;
        const int ticket=++*loginCheck;
        QStringList commandArgs;
        if(!Settings::splitCommandArgs(command->text(),&commandArgs)){
            capability->setText(Settings::invalidCommandMessage());return;
        }
        const QString program=commandArgs.takeFirst();
        QStringList dirs=qEnvironmentVariable("PATH").split(':',QString::SkipEmptyParts);dirs.prepend(QDir::homePath()+"/.local/bin");
        const QFileInfo executable(QDir(directory->text()).absoluteFilePath(program));
        const QString found=program.contains('/')
            ? (executable.isFile()&&executable.isExecutable()?executable.absoluteFilePath():QString())
            : QStandardPaths::findExecutable(program,dirs);
        const QString name=Settings::backendName(id);
        const QString install=id=="codex"?QString("npm i -g @openai/codex"):id=="claude"?QString("安装 Claude Code 和 @agentclientprotocol/claude-agent-acp"):id=="qwen"?QString("npm i -g @qwen-code/qwen-code"):id=="commandcode-cli"?QString("npm i -g command-code（需要 Node 22 以上）"):id=="workbuddy"?QString("npm i -g @tencent-ai/codebuddy-code"):QString("按 DeepSeek Harness 的说明安装 dsh");
        QString text="需要在本机安装 "+name+" 命令行。可读写本机文件、运行命令："+(id=="codex"?QString("受“执行权限”设置控制。"):QString("每次操作前在小站里请你确认。"));
        if(found.isEmpty())text+="\n未找到命令 "+(program.isEmpty()?Settings::defaultCommand(id):program)+"，当前不可用。安装方法："+install+"。";
        else text+="\n已找到："+found;
        if (id == "claude") {
            text = "Claude Code 使用本机 CLI 的模型与凭据，工具请求按所选会话模式处理。";
            text += found.isEmpty() ? "\n找不到适配器启动命令。" + install : "\n适配器启动命令：" + found;
        }
        if(id=="workbuddy") {
            text = "WorkBuddy Code 使用官方 CLI 的登录态和工具权限。小站会显示 CLI 发来的审批，不会自动放行。";
            text += found.isEmpty() ? "\n未找到启动命令。安装方法：" + install : "\n已找到：" + found;
            text += "\n首次使用请在终端运行 codebuddy 登录；无需向小站提供密钥。";
        }
        if(id=="commandcode-cli"&&!found.isEmpty())text+="\n首次使用请在终端运行 cmd login 登录（小站不代为登录）。";
        capability->setText(text);
        if(id!="commandcode-cli"||found.isEmpty())return;
        // Login state is only known to the CLI itself; ask it without blocking.
        auto *status=new QProcess(capability);
        connect(status,QOverload<int,QProcess::ExitStatus>::of(&QProcess::finished),capability,[=]{
            status->deleteLater();if(ticket!=*loginCheck||draft->backend!="commandcode-cli")return;
            const QString out=QString::fromUtf8(status->readAllStandardOutput()+status->readAllStandardError());
            if(out.contains("Not authenticated",Qt::CaseInsensitive))capability->setText(capability->text().replace("首次使用请在终端运行 cmd login 登录（小站不代为登录）。","尚未登录：请在终端运行 cmd login 登录后再使用（小站不代为登录）。"));
            else if(out.contains("Authenticated",Qt::CaseInsensitive)||out.contains("Logged in",Qt::CaseInsensitive))capability->setText(capability->text().replace("首次使用请在终端运行 cmd login 登录（小站不代为登录）。","已登录 Command Code。"));
        });
        QTimer::singleShot(6000,status,[status]{if(status->state()!=QProcess::NotRunning)status->kill();});
        auto env=QProcessEnvironment::systemEnvironment();env.insert("PATH",QDir::homePath()+"/.local/bin:"+env.value("PATH"));env.insert("NO_COLOR","1");
        status->setProcessEnvironment(env);status->setWorkingDirectory(directory->text());
        commandArgs << "status";status->start(found,commandArgs);
    };
    connect(command,&QLineEdit::editingFinished,dialog,[=]{updateCapability();});
    connect(backendChoice,QOverload<int>::of(&QComboBox::activated),dialog,[=]{
        collectSelection();draft->selectBackend(backendChoice->currentData().toString());resetBackend();updateCapability();refresh->click();
    });
    auto saveProviderModel=[=](const QString &id,const QString &selected){
        if(selected.isEmpty())return false;
        auto next=settings;
        if(next.backend==id)next.model=selected;
        else {
            auto profile=next.backendProfiles.value(id).toObject();
            profile["model"]=selected;next.backendProfiles[id]=profile;
        }
        QString error;if(!next.save(&error))return false;
        applySettings(next);draft->model=selected;
        if(settings.backend==id)
            if(auto *acp=qobject_cast<AcpClient*>(backend))acp->providerSettingsChanged();
        if(auto *lookup=probe->data()){lookup->disconnect(dialog);lookup->stop();lookup->deleteLater();*probe=nullptr;}
        refresh->setEnabled(true);
        if(model->findData(selected)<0)model->addItem(modelLabel(selected),selected);
        model->setCurrentIndex(model->findData(selected));refresh->click();
        return true;
    };
    auto configureHarness=[=](DshService service){
        showDshCredentials(dialog,service,[=](const QString &selected){return saveProviderModel("deepseek",selected);});
    };
    connect(dshCredentials,&QPushButton::clicked,dialog,[=]{configureHarness(DshService::Aliyun);});
    connect(officialCredentials,&QPushButton::clicked,dialog,[=]{configureHarness(DshService::Official);});
    connect(cmdEndpoint,&QPushButton::clicked,dialog,[=]{
        showCommandCodeEndpoint(dialog,draft->model,[=](const QString &chosen){return saveProviderModel("commandcode-cli",chosen);});
    });
    resetBackend();updateCapability();
    auto *restoreDefaults=new QPushButton("恢复外观与日常设置默认值",dialog);restoreDefaults->setObjectName("restoreAppearanceDefaults");layout->addWidget(restoreDefaults,0,Qt::AlignLeft);
    connect(restoreDefaults,&QPushButton::clicked,dialog,[=]{
        const Settings defaults;
        previewTimer->stop();saveTimer->stop();
        *applyingImmediate=true;
        width->setValue(defaults.width);height->setValue(defaults.height);
        delay->setValue(defaults.hideDelay);
        font->setValue(defaults.fontSize);translation->setCurrentText(defaults.translationLanguage);*appliedTranslation=defaults.translationLanguage;limit->setValue(defaults.contextLimitK);idle->setValue(defaults.idleStopMinutes);
        resident->setChecked(defaults.residentOnLogin);
        *applyingImmediate=false;applyImmediate();
    });
    auto *clear=new QPushButton("清空聊天记录并开始新对话…",dialog);clear->setObjectName("clearConversation");layout->addWidget(clear,0,Qt::AlignLeft);
    connect(clear,&QPushButton::clicked,dialog,[this,dialog,note]{
        const bool hidden=!dialog->isVisible();
        if(hidden){dialog->show();dialog->raise();dialog->activateWindow();}
        const QString mode=settings.backend=="codex"?(quickReply?QString(" · 快问快答"):QString(" · 普通思考")):QString();
        const auto answer=LiquidDialog::question(dialog,"清空对话","清空 "+settings.cliName+mode+" 的聊天记录和附图，并开始新对话？\n此操作无法撤销。");
        if(hidden)dialog->hide();
        if(answer!=QMessageBox::Yes)return;
        clearConversation();note->setText("已清空。下一条消息会开始新的对话。");
    });
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Apply|QDialogButtonBox::Close,dialog);buttons->button(QDialogButtonBox::Apply)->setText("应用");buttons->button(QDialogButtonBox::Close)->setText("关闭");layout->addWidget(buttons);
    auto *applyBackend=buttons->button(QDialogButtonBox::Apply);
    applyBackend->setObjectName("applyBackendSettings");
    applyBackend->setText("应用连接设置");
    dialog->setProperty("settingsCommit","applyBackendSettings");
    const auto updatePending=[=]{
        const bool pending=backendChoice->currentData().toString()!=settings.backend ||
            command->text()!=settings.command || directory->text()!=settings.directory ||
            permissions->currentData().toString()!=settings.permissions;
        dialog->setProperty("settingsDirty",pending);
        dialog->setProperty("settingsIssue",QString());
    };
    connect(backendChoice,QOverload<int>::of(&QComboBox::currentIndexChanged),dialog,updatePending);
    connect(permissions,QOverload<int>::of(&QComboBox::currentIndexChanged),dialog,updatePending);
    connect(command,&QLineEdit::textChanged,dialog,updatePending);
    connect(directory,&QLineEdit::textChanged,dialog,updatePending);
    const auto applyError=[=](const QString &text){note->setText(text);dialog->setProperty("settingsIssue",text);};
    connect(buttons->button(QDialogButtonBox::Apply),&QPushButton::clicked,dialog,[=]{
        if(!Settings::splitCommandArgs(command->text(),nullptr)){applyError(Settings::invalidCommandMessage());return;}
        if(!QDir(directory->text()).exists()){applyError("请填写存在的工作目录。");return;}
        if(draft->backend!=settings.backend&&backend->busy()){applyError("请先停止当前回复再切换后台。");return;}
        collectSelection();auto next=*draft;next.width=width->value();next.height=height->value();next.residentOnLogin=resident->isChecked();next.hideDelay=delay->value();next.fontSize=font->value();
        next.translationLanguage=translation->currentText();next.directory=directory->text();next.command=command->text();next.permissions=permissions->currentData().toString();next.contextLimitK=limit->value();next.idleStopMinutes=idle->value();next.defaultReplyMode=replyDefault->currentData().toString();next.normalize();
        if(backend->busy()&&(next.backend!=settings.backend||next.command!=settings.command||next.directory!=settings.directory||next.permissions!=settings.permissions)){applyError("请先停止当前回复，再更改后台、命令、目录或权限。");return;}
        QString error;if(!ResidentStartup::save(resident->isChecked(),&error)){applyError("启动项保存失败："+error);return;}if(!next.save(&error)){applyError("保存失败："+error);return;}
        previewTimer->stop();saveTimer->stop();*immediateDirty=false;*savedResident=resident->isChecked();*appliedTranslation=next.translationLanguage;
        applySettings(next);updateModelStatus();updatePending();note->setText("连接设置已应用。");
    });
    connect(buttons->button(QDialogButtonBox::Close),&QPushButton::clicked,dialog,&QDialog::close);
    for(auto *surface:QList<QWidget*>{fields,scroll->viewport()}) {
        QPalette palette=surface->palette();palette.setColor(QPalette::Window,Qt::transparent);palette.setColor(QPalette::Base,Qt::transparent);surface->setPalette(palette);
        surface->setAutoFillBackground(false);
    }
    const QList<QPair<QString,QString>> help{
        {"settingTranslationLanguage","选择或输入目标语言，确认后即时保存。点击翻译后立即处理截图，不会发送已有草稿。"},
        {"settingResident","只保持界面常驻并预热背景；不会提前连接模型。模型后台休眠不关闭窗口进程。"},
        {"settingBackend","选择 CLI 后台；每个后台分别保留聊天和草稿，点击应用后切换。"},
        {"settingDefaultReplyMode","选择下次启动时使用快问快答还是普通思考；即时保存，不打断当前对话。两种模式分别保存模型配置和上下文。"},
        {"settingQuickModel","模型和可用强度来自当前 Codex，修改从该模式的下一条消息生效。"},
        {"settingQuickEffort","此模式独立保存思考强度，可选档位随模型变化。"},
        {"settingQuickFast","仅对本模式请求 Fast；关闭时使用标准速度。Fast 可能增加额度消耗，实际可用性和速度由服务端决定。"},
        {"settingNormalFast","仅对本模式请求 Fast；关闭时使用标准速度。Fast 可能增加额度消耗，实际可用性和速度由服务端决定。"},
        {"settingModel","模型和可用强度来自当前 CLI，修改从该模式的下一条消息生效。"},
        {"settingSessionMode","仅显示 CLI 提供的模式；授权范围由该后台决定。"},
        {"settingEffort","此模式独立保存思考强度，可选档位随模型变化。"},
        {"settingWidth","调整聊天窗口的宽度。"},{"settingHeight","调整聊天窗口的高度。"},
        {"settingDelay","失去焦点后等待多久收起；固定展开时不收起。"},
        {"settingFont","调整聊天正文和输入区的字号。"},{"settingDirectory","CLI 的工作目录；下次连接时生效。"},
        {"settingCommand","填写 CLI 程序及必要参数；协议参数由小站添加。"},
        {"settingPermissions","决定运行命令和修改文件时使用的权限。"},
        {"settingContextLimit","达到所设用量时提醒压缩；最高 765K。"},
        {"settingIdleStop","空闲多久后关闭所选后台；0 为不休眠。"}
    };
    const auto describe=[](QWidget *widget,const QString &title,const QString &body){
        widget->setProperty("settingsHelp",title.isEmpty()?body.toHtmlEscaped():QString("<b>%1</b><br>%2").arg(title.toHtmlEscaped(),body.toHtmlEscaped()));
        widget->setToolTip(body);widget->setToolTipDuration(5000);
    };
    for(const auto &item:help)if(auto *control=dialog->findChild<QWidget*>(item.first)) {
        QWidget *field=control;auto *label=form->labelForField(field);
        if(!label){field=control->parentWidget();label=form->labelForField(field);}
        const QString title=qobject_cast<QLabel*>(label)?qobject_cast<QLabel*>(label)->text():control->accessibleName();
        describe(field,title,item.second);if(label)describe(label,title,item.second);
    }
    describe(refresh,"刷新模型","读取 CLI 模型和可用强度；ACP 会创建临时会话，不发送消息。");
    describe(clear,"开始新对话","清空聊天记录和附图；操作前会再次确认。");
    describe(restoreDefaults,"恢复默认","恢复 AI 小站外观与日常选项的程序默认值，并立即保存。保留账号配置、后台、命令、工作目录、权限、模型选择和全部聊天记录。");
    describe(applyBackend,"应用连接设置","应用所选后台、CLI 命令、工作目录与执行权限。窗口宽高和字号即时保存。");
    describe(buttons->button(QDialogButtonBox::Close),"关闭","关闭设置，保留已应用的选项。");
    for(const auto &item:QList<QPair<QString,QString>>{{"liquidDialogClose","关闭设置"},{"liquidDialogMinimize","最小化设置"},{"liquidDialogTitle","拖动标题栏可移动设置窗。"}})
        if(auto *widget=dialog->findChild<QWidget*>(item.first))describe(widget,"",item.second);
    new SettingsHelp(dialog);
    updatePending();
    dialog->setGeometry(preferencesGeometry(dialog->size()));applyStationWindowIdentity(dialog);if(!LquiSettings::buildingForm()){dialog->show();dialog->raise();dialog->activateWindow();}QTimer::singleShot(0,refresh,&QPushButton::click);
}

QWidget *Drawer::settingsBridgeRoot(){Preferences();return preferences.data();}
