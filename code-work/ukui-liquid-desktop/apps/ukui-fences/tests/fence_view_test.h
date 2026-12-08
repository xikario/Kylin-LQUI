#pragma once
#include <QScrollBar>
#include <QWheelEvent>

static int fenceViewTest(const QString &root)
{
    const QString layout = root + "/config/kyfences/layout.json";
    QDir().mkpath(QFileInfo(layout).absolutePath());
    const QJsonArray paths{root + "/second.txt", root + "/first.txt"};
    for (const auto &path : paths) {
        QFile item(path.toString());
        check(item.open(QIODevice::WriteOnly), "create actual legacy fence item");
    }
    const QJsonObject legacy{{"id", "legacy"}, {"title", "Archive"}, {"x", 100}, {"y", 90},
                             {"w", 365}, {"h", 220}, {"locked", true}, {"files", paths}};
    QFile file(layout);
    if (!file.open(QIODevice::WriteOnly)) return 1;
    file.write(QJsonDocument(QJsonObject{{"version", 4}, {"fences", QJsonArray{legacy}}}).toJson());
    file.close();

    auto saved = [&] {
        QFile input(layout);
        if (!input.open(QIODevice::ReadOnly)) return QJsonObject{};
        const auto fences = QJsonDocument::fromJson(input.readAll()).object()["fences"].toArray();
        for (const auto &f : fences)
            if (f.toObject()["id"] == "legacy") return f.toObject();
        return QJsonObject{};
    };
    auto find = [](DesktopCanvas &canvas) -> FenceWidget * {
        for (auto *f : canvas.findChildren<FenceWidget *>())
            if (f->fenceId() == "legacy") return f;
        return nullptr;
    };
    {
        DesktopCanvas canvas;
        auto *fence = find(canvas);
        if (!fence || fence->icons().size() != 2) return 1;
        const auto icons = fence->icons();
        check(fence->viewMode() == FenceWidget::ViewMode::Grid && icons[0]->y() == icons[1]->y(),
              "old layout without viewMode restores an actual grid");
        fence->setViewMode(FenceWidget::ViewMode::List);
        const auto value = saved();
        check(value["viewMode"] == "list", "view choice saved before any other desktop action");
        for (const auto &key : legacy.keys()) check(value[key] == legacy[key], qPrintable("retain " + key));
        check(icons[0]->x() == icons[1]->x() && icons[1]->y() >= icons[0]->height(),
              "list displays distinct full-width rows");
        const QSize before = icons[0]->size();
        fence->resize(fence->width() + 45, fence->height());
        fence->setIconScale(1.5);
        check(icons[0]->width() > before.width() && icons[0]->height() > before.height(),
              "list row width and height follow fence size and scale");
    }
    {
        DesktopCanvas canvas;
        auto *fence = find(canvas);
        if (!fence || fence->icons().size() != 2) return 1;
        check(fence->viewMode() == FenceWidget::ViewMode::List && saved()["files"].toArray() == paths,
              "new canvas restores list and the original file order");
        const auto icons = fence->icons();
        QMimeData dragged;
        dragged.setUrls({QUrl::fromLocalFile(paths[1].toString())});
        dragged.setData("application/x-ukui-fences-file-drag", "1");
        const QPoint topOfFirstRow = icons[0]->mapTo(fence, QPoint(8, 1));
        fence->commitIconReorder(&dragged, topOfFirstRow);
        check(saved()["files"].toArray() == QJsonArray({paths[1], paths[0]}),
              "inserting above a list row persists the reordered items");
        fence->setViewMode(FenceWidget::ViewMode::Grid);
        const auto grid = fence->icons();
        check(!saved().contains("viewMode") && grid[0]->y() == grid[1]->y() &&
              grid[0]->x() < grid[1]->x(), "switching back restores grid cells and legacy representation");
    }
    const auto orderedNames = [](FenceWidget *fence) {
        QStringList names;
        for (const auto &item : fence->items()) names << item.displayName;
        return names;
    };
    {
        DesktopCanvas canvas;
        auto *fence = find(canvas);
        if (!fence) return 1;
        canvas.show();
        fence->setLocked(false);
        for (const QString &name : {QString("AlphaFolder"),QString("ZuluFolder")}) {
            const QString path = root + "/" + name;
            QDir().mkpath(path);fence->addItem(DesktopItem::fromPath(path));
        }
        using Mode = FenceWidget::SortMode;
        fence->setSortOptions(Mode::Name,Qt::DescendingOrder,true);
        check(orderedNames(fence)==QStringList({"ZuluFolder","AlphaFolder","second.txt","first.txt"}),
              "descending reverses each group while both folders stay in front");
        fence->setSortOptions(Mode::Name,Qt::AscendingOrder,true);
        check(orderedNames(fence)==QStringList({"AlphaFolder","ZuluFolder","first.txt","second.txt"}),
              "ascending sorts folders and files independently");
        auto addFile = [&](const QString &name, qint64 stamp) {
            QFile file(root+"/"+name);
            if (!file.open(QIODevice::WriteOnly)) return false;
            const bool stamped=file.setFileTime(QDateTime::fromSecsSinceEpoch(stamp),QFileDevice::FileModificationTime);
            file.close();fence->addItem(DesktopItem::fromPath(file.fileName()));
            return stamped;
        };
        for (int n=0;n<20;++n)
            check(addFile(QString("sample-%1.txt").arg(n,2,10,QChar('0')),1000000000+n),"create dated list item");
        fence->setSortOptions(Mode::ModifiedTime,Qt::AscendingOrder,true);
        check(orderedNames(fence).indexOf("sample-00.txt")<orderedNames(fence).indexOf("sample-19.txt"),
              "ascending modification time places older files first");
        fence->setSortOptions(Mode::ModifiedTime,Qt::DescendingOrder,true);
        check(orderedNames(fence).indexOf("sample-19.txt")<orderedNames(fence).indexOf("sample-00.txt"),
              "descending modification time places newer files first");
        fence->setSortOptions(Mode::Type,Qt::AscendingOrder,true);
        check(addFile("new-image.png",1000000100),"insert under an active type sort");
        const auto items=fence->items();
        bool comparable=true;
        for(int n=3;n<items.size();++n) comparable &= items[n-1].mimeType<=items[n].mimeType;
        check(comparable && items[0].isDir && items[1].isDir,"type sort stays active when adding files");
        fence->setSortOptions(Mode::Name,Qt::DescendingOrder,true);
        fence->resize(320,190);
        fence->setViewMode(FenceWidget::ViewMode::Columns);
        const auto icons=fence->icons();
        auto *bar=fence->findChild<QScrollBar *>("fenceColumnScroll");
        if (!bar || !bar->isVisible() || bar->maximum()<=0) return 1;
        check(bar->x()>=14 && fence->width()-bar->geometry().right()-1>=14 &&
              fence->height()-bar->geometry().bottom()-1>=14,"horizontal scrollbar clears both rounded corners");
        check(icons[0]->x()==icons[1]->x() && icons[0]->y()<icons[1]->y() &&
              icons.last()->x()>icons.first()->x(),"columns fill top-to-bottom before moving right");
        const auto fileOrder=saved()["files"].toArray();
        check(saved()["sortBy"]=="name" && saved()["sortDescending"].toBool() && saved()["foldersFirst"].toBool()
              && saved()["viewMode"]=="columns","per-fence preferences saved");
        const int thumb=qMax(4,bar->width()*bar->pageStep()/(bar->pageStep()+bar->maximum())/2);
        const QPoint start(thumb,bar->height()/2);
        QMouseEvent down(QEvent::MouseButtonPress,start,bar->mapToGlobal(start),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(bar,&down);
        const QPoint end(bar->width()-1,bar->height()/2);
        QMouseEvent move(QEvent::MouseMove,end,bar->mapToGlobal(end),Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(bar,&move);
        QMouseEvent up(QEvent::MouseButtonRelease,end,bar->mapToGlobal(end),Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(bar,&up);
        check(bar->value()>0 && icons.last()->isVisible() && !icons.first()->isVisible(),
              "dragging the scrollbar reveals the last column");
        QWheelEvent wheel(QPointF(24,80),QPointF(fence->mapToGlobal(QPoint(24,80))),QPoint(70,0),QPoint(),
                          Qt::NoButton,Qt::NoModifier,Qt::ScrollUpdate,false);
        const int before=bar->value();
        QApplication::sendEvent(fence,&wheel);
        check(bar->value()==qMax(0,before-70),"horizontal touchpad pixels scroll without reordering");
        check(saved()["files"].toArray()==fileOrder,"browsing columns leaves saved file order intact");
    }
    {
        DesktopCanvas canvas;
        auto *fence=find(canvas);
        check(fence && fence->viewMode()==FenceWidget::ViewMode::Columns && fence->foldersFirst()
              && fence->sortMode()==FenceWidget::SortMode::Name && fence->sortOrder()==Qt::DescendingOrder,
              "new canvas restores horizontal list and folder-first descending sort");
        if (!fence) return 1;
        canvas.show();fence->resize(320,190);
        auto *bar=fence->findChild<QScrollBar *>("fenceColumnScroll");
        if (!bar || bar->maximum()==0) return 1;
        bar->setValue(bar->maximum());
        const auto old=fence->items();
        auto *target=fence->icons().at(old.size()-2);
        QMimeData dragged;
        dragged.setUrls({QUrl::fromLocalFile(old.last().filePath)});
        dragged.setData("application/x-ukui-fences-file-drag","1");
        fence->commitIconReorder(&dragged,target->mapTo(fence,QPoint(8,1)));
        const auto now=fence->items();
        check(now.at(now.size()-2).filePath==old.last().filePath &&
              now.last().filePath==old.at(old.size()-2).filePath &&
              fence->sortMode()==FenceWidget::SortMode::Manual && fence->foldersFirst(),
              "reorder in a scrolled column uses its visible coordinates and preserves folder priority");
    }
    return failures ? 1 : 0;
}
