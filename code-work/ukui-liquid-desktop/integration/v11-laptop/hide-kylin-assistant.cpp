// Hide the OEM Kylin AI assistant ball inside ukui-panel without unloading
// the hashed plugin library that the liquid launcher checks at startup.
#include <QApplication>
#include <QTimer>
#include <QWidget>
#include <QtGlobal>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <string>

namespace {

bool isUkuiPanelProcess()
{
    return program_invocation_short_name
        && std::strcmp(program_invocation_short_name, "ukui-panel") == 0;
}

// The loader has already loaded this shim. Only strip inside ukui-panel itself
// so intermediate launchers (like the Python supervisor) still pass LD_PRELOAD
// through to ukui-panel, while programs exec'd by ukui-panel don't inherit it.
__attribute__((constructor)) void isolatePreload()
{
    if (!isUkuiPanelProcess())
        return;
    const char *entry = std::getenv("LD_PRELOAD");
    if (!entry)
        return;
    std::string remaining;
    bool removed = false;
    while (*(entry += std::strspn(entry, " :"))) {
        const std::size_t length = std::strcspn(entry, " :");
        const std::string token(entry, length);
        if (token.substr(token.find_last_of('/') + 1) == "hide-kylin-assistant.so") {
            removed = true;
        } else {
            if (!remaining.empty()) remaining += ':';
            remaining += token;
        }
        entry += length;
    }
    if (!removed) return;
    if (remaining.empty()) unsetenv("LD_PRELOAD");
    else setenv("LD_PRELOAD", remaining.c_str(), 1);
}

bool isAssistant(const QWidget *widget)
{
    if (!widget)
        return false;
    const QString objectName = widget->objectName();
    const QString className = QString::fromLatin1(widget->metaObject()->className());
    return objectName.contains(QLatin1String("aiassistant"), Qt::CaseInsensitive)
        || className.contains(QLatin1String("AIAssistant"), Qt::CaseInsensitive);
}

void hideAssistants()
{
    if (!qApp)
        return;
    const auto widgets = qApp->allWidgets();
    for (QWidget *widget : widgets) {
        if (!isAssistant(widget))
            continue;
        if (widget->minimumSize() != QSize(0, 0) || widget->maximumSize() != QSize(0, 0)) {
            widget->setFixedSize(0, 0);
            widget->setMaximumSize(0, 0);
        }
        if (widget->isVisible())
            widget->hide();
    }
}

class AssistantHider : public QObject
{
public:
    explicit AssistantHider(QObject *parent = nullptr) : QObject(parent)
    {
        auto *timer = new QTimer(this);
        QObject::connect(timer, &QTimer::timeout, this, [] { hideAssistants(); });
        timer->start(400);
        QTimer::singleShot(0, this, [] { hideAssistants(); });
        QTimer::singleShot(800, this, [] { hideAssistants(); });
    }
};

void startHider()
{
    static bool started = false;
    if (started || !qApp)
        return;
    started = true;
    qApp->setProperty("lquiHideKylinAssistant", true);
    new AssistantHider(qApp);
}

} // namespace

extern "C" void _ZN7QWidget10setVisibleEb(QWidget *self, bool visible)
{
    using Fn = void (*)(QWidget *, bool);
    static Fn real = reinterpret_cast<Fn>(dlsym(RTLD_NEXT, "_ZN7QWidget10setVisibleEb"));
    if (!real)
        return;
    if (isUkuiPanelProcess()) {
        if (isAssistant(self))
            visible = false;
        real(self, visible);
        startHider();
        return;
    }
    real(self, visible);
}

extern "C" void _ZN7QWidget4showEv(QWidget *self)
{
    using Fn = void (*)(QWidget *);
    static Fn real = reinterpret_cast<Fn>(dlsym(RTLD_NEXT, "_ZN7QWidget4showEv"));
    if (!real)
        return;
    if (isUkuiPanelProcess()) {
        if (isAssistant(self)) {
            self->hide();
            startHider();
            return;
        }
        real(self);
        startHider();
        return;
    }
    real(self);
}
