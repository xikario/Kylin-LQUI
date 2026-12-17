#pragma once
#include "TaskMerge.h"
#include "TrayHostService.h"
#include <QAbstractButton>
#include <QPixmap>
#include <memory>

class StartQilin;

class HoverSlot : public QAbstractButton {
    Q_OBJECT
public:
    explicit HoverSlot(QWidget *parent = nullptr);
protected:
    void enterEvent(QEvent *) override;
    void leaveEvent(QEvent *) override;
    void paintHover(QPainter &p) const;
    bool hovered_ = false;
};

class StartOrbButton final : public HoverSlot {
    Q_OBJECT
public:
    explicit StartOrbButton(QWidget *parent = nullptr);
    ~StartOrbButton() override;
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
signals:
    void leftClicked();
    void rightClicked(const QPoint &globalPos);
private:
    void reload();
    std::unique_ptr<StartQilin> art_;
    QPixmap idle_;
    bool pet_ = true;
};

class TaskSlotButton final : public HoverSlot {
    Q_OBJECT
public:
    explicit TaskSlotButton(QWidget *parent = nullptr);
    void setTask(const DockTask &task, const QIcon &icon);
    const DockTask &task() const { return task_; }
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
signals:
    void leftClicked();
    void menuRequested(const QPoint &globalPos);
private:
    DockTask task_;
    QIcon icon_;
};

class SystemIconButton final : public HoverSlot {
    Q_OBJECT
public:
    explicit SystemIconButton(QWidget *parent = nullptr);
    void setTrayItem(const TrayItem &item);
    const TrayItem &item() const { return item_; }
    void setInvertSymbolic(bool invert) { invert_ = invert; }
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
signals:
    void leftClicked();
    void rightClicked(const QPoint &globalPos);
private:
    TrayItem item_;
    bool invert_ = true;
};

class MetricsFace final : public QWidget {
    Q_OBJECT
public:
    explicit MetricsFace(QWidget *parent = nullptr);
    void setValues(double tempC, double peakC, double downBps, double upBps, bool netValid);
    void setChannels(bool temperature, bool bandwidth);
protected:
    void paintEvent(QPaintEvent *) override;
private:
    void relayout();
    bool showHeat_ = true, showNet_ = true;
    QStringList lines_{QStringLiteral("—"), QStringLiteral("PEAK —"), QStringLiteral("—"), QStringLiteral("—")};
    int labelWidth_ = 0, valueWidth_ = 0, thermalWidth_ = 0, numberWidth_ = 0, unitWidth_ = 0, networkX_ = 0;
};

class ClockFace final : public HoverSlot {
    Q_OBJECT
public:
    explicit ClockFace(QWidget *parent = nullptr);
    void refresh();
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
signals:
    void leftClicked();
private:
    QString time_;
    QString dateText_;
};

class AiOrbButton final : public HoverSlot {
    Q_OBJECT
public:
    explicit AiOrbButton(QWidget *parent = nullptr);
    void reload();
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
signals:
    void leftClicked();
    void preferencesRequested();
    void captureRequested(int delayMs);
private:
    QPixmap face_;
};

class CapsuleBar final : public QWidget {
    Q_OBJECT
public:
    explicit CapsuleBar(QWidget *parent = nullptr);
    void setSeparatorXs(const QVector<int> &xs);
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QVector<int> separators_;
};

class TrayDrawer final : public QWidget {
    Q_OBJECT
public:
    explicit TrayDrawer(QWidget *parent = nullptr);
    void present(const QVector<TrayItem> &items, const QPoint &above, int columns);
signals:
    void activateItem(const QString &id, const QPoint &globalPos);
    void menuItem(const QString &id, const QPoint &globalPos);
protected:
    void paintEvent(QPaintEvent *) override;
    bool event(QEvent *) override;
private:
    QVector<TrayItem> items_;
    int columns_ = 5;
};
