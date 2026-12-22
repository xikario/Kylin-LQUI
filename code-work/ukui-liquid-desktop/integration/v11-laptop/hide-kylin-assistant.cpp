// Hide the OEM Kylin AI assistant ball inside ukui-panel without unloading
// the hashed plugin library that the liquid launcher checks at startup.
#include <QApplication>
#include <QTimer>
#include <QWidget>
#include <QtGlobal>
#include <dlfcn.h>

namespace {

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
    if (isAssistant(self))
        visible = false;
    real(self, visible);
    startHider();
}

extern "C" void _ZN7QWidget4showEv(QWidget *self)
{
    using Fn = void (*)(QWidget *);
    static Fn real = reinterpret_cast<Fn>(dlsym(RTLD_NEXT, "_ZN7QWidget4showEv"));
    if (!real)
        return;
    if (isAssistant(self)) {
        self->hide();
        startHider();
        return;
    }
    real(self);
    startHider();
}
