#pragma once
#include "DesktopWidgets.h"
#include <QDate>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
class QProcess;
class QFileSystemWatcher;
class QListWidget;
class CalendarDesklet final : public LiquidDesklet {
    Q_OBJECT
public:
    explicit CalendarDesklet(DesktopCanvas *canvas);
    ~CalendarDesklet() override;
    int scheduleCount() const {return m_items.size();}
    QDate selectedDate() const {return m_selected;}
    void selectDate(QDate date);
    void syncCalendarData();
    void setAgendaCollapsed(bool collapsed, bool animate = false);
protected:
    void paintContent(QPainter &) override;
    void paintDrawerContent(QPainter &) override;
    void arrangeControls() override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;
    void extendMenu(QMenu &) override;
    void onMaterialPolarityChanged() override;
private:
    void reload();
    void refreshIfNeeded();
    void syncCompleted();
    bool exposed() const;
    void syncVisibility();
    void showYearMenu();
    void showMonthMenu();
    void updateDateButtons();
    void rewatch();
    QStringList databaseFiles() const;
    QByteArray databaseRevision() const;
    void updateList();
    void updateSummary();
    void updateSummaryToolTip();
    QString agendaStatus() const;
    void updateActions();
    void mergeWorkAgenda();
    void refreshWorkStatus();
    void requestWork(const QString &taskId={},const QString &note={});
    QString workStatus(const QJsonObject &item) const;
    bool itemCompleted(const QJsonObject &item) const;
    QJsonObject selectedItem() const;
    void toggleComplete();
    void editSelected();
    void deleteSelected();
    void writeTask(const QString &action,const QJsonObject &item,QJsonObject changes={});
    void paintAgendaHeader(QPainter &);
    void openSystemCalendar(QDate date);
    QRect gridRect() const;
    QRect dateCell(int day) const;
    QString m_database,m_tasksDb,m_warning,m_taskWarning,m_calendarWarning,m_workWarning;
    QJsonObject m_dates,m_workSlots,m_workStatuses;
    QDate m_selected,m_month,m_today;
    QJsonArray m_items,m_nativeItems,m_personalItems;
    QSet<QString> m_completed;
    QListWidget *m_list=nullptr;
    QPushButton *m_previous=nullptr,*m_next=nullptr,*m_todayButton=nullptr,*m_all=nullptr,*m_open=nullptr;
    QPushButton *m_yearButton=nullptr,*m_monthButton=nullptr,*m_collapse=nullptr;
    QPushButton *m_summary=nullptr,*m_complete=nullptr,*m_edit=nullptr,*m_delete=nullptr;
    bool m_agendaCollapsed=false;
    int m_expandedHeight=464;
    QProcess *m_reader;
    QProcess *m_writer=nullptr;
    QProcess *m_workRequest=nullptr;
    QProcess *m_holidaySync=nullptr;
    QFileSystemWatcher *m_watcher;
    QTimer m_debounce,m_refreshTimer,m_timeout,m_workPoll;
    QByteArray m_requestedRevision,m_loadedRevision,m_savedWorkAgenda;
    QElapsedTimer m_lastReadFailure;
    int m_readFailures=0;
    bool m_allDates=true,m_again=false,m_workPromptOpen=false;
};
