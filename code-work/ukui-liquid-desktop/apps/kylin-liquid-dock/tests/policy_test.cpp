#include "EwmhProperty.h"
#include "EwmhWindowFilter.h"
#include "PinnedApps.h"
#include "TaskMerge.h"
#include "ReadableIcon.h"
#include "SniPolicy.h"
#include "SniPixmap.h"
#include "IcoImage.h"
#include "LayoutDiscard.h"
#include "DockGeometry.h"
#include "PanelStrutMath.h"
#include <QApplication>
#include <QBuffer>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QSettings>
#include <QTemporaryDir>
#include <QtEndian>
#include <QWidget>
#include <cstdio>
#include <cstring>

class SniPixmapSource final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "local.SniPixmap")
public:
    using QObject::QObject;
    QList<SniIconFrame> frames;
public slots:
    Q_SCRIPTABLE QDBusVariant Get() const
    {
        return QDBusVariant(QVariant::fromValue(frames));
    }
};

static int g_fails = 0;

static void check(bool cond, const char *label)
{
    if (cond) {
        std::printf("PASS %s\n", label);
        return;
    }
    std::fprintf(stderr, "FAIL %s\n", label);
    ++g_fails;
}

static QByteArray packWindows(const QVector<quint32> &ids)
{
    QByteArray bytes(ids.size() * 4, 0);
    if (!ids.isEmpty())
        std::memcpy(bytes.data(), ids.constData(), static_cast<size_t>(bytes.size()));
    return bytes;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);

    const QVector<quint32> clients{0x0a00001, 0x0a00002, 0x0a00003};
    const QByteArray payload = packWindows(clients);
    check(ewmhTypedProperty(kEwmhAtomCardinal, kEwmhAtomWindow, payload).isEmpty(),
          "CARDINAL request on WINDOW _NET_CLIENT_LIST is empty");
    check(ewmhReadWindowList(ewmhTypedProperty(kEwmhAtomWindow, kEwmhAtomWindow, payload), {}).size() == 3,
          "WINDOW request returns three client ids");
    check(ewmhReadWindowList({}, ewmhTypedProperty(kEwmhAtomAny, kEwmhAtomWindow, payload)).size() == 3,
          "ANY fallback recovers the client list");
    const QByteArray active = packWindows({0x0a00002});
    check(ewmhReadActiveWindow(ewmhTypedProperty(kEwmhAtomWindow, kEwmhAtomWindow, active), {}) == 0x0a00002,
          "WINDOW _NET_ACTIVE_WINDOW");
    check(ewmhReadActiveWindow(ewmhTypedProperty(kEwmhAtomCardinal, kEwmhAtomWindow, active), {}) == 0,
          "CARDINAL _NET_ACTIVE_WINDOW is empty (the 0-window bug)");

    QTemporaryDir dir;
    const QString desktop = dir.filePath(QStringLiteral("wechat.desktop"));
    {
        QFile file(desktop);
        file.open(QIODevice::WriteOnly);
        file.write("[Desktop Entry]\nType=Application\nName=WeChat\nName[zh_CN]=微信\n"
                   "Icon=/tmp/wechat.png\nExec=wechat %u %U --flag\nStartupWMClass=wechat\n");
    }
    const PinnedApp appEntry = pinnedFromDesktop(desktop);
    check(appEntry.name == QString::fromUtf8("微信"), "Name[zh_CN] preferred");
    check(appEntry.exec == QLatin1String("wechat --flag"), "Exec field codes stripped");
    check(appEntry.startupWmClass == QLatin1String("wechat"), "StartupWMClass");
    check(pinnedMatchesWindow(appEntry, QStringLiteral("wechat"), QStringLiteral("wechat")), "WM_CLASS match");

    QSettings panel(dir.filePath(QStringLiteral("panel.conf")), QSettings::IniFormat);
    panel.beginGroup(QStringLiteral("taskbar"));
    panel.beginWriteArray(QStringLiteral("apps"), 1);
    panel.setArrayIndex(0);
    panel.setValue(QStringLiteral("desktop"), desktop);
    panel.endArray();
    panel.endGroup();
    panel.sync();
    QSettings reader(dir.filePath(QStringLiteral("panel.conf")), QSettings::IniFormat);
    const auto pinned = loadPinnedApps(reader);
    check(pinned.size() == 1 && pinned[0].id == QLatin1String("wechat"), "QSettings apps array loads pinned apps");

    EwmhWindowInfo chrome;
    chrome.id = 11;
    chrome.wmClass = QStringLiteral("google-chrome");
    chrome.instanceName = QStringLiteral("google-chrome");
    chrome.title = QStringLiteral("Chrome");
    chrome.active = true;
    EwmhWindowInfo wechat;
    wechat.id = 22;
    wechat.wmClass = QStringLiteral("wechat");
    wechat.instanceName = QStringLiteral("wechat");
    wechat.title = QStringLiteral("微信");
    wechat.state.demandsAttention = true;
    EwmhWindowInfo wps;
    wps.id = 33;
    wps.wmClass = QStringLiteral("wpp");
    wps.title = QStringLiteral("WPS PPT");
    const auto merged = mergePinnedAndRunning(pinned, {chrome, wechat, wps});
    check(merged.size() == 3, "pinned wechat plus unpinned Chrome and WPS");
    check(merged[0].pinned && merged[0].running && merged[0].windows.size() == 1 && merged[0].urgent,
          "wechat merged into pinned slot with urgent gold-dot state");
    check(!merged[1].pinned && merged[1].id == QLatin1String("google-chrome"), "unpinned Chrome appended after pins");
    check(!merged[2].pinned && merged[2].id == QLatin1String("wpp"), "unpinned WPS appended on the right");

    EwmhWindowState visible;
    check(ewmhShowsOnTaskbar(EwmhWindowType::Normal, visible), "normal listed");
    check(!ewmhShowsOnTaskbar(EwmhWindowType::Dock, visible), "DOCK filtered");
    EwmhWindowInfo urgentWin;
    urgentWin.id = 7;
    urgentWin.wmClass = QStringLiteral("mail");
    urgentWin.state.demandsAttention = true;
    const auto groups = ewmhGroupWindows({urgentWin});
    check(groups.size() == 1 && groups[0].urgent, "group inherits DEMANDS_ATTENTION");

    QImage dark(4, 4, QImage::Format_ARGB32);
    dark.fill(qRgba(40, 42, 44, 255));
    QImage green(4, 4, QImage::Format_ARGB32);
    green.fill(qRgba(40, 200, 70, 255));
    QImage red(4, 4, QImage::Format_ARGB32);
    red.fill(qRgba(220, 40, 50, 255));
    const QImage inverted = readableIconImage(dark);
    check(qRed(inverted.pixel(0, 0)) == 217 && qGreen(inverted.pixel(0, 0)) == 228,
          "dark near-gray symbolic pixels invert to rgb(217,228,239)");
    check(readableIconImage(green).pixel(0, 0) == green.pixel(0, 0), "battery green lightning kept");
    check(readableIconImage(red).pixel(0, 0) == red.pixel(0, 0), "notification red badge kept");
    check(isDarkNeutralPixel(qRgba(40, 42, 44, 255)), "dark-neutral predicate");
    check(!isDarkNeutralPixel(qRgba(40, 200, 70, 255)), "chroma keeps status color");

    SniRules rules;
    rules.showApp = splitConfList(QStringLiteral("fcitx-liquid-panel, kylin-nm, ukui-volume-control-applet-qt, ukui-power-manager-tray"));
    rules.fixedApp = splitConfList(QStringLiteral("ukui-sidebar"));
    rules.hideApp = splitConfList(QStringLiteral("wechat, clash-verge, ukui-bluetooth"));
    SniIdentity fcitx{"fcitx-liquid-panel", "org.fcitx", QStringLiteral("中"), "fcitx", "Active"};
    SniIdentity wifi{"kylin-nm", "org.kde.StatusNotifierItem-kylin-nm", "kylin-nm", "network-wireless", "Active"};
    SniIdentity wechatTray{"wechat", "org.kde.StatusNotifierItem-wechat", "wechat", "wechat", "Active"};
    SniIdentity passive{"hidden", "svc", "idle", "idle", "Passive"};
    SniIdentity notify{"ukui-sidebar", "org.ukui.sidebar", "ukui-sidebar", "ukui-sidebar", "Active"};
    check(sniClassify(fcitx, rules) == SniLane::Visible, "showApp visible");
    check(sniClassify(wifi, rules) == SniLane::Visible, "wifi visible");
    check(sniClassify(wechatTray, rules) == SniLane::Overflow, "hideApp overflow drawer");
    check(sniClassify(passive, rules) == SniLane::Hidden, "Passive filtered");
    check(sniClassify(notify, rules) == SniLane::Visible, "fixedApp visible");
    const QVariant showList = QStringList{QStringLiteral("fcitx-liquid-panel"),
                                          QStringLiteral("kylin-nm"),
                                          QStringLiteral("ukui-volume-control-applet-qt"),
                                          QStringLiteral("ukui-power-manager-tray")};
    check(splitConfList(showList).size() == 4, "QSettings QStringList showApp keeps four ids");
    SniRules liveRules = rules;
    liveRules.hideApp = splitConfList(QStringLiteral("Strawberry, 1, wechat"));
    SniIdentity power{"ukui-power-manager-tray", "org.kde.StatusNotifierItem-4312-1", "power", "battery", "Active"};
    check(sniClassify(power, liveRules) == SniLane::Visible, "hideApp token 1 does not steal power from showApp");
    check(!sniTokenMatch(power, QStringLiteral("1")), "single-digit hideApp token is not a substring match");
    check(!ewmhShowsOnTaskbar(EwmhWindowType::Dialog, visible), "DIALOG filtered like ukui-panel");
    check(!ewmhClassShowsOnTaskbar(QStringLiteral("liquid-cli"), QStringLiteral("AI")), "liquid-cli AI orb is not a task");
    check(sniControlPage(wifi) == QLatin1String("wifi"), "wifi page");
    check(sniControlPage(SniIdentity{"ukui-volume-control-applet-qt", "", "", "audio", "Active"}) == QLatin1String("sound"),
          "sound page");
    check(sniControlPage(SniIdentity{"ukui-power-manager-tray", "", "", "battery", "Active"}) == QLatin1String("power"),
          "power page");
    check(sniControlPage(fcitx).isEmpty(), "fcitx uses SNI Activate");
    const QVector<SniIdentity> items{wechatTray, notify, fcitx, wifi, passive};
    const auto visibleItems = sniOrderedVisible(items, rules, [](const SniIdentity &i) { return i; });
    check(visibleItems.size() == 3 && visibleItems[0].id == QLatin1String("fcitx-liquid-panel")
              && visibleItems[1].id == QLatin1String("kylin-nm")
              && visibleItems[2].id == QLatin1String("ukui-sidebar"),
          "visible tray ordered as 输入法 → Wi-Fi → 通知");
    const auto overflow = sniOverflowItems(items, rules, [](const SniIdentity &i) { return i; });
    check(overflow.size() == 1 && overflow[0].id == QLatin1String("wechat"), "overflow is hideApp wechat");

    const QRect screen(0, 0, 1920, 1080);
    const auto compact = placeBottomDock(screen, 800, 48, 61, 94, true);
    check(compact.width == 1920 * 61 / 100 && compact.y == 1080 - 48, "61% centered stick-to-bottom");
    const auto mid = placeBottomDock(screen, 1400, 48, 61, 94, true);
    check(mid.width == 1400, "content between 61% and 94% uses natural width");
    const auto wide = placeBottomDock(screen, 1900, 48, 61, 94, true);
    check(wide.width == int(1920 * 94 / 100), "content expands up to 94%");
    check(physicalStrutHeight(48, 1.5) == 72, "48 logical px is 72 physical px at DPR 1.5");

    QTemporaryDir iconDir;
    const QString lanxinPng = iconDir.filePath(QStringLiteral("logo.png"));
    const QString dingtalkIco = iconDir.filePath(QStringLiteral("logo.ico"));
    const QString fsearchSvg = iconDir.filePath(QStringLiteral("io.github.cboxdoerfer.FSearch.svg"));
    {
        QImage blue(32, 32, QImage::Format_ARGB32);
        blue.fill(qRgb(37, 120, 214));
        check(blue.save(lanxinPng, "PNG"), "lanxin png written");
        QByteArray png;
        QBuffer pngBuf(&png);
        pngBuf.open(QIODevice::WriteOnly);
        blue.save(&pngBuf, "PNG");
        QByteArray ico;
        ico.append(char(0));
        ico.append(char(0));
        ico.append(char(1));
        ico.append(char(0));
        ico.append(char(1));
        ico.append(char(0));
        ico.append(char(32));
        ico.append(char(32));
        ico.append(char(0));
        ico.append(char(0));
        ico.append(char(1));
        ico.append(char(0));
        ico.append(char(32));
        ico.append(char(0));
        const quint32 size = static_cast<quint32>(png.size());
        const quint32 offset = 22;
        for (int i = 0; i < 4; ++i)
            ico.append(char((size >> (8 * i)) & 0xff));
        for (int i = 0; i < 4; ++i)
            ico.append(char((offset >> (8 * i)) & 0xff));
        ico.append(png);
        QFile icoFile(dingtalkIco);
        check(icoFile.open(QIODevice::WriteOnly) && icoFile.write(ico) == ico.size(), "dingtalk png-in-ico written");
        QFile svg(fsearchSvg);
        svg.open(QIODevice::WriteOnly);
        svg.write("<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16'><circle cx='8' cy='8' r='6' fill='#666'/></svg>");
    }
    const QImage icoImage = loadIcoFile(dingtalkIco);
    check(!icoImage.isNull() && qBlue(icoImage.pixel(16, 16)) > 150, "PNG-in-ICO decodes dingtalk blue");

    const QString dingtalkDesktop = dir.filePath(QStringLiteral("com.alibabainc.dingtalk.desktop"));
    {
        QFile file(dingtalkDesktop);
        file.open(QIODevice::WriteOnly);
        file.write("[Desktop Entry]\nName=DingTalk\nName[zh_CN]=钉钉\nIcon=");
        file.write(dingtalkIco.toUtf8());
        file.write("\nExec=/opt/apps/com.alibabainc.dingtalk/files/Elevator.sh\n");
    }
    const QString lanxinDesktop = dir.filePath(QStringLiteral("cn.lanxin.desktop"));
    {
        QFile file(lanxinDesktop);
        file.open(QIODevice::WriteOnly);
        file.write("[Desktop Entry]\nName=lanxin\nName[zh_CN]=蓝信\nStartupWMClass=cn.lanxin\nIcon=");
        file.write(lanxinPng.toUtf8());
        file.write("\nExec=/opt/apps/cn.lanxin/files/bin/lanxin\n");
    }
    const QString fsearchDesktop = dir.filePath(QStringLiteral("io.github.cboxdoerfer.FSearch.desktop"));
    {
        QFile file(fsearchDesktop);
        file.open(QIODevice::WriteOnly);
        file.write("[Desktop Entry]\nName=FSearch\nIcon=io.github.cboxdoerfer.FSearch\nExec=fsearch\n");
    }
    const PinnedApp dingtalk = pinnedFromDesktop(dingtalkDesktop);
    const PinnedApp lanxin = pinnedFromDesktop(lanxinDesktop);
    const PinnedApp fsearch = pinnedFromDesktop(fsearchDesktop);
    check(!pinnedMatchesWindow(dingtalk, QStringLiteral("com.t3tools.T3Code"), QStringLiteral("com.t3tools.t3code")),
          "T3 window is not merged into 钉钉");
    check(pinnedMatchesWindow(lanxin, QStringLiteral("cn.lanxin"), QStringLiteral("蓝信")), "蓝信 WM_CLASS matches pin");
    check(QFileInfo(lanxin.iconName).isAbsolute(), "蓝信 uses absolute logo.png");
    const QIcon dingtalkIcon = loadPinnedIcon(dingtalk);
    check(iconLooksLoaded(dingtalkIcon), "钉钉 .ico loads through PNG-in-ICO parser");
    const QIcon lanxinIcon = loadPinnedIcon(lanxin);
    check(iconLooksLoaded(lanxinIcon), "蓝信 logo.png loads");
    check(fsearch.iconName == QLatin1String("io.github.cboxdoerfer.FSearch"), "FSearch theme icon name");

    EwmhWindowInfo t3;
    t3.id = 44;
    t3.wmClass = QStringLiteral("com.t3tools.T3Code");
    t3.instanceName = QStringLiteral("com.t3tools.t3code");
    t3.title = QStringLiteral("T3");
    const auto dingtalkMerged = mergePinnedAndRunning({dingtalk}, {t3});
    check(dingtalkMerged.size() == 2, "T3 stays a separate unpinned slot");
    check(dingtalkMerged[0].pinned && dingtalkMerged[0].windows.isEmpty(), "钉钉 pin keeps its own icon slot");
    check(!dingtalkMerged[1].pinned && dingtalkMerged[1].id.contains(QLatin1String("t3"), Qt::CaseInsensitive),
          "T3 window is not claimed by 钉钉");

    EwmhWindowInfo quiet;
    quiet.id = 5;
    quiet.wmClass = QStringLiteral("wechat");
    quiet.wmHintsFlags = 1u | 2u | 64u;
    check(!ewmhDemandsAttention(quiet), "ordinary WM_HINTS bits do not raise the gold dot");
    quiet.state.demandsAttention = true;
    check(ewmhDemandsAttention(quiet), "NET DEMANDS_ATTENTION still raises urgency");

    SniIdentity pending{"", "org.kde.StatusNotifierItem-4312-1", "", "", "Active"};
    check(sniClassify(pending, rules) != SniLane::Visible, "SNI without Id is kept, not dropped");
    pending.id = QStringLiteral("ukui-power-manager-tray");
    check(sniClassify(pending, rules) == SniLane::Visible,
          "power tray is visible after Id arrives even if IconPixmap failed");

    SniIconFrame frame;
    frame.width = 1;
    frame.height = 1;
    frame.pixels.append(char(255));
    frame.pixels.append(char(10));
    frame.pixels.append(char(20));
    frame.pixels.append(char(30));
    const QImage sniPix = sniArgbImage(frame);
    check(!sniPix.isNull() && qRed(sniPix.pixel(0, 0)) == 10, "SNI a(iiay) ARGB frame decodes");

    auto packBeArgb = [](quint32 argb) {
        const quint32 be = qToBigEndian(argb);
        return QByteArray(reinterpret_cast<const char *>(&be), 4);
    };
    SniIconFrame redBlue;
    redBlue.width = 2;
    redBlue.height = 1;
    redBlue.pixels = packBeArgb(0xFFFF0000u) + packBeArgb(0xFF0000FFu);
    const QImage beImg = sniArgbImage(redBlue);
    check(!beImg.isNull() && qRed(beImg.pixel(0, 0)) == 255 && qGreen(beImg.pixel(0, 0)) == 0
              && qBlue(beImg.pixel(0, 0)) == 0 && qAlpha(beImg.pixel(0, 0)) == 255,
          "big-endian ARGB32 red keeps R/B order");
    check(qRed(beImg.pixel(1, 0)) == 0 && qBlue(beImg.pixel(1, 0)) == 255, "big-endian ARGB32 blue keeps R/B order");

    SniIconFrame tiny = redBlue;
    tiny.width = 16;
    tiny.height = 16;
    tiny.pixels = QByteArray(16 * 16 * 4, 0);
    tiny.pixels.replace(0, 8, redBlue.pixels);
    SniIconFrame dock = redBlue;
    dock.width = 32;
    dock.height = 32;
    dock.pixels = QByteArray(32 * 32 * 4, 0);
    dock.pixels.replace(0, 8, redBlue.pixels);
    SniIconFrame huge = redBlue;
    huge.width = 64;
    huge.height = 64;
    huge.pixels = QByteArray(64 * 64 * 4, 0);
    huge.pixels.replace(0, 8, packBeArgb(0xFF00FF00u));
    const QIcon picked = sniIconFromFrames({tiny, huge, dock});
    const QList<QSize> sizes = picked.availableSizes();
    check(sizes.size() == 1 && sizes.first() == QSize(32, 32), "IconPixmap picks the 32px frame");
    SniIconFrame truncated32;
    truncated32.width = 32;
    truncated32.height = 32;
    truncated32.pixels = QByteArray(16, 0);
    const QIcon fallback = sniIconFromFrames({truncated32, tiny});
    check(fallback.availableSizes() == QList<QSize>{QSize(16, 16)},
          "truncated 32px frame falls back to a valid 16px frame");
    const QImage pickedPx = picked.pixmap(32, 32).toImage().convertToFormat(QImage::Format_ARGB32);
    check(qRed(pickedPx.pixel(0, 0)) == 255 && qBlue(pickedPx.pixel(0, 0)) == 0,
          "selected 32px frame is the red/blue ARGB32 icon");

    static int dbusWriteWarnings = 0;
    auto *prevHandler = qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &msg) {
        if (msg.contains(QLatin1String("QDBusArgument: write from a read-only object")))
            ++dbusWriteWarnings;
    });
    sniRegisterDBusTypes();
    QIcon dbusIcon;
    QDBusConnection bus = QDBusConnection::sessionBus();
    SniPixmapSource source;
    source.frames = {huge, dock};
    if (bus.isConnected()) {
        const QString name = QStringLiteral("local.kylin.liquid.SniPixmap-%1").arg(QCoreApplication::applicationPid());
        bus.registerObject(QStringLiteral("/Icon"), &source, QDBusConnection::ExportAllSlots);
        bus.registerService(name);
        QDBusMessage call = QDBusMessage::createMethodCall(name, QStringLiteral("/Icon"),
                                                           QStringLiteral("local.SniPixmap"),
                                                           QStringLiteral("Get"));
        const QDBusMessage reply = bus.call(call, QDBus::Block, 1500);
        if (reply.type() != QDBusMessage::ErrorMessage && !reply.arguments().isEmpty())
            dbusIcon = sniPixmapFromDBus(reply.arguments().first());
    }
    if (dbusIcon.isNull())
        dbusIcon = sniPixmapFromDBus(QVariant::fromValue(source.frames));
    qInstallMessageHandler(prevHandler);
    check(dbusWriteWarnings == 0, "IconPixmap a(iiay) unpack emits no QDBusArgument write warning");
    const QImage fromBus = dbusIcon.pixmap(32, 32).toImage().convertToFormat(QImage::Format_ARGB32);
    check(!fromBus.isNull() && qRed(fromBus.pixel(0, 0)) == 255 && qBlue(fromBus.pixel(0, 0)) == 0,
          "D-Bus IconPixmap decodes big-endian ARGB32 without R/B swap");

    QWidget host;
    auto *layout = new QHBoxLayout(&host);
    auto *orphan = new QWidget(&host);
    orphan->move(0, 0);
    check(widgetIsOrphanOverlay(orphan, &host), "parent=this widget at (0,0) not in layout is an overlay");
    auto *child = new QWidget;
    layout->addWidget(child);
    const int removed = discardLayoutWidgets(layout);
    check(removed == 1 && child->parentWidget() == nullptr && child->isHidden(),
          "discardLayoutWidgets unparents before deleteLater");
    check(widgetIsOrphanOverlay(orphan, &host), "start-orb overlay is still detectable until discarded");
    orphan->hide();
    orphan->setParent(nullptr);
    check(!widgetIsOrphanOverlay(orphan, &host), "unparented leftover is no longer an overlay");
    const PhysRect phys{0, 0, 2880, 1620};
    const auto strut = bottomEdgeStrut(1620, phys, 72);
    check(strut.bottom() == 72 && strut.bottomEndX() == 2879, "multi-screen strut 72 physical px");

    if (g_fails != 0) {
        std::fprintf(stderr, "%d policy assertions failed\n", g_fails);
        return 1;
    }
    std::printf("ALL PASS liquid-dock pixel policy\n");
    return 0;
}

#include "policy_test.moc"
