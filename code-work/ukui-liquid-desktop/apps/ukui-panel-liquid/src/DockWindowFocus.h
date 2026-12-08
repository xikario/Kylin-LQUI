#pragma once
#include <QObject>
#include <QStringList>
#include <QVector>
#include <memory>

class DockWindowFocus : public QObject {
    Q_OBJECT
public:
    DockWindowFocus();
    ~DockWindowFocus() override;
    bool foreground(const QStringList &aliases,const QVector<qulonglong> &windows) const;
signals:
    void focusChanged();
    void windowAttentionRequested(qulonglong window,const QStringList &classes);
private:
    struct FocusConnection;
    std::unique_ptr<FocusConnection> m_focus;
};
