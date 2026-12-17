#pragma once
#include "EwmhWindowFilter.h"
#include "PinnedApps.h"
#include <QHash>
#include <QIcon>
#include <QSet>

struct DockTask {
    QString id;
    QString title;
    QString exec;
    QString desktopPath;
    QIcon icon;
    QVector<quint32> windows;
    bool pinned = false;
    bool running = false;
    bool active = false;
    bool urgent = false;
    bool hidden = false;
};

inline QVector<DockTask> mergePinnedAndRunning(const QVector<PinnedApp> &pinned,
                                               const QVector<EwmhWindowInfo> &windows)
{
    QVector<DockTask> tasks;
    tasks.reserve(pinned.size() + windows.size());
    QSet<quint32> claimed;
    for (const auto &app : pinned) {
        DockTask task;
        task.id = app.id;
        task.title = app.name;
        task.exec = app.exec;
        task.desktopPath = app.desktopPath;
        task.pinned = true;
        task.hidden = true;
        for (const auto &window : windows) {
            if (!ewmhShowsOnTaskbar(window))
                continue;
            if (claimed.contains(window.id))
                continue;
            if (!pinnedMatchesWindow(app, window.wmClass, window.instanceName))
                continue;
            claimed.insert(window.id);
            task.windows.append(window.id);
            task.running = true;
            task.active = task.active || window.active;
            task.urgent = task.urgent || ewmhDemandsAttention(window);
            task.hidden = task.hidden && window.state.hidden;
            if (task.title.isEmpty())
                task.title = window.title;
        }
        if (task.windows.isEmpty())
            task.hidden = false;
        tasks.append(task);
    }
    QHash<QString, int> extra;
    for (const auto &window : windows) {
        if (!ewmhShowsOnTaskbar(window) || claimed.contains(window.id))
            continue;
        const QString id = ewmhGroupId(window);
        int index = extra.value(id, -1);
        if (index < 0) {
            DockTask task;
            task.id = id;
            task.title = window.title;
            extra.insert(id, tasks.size());
            tasks.append(task);
            index = tasks.size() - 1;
            tasks[index].hidden = window.state.hidden;
        }
        auto &task = tasks[index];
        task.windows.append(window.id);
        task.running = true;
        task.active = task.active || window.active;
        task.urgent = task.urgent || ewmhDemandsAttention(window);
        task.hidden = task.hidden && window.state.hidden;
        if (task.title.isEmpty())
            task.title = window.title;
    }
    return tasks;
}
