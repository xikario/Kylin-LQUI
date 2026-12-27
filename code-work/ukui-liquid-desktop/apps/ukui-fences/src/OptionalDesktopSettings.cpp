#include "OptionalDesktopSettings.h"
#include "DesktopCanvas.h"
#include "DesktopWidgets.h"
#include "WeatherClock.h"
#include "ForecastCity.h"
#include "../../ukui-metrics-topbar/src/StripFace.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QFontDatabase>
#include <QRegularExpressionValidator>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QScreen>
#include <QStandardPaths>
#include <QTimer>
#include <memory>

namespace {
QLabel *preview(QFormLayout *form,const QString &name){
    auto *label=new QLabel;label->setAlignment(Qt::AlignCenter);label->setObjectName("componentSample");
    label->setAccessibleName(name);label->setProperty("settingsPreviewRole","component");
    label->setProperty("settingsUiComponent","preview");label->setProperty("settingsPreviewAlt",name+" · 示例");
    form->addRow(label);return label;
}
QCheckBox *check(QFormLayout *form,const QString &id,const QString &label,bool on){
    auto *w=new QCheckBox(label);w->setObjectName(id);w->setAccessibleName(label);w->setChecked(on);form->addRow(w);return w;
}
QPushButton *commit(QFormLayout *form,const QString &id){
    auto *apply=new QPushButton("应用");apply->setObjectName(id);form->addRow(apply);return apply;
}
QString binary(){
    const QString local=QDir::homePath()+"/.local/bin/liquid-topbar";
    return QFileInfo(local).isExecutable()?local:QStandardPaths::findExecutable("liquid-topbar");
}
QString autoPath(){return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)+"/autostart/kylin-lqui-resource-bar.desktop";}
bool startup(bool on,const QString &bin){
    QFile old(autoPath());
    if(old.exists()){
        if(!old.open(QIODevice::ReadOnly)||!old.readAll().contains("X-Kylin-LQUI-ResourceBar=true"))return false;
        old.close();if(!on)return old.remove();
    }else if(!on)return true;
    QString path=bin;path.replace("\\","\\\\");path.replace("\"","\\\"");path.replace("`","\\`");path.replace("$","\\$");path.replace("%","%%");
    const QByteArray data=("[Desktop Entry]\nType=Application\nName=Kylin-LQUI 顶部资源条\nExec=\""+path+"\"\nOnlyShowIn=UKUI;\nX-Kylin-LQUI-ResourceBar=true\n").toUtf8();
    if(!QDir().mkpath(QFileInfo(autoPath()).absolutePath()))return false;
    QSaveFile file(autoPath());return file.open(QIODevice::WriteOnly)&&file.write(data)==data.size()&&file.commit();
}
const QString service="org.kylin.Lqui.ResourceBar";
bool running(){auto *iface=QDBusConnection::sessionBus().interface();return iface&&iface->isServiceRegistered(service).value();}
bool activate(const StripOptions &o,const QString &bin){
    if(running()){
        auto m=QDBusMessage::createMethodCall(service,"/ResourceBar",service,o.enabled?"Reload":"Quit");
        m.setAutoStartService(false);
        return QDBusConnection::sessionBus().call(m,QDBus::Block,800).type()!=QDBusMessage::ErrorMessage;
    }
    return !o.enabled||QProcess::startDetached(bin,QStringList{});
}
}

QWidget *clockStyleSettings(DesktopCanvas *canvas,QWidget *parent){
    auto *page=new QWidget(parent);auto *form=new QFormLayout(page);page->setProperty("settingsManagesDraft",true);
    auto baseline=std::make_shared<ClockStyle>(ClockStyle::load());
    auto *kind=new QComboBox;kind->setObjectName("clockFaceStyle");kind->setAccessibleName("时钟样式");
    kind->addItems({"指针时钟","经典数字钟","十二小时钟","双格数字钟"});
    kind->setCurrentIndex(baseline->digital?1+int(baseline->digits):0);form->addRow("时钟样式",kind);
    auto *dates=new QComboBox;dates->setObjectName("clockDateMode");
    dates->addItems({"跟随日历（显示日历时隐藏）","公历与农历","仅公历","不显示日期"});
    dates->setCurrentIndex(baseline->dates);form->addRow("日期显示",dates);
    auto *weather=check(form,"clockWeather","显示天气",baseline->weather);
    auto *city=new QLineEdit(baseline->city);city->setObjectName("clockCity");city->setAccessibleName("天气城市");
    city->setMaxLength(80);city->setPlaceholderText("例如：南京");form->addRow("天气城市",city);
    auto *details=new QComboBox;
    details->setObjectName("clockWeatherDetails");
    details->addItems({"体感与湿度","风向与风速","明日气温","不显示"});
    details->setCurrentIndex(int(baseline->details));form->addRow("天气信息行",details);
    auto *station=new QLineEdit(baseline->station);
    station->setObjectName("clockForecastStation");station->setMaxLength(5);
    station->setPlaceholderText("自动匹配城市");form->addRow("预报站号（可选）",station);
    auto *note=new QLabel("双击天气打开该城市的中国气象网预报。同名地区可填“省份/城市”。卡片数据来自 wttr.in，每 30 分钟更新。");
    note->setWordWrap(true);form->addRow(note);
    auto *sample=preview(form,"时钟外观");auto *apply=commit(form,"clockStyleApply");
    auto draft=[=]{
        ClockStyle o{kind->currentIndex()>0,weather->isChecked(),city->text().trimmed()};
        o.digits=o.digital?ClockStyle::Digits(kind->currentIndex()-1):baseline->digits;
        o.dates=ClockStyle::Dates(dates->currentIndex());
        o.details=ClockStyle::Details(details->currentIndex());o.station=station->text().trimmed().toUpper();return o;
    };
    auto redraw=[=]{
        const auto o=draft();weather->setEnabled(o.digital);city->setEnabled(o.digital&&o.weather);
        details->setEnabled(city->isEnabled());station->setEnabled(city->isEnabled());
        ClockStyle example=o;if(example.city.isEmpty())example.city="示例城市";
        sample->setPixmap(ClockDesklet::preview(canvas,example));
        page->setProperty("settingsDirty",o.digits!=baseline->digits||o.dates!=baseline->dates||o.digital!=baseline->digital||o.weather!=baseline->weather||o.city!=baseline->city||o.details!=baseline->details||o.station!=baseline->station);
        page->setProperty("settingsIssue",QString());
    };
    // City typing only redraws the sample; the network belongs to a visible, applied clock.
    auto *debounce=new QTimer(page);debounce->setSingleShot(true);debounce->setInterval(60);
    QObject::connect(debounce,&QTimer::timeout,page,redraw);
    QObject::connect(canvas,&DesktopCanvas::calendarVisibilityChanged,page,redraw);
    QObject::connect(dates,QOverload<int>::of(&QComboBox::currentIndexChanged),page,redraw);
    QObject::connect(kind,QOverload<int>::of(&QComboBox::currentIndexChanged),page,redraw);
    QObject::connect(weather,&QCheckBox::toggled,page,redraw);
    QObject::connect(details,QOverload<int>::of(&QComboBox::currentIndexChanged),page,redraw);
    QObject::connect(station,&QLineEdit::textChanged,page,[=]{page->setProperty("settingsDirty",true);debounce->start();});
    QObject::connect(city,&QLineEdit::textChanged,page,[=]{station->clear();page->setProperty("settingsDirty",true);debounce->start();});
    QObject::connect(city,&QLineEdit::editingFinished,page,[=]{
        if(debounce->isActive()){debounce->stop();redraw();}
    });
    QObject::connect(apply,&QPushButton::clicked,page,[=]{
        const auto o=draft();if(o.digital&&o.weather&&o.city.isEmpty()){page->setProperty("settingsIssue","请先填写天气城市。");return;}
        if(o.digital&&o.weather&&!o.station.isEmpty()&&ForecastCity::forecastUrl(o.station).isEmpty()){
            page->setProperty("settingsIssue","请填写有效的五位气象站号，或留空自动匹配。");return;
        }
        auto *clock=canvas->findChild<ClockDesklet*>();
        if(clock && o.digital!=baseline->digital)clock->savePlacement();
        if(!o.save()){page->setProperty("settingsIssue","未能保存时钟设置。");return;}
        if(clock)clock->reloadStyle();
        *baseline=o;redraw();
    });
    redraw();return page;
}

QWidget *resourceBarSettings(DesktopCanvas *canvas,QWidget *parent){
    auto *page=new QWidget(parent);auto *form=new QFormLayout(page);page->setProperty("settingsManagesDraft",true);
    auto saved=std::make_shared<StripOptions>(StripOptions::load());
    auto *enabled=check(form,"resourceBarEnabled","启用顶部资源条并随登录启动",saved->enabled);
    auto *sample=preview(form,"资源顶栏外观");
    auto *position=new QComboBox;position->setObjectName("resourceBarAlign");position->addItems({"靠左","居中","靠右"});
    position->setCurrentIndex(saved->align);form->addRow("屏幕顶部位置",position);
    auto *screen=new QComboBox;screen->setObjectName("resourceBarScreen");screen->addItem("跟随主屏",QString());
    for(auto *s:qApp->screens())screen->addItem(s->name(),s->name());
    if(!saved->screen.isEmpty()&&screen->findData(saved->screen)<0)screen->addItem(saved->screen+"（未连接）",saved->screen);
    screen->setCurrentIndex(qMax(0,screen->findData(saved->screen)));form->addRow("显示屏",screen);
    auto *scale=new QComboBox;scale->setObjectName("resourceBarScale");
    for(int n:{80,100,120,140})scale->addItem(QString::number(n)+"%",n);
    scale->setCurrentIndex(qMax(0,scale->findData(saved->scale)));form->addRow("显示比例",scale);
    auto *finish=new QComboBox;finish->setObjectName("resourceBarMaterial");
    finish->addItems({"液态玻璃","磨砂玻璃","跟随 Dock"});finish->setCurrentIndex(saved->material);
    form->addRow("顶栏材质",finish);
    auto *font=new QComboBox;
    font->setObjectName("barFontFamily");font->addItem("系统默认",QString());
    static const auto families=QFontDatabase().families();
    for(const auto &name:families)font->addItem(name,name);
    if(!saved->fontFamily.isEmpty()&&font->findData(saved->fontFamily)<0)
        font->addItem(saved->fontFamily,saved->fontFamily);
    font->setCurrentIndex(qMax(0,font->findData(saved->fontFamily)));
    form->addRow("显示字体",font);
    auto *color=new QLineEdit(saved->textColor.name());
    color->setObjectName("barTextColor");color->setAccessibleName("文字颜色");
    color->setPlaceholderText("#F5F8FA");color->setMaxLength(7);
    color->setValidator(new QRegularExpressionValidator(QRegularExpression("#[A-Fa-f0-9]{6}"),color));
    form->addRow("文字颜色",color);
    auto *avoid=check(form,"barHideMaximized","最大化或全屏时隐藏",saved->hideMaximized);
    QVector<QPair<int,QCheckBox*>> items;
    const QVector<QPair<int,QString>> specs={{ResourceHub::Cpu,"CPU"},{ResourceHub::Gpu,"GPU"},{ResourceHub::Memory,"内存"},{ResourceHub::Thermal,"温度"},{ResourceHub::Network,"上下行网速"}};
    for(const auto &v:specs)items.append({v.first,check(form,"barMetric"+QString::number(v.first),v.second,saved->channels&v.first)});
    auto *apply=commit(form,"resourceBarApply");auto face=std::make_shared<StripFace>();
    auto draft=[=]{StripOptions o;o.enabled=enabled->isChecked();o.scale=scale->currentData().toInt();o.align=position->currentIndex();
        o.material=StripOptions::Material(finish->currentIndex());o.screen=screen->currentData().toString();o.fontFamily=font->currentData().toString();o.textColor=QColor(color->text());o.hideMaximized=avoid->isChecked();o.channels=0;
        for(const auto &v:items)if(v.second->isChecked())o.channels|=v.first;return o;};
    auto redraw=[=]{
        const auto o=draft();
        const auto &a=*saved;page->setProperty("settingsDirty",o.material!=a.material||o.enabled!=a.enabled||o.scale!=a.scale||o.align!=a.align||o.screen!=a.screen||o.channels!=a.channels||o.hideMaximized!=a.hideMaximized||o.fontFamily!=a.fontFamily||o.textColor!=a.textColor);
        page->setProperty("settingsIssue",QString());
        if(!color->hasAcceptableInput()){page->setProperty("settingsIssue","请输入六位十六进制颜色，例如 #F5F8FA。");return;}
        if(!o.channels){sample->setProperty("settingsPreviewGeometry",QRect());sample->setText("请选择至少一个指标");return;}
        const QSize sz=StripFace::size(o);const qreal dp=canvas->devicePixelRatioF();
        auto *target=qApp->primaryScreen();for(auto *s:qApp->screens())if(s->name()==o.screen)target=s;
        QRect area=target?target->geometry():QRect(0,0,1280,800);
        const auto bounds=StripFace::placement(o,area);
        sample->setProperty("settingsPreviewGeometry",bounds);
        const auto bg=canvas->wallpaperBackdrop(StripFace::backdropRect(bounds),dp);
        face->prepare(bg,sz,dp,o);QPixmap pic(qRound(sz.width()*dp),qRound(sz.height()*dp));pic.setDevicePixelRatio(dp);pic.fill(Qt::transparent);
        {QPainter p(&pic);face->paint(p,o,StripFace::example());}
        sample->setPixmap(pic);
    };
    for(auto *b:{enabled,avoid})QObject::connect(b,&QCheckBox::toggled,page,redraw);
    for(const auto &v:items)QObject::connect(v.second,&QCheckBox::toggled,page,redraw);
    QObject::connect(color,&QLineEdit::textChanged,page,redraw);
    for(auto *box:{position,screen,scale,font,finish})QObject::connect(box,QOverload<int>::of(&QComboBox::currentIndexChanged),page,redraw);
    QObject::connect(apply,&QPushButton::clicked,page,[=]{
        const auto o=draft();if(!color->hasAcceptableInput()){redraw();return;}
        const auto bin=binary();
        if(!o.channels || (o.enabled && bin.isEmpty())){page->setProperty("settingsIssue",o.channels?"未找到顶部资源条程序。":"请保留至少一个指标。");return;}
        const auto previous=*saved;
        if(!startup(o.enabled,bin)){page->setProperty("settingsIssue","无法更新资源条自己的登录项。");return;}
        auto rollback=[=]{
            previous.save();startup(previous.enabled,bin);activate(previous,bin);
            page->setProperty("settingsApplyBusy",false);page->setEnabled(true);
            page->setProperty("settingsIssue","资源条未能切换，已尝试恢复上次配置。");
        };
        if(!o.save()||!activate(o,bin)){rollback();return;}
        page->setProperty("settingsApplyBusy",true);page->setEnabled(false);
        auto *wait=new QTimer(page);wait->setInterval(120);auto tries=std::make_shared<int>(0);
        QObject::connect(wait,&QTimer::timeout,page,[=]{
            if(running()==o.enabled){wait->stop();wait->deleteLater();*saved=o;page->setEnabled(true);page->setProperty("settingsApplyBusy",false);redraw();}
            else if(++*tries>=35){wait->stop();wait->deleteLater();rollback();}
        });wait->start();
    });
    redraw();return page;
}
