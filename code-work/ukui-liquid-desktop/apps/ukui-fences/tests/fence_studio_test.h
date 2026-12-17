#pragma once
// Only synthetic files in the test's private desktop. No live layout or user data.
static int runFenceStudio(const QString &root, const QString &output, const QString &wall)
{
    QSettings settings;
    settings.setValue("systemMonitor/autoStart",false);
    settings.setValue("appearance/fenceLiquidGlass",true);
    settings.setValue("appearance/reduceMotion",true);
    settings.sync();
    const QString dir=root+"/config/kyfences";
    QDir().mkpath(dir);
    QDir().mkpath(output);
    QFile layout(dir+"/layout.json");
    if (!layout.open(QIODevice::WriteOnly)) return 2;
    layout.write(QJsonDocument(QJsonObject{{"wallpaperPath",wall},{"wallpaperMode",2},{"fences",QJsonArray{}}}).toJson());
    layout.close();
    DesktopCanvas desktop;
    const QRect sample(100,160,988,388);
    auto *project=desktop.createFence("项目与素材",QRect(133,197,449,291));
    auto *archive=desktop.createFence("归档与交付",QRect(609,197,443,291));
    project->setTitleIconPath(QString());
    archive->setTitleIconThemeName("folder-documents");
    const auto add=[&](FenceWidget *f,const QString &name,const QString &icon) {
        const QString path=root+"/"+name;
        if (icon=="folder") QDir().mkdir(path);
        else { QFile file(path);file.open(QIODevice::WriteOnly);file.write("preview"); }
        auto item=DesktopItem::fromPath(path);
        item.icon=QIcon::fromTheme(icon,item.icon);
        f->addItem(item);
    };
    add(project,"设计稿","folder");add(project,"壁纸素材","folder");
    add(project,"项目方案.pptx","application-wps-office.pptx");
    add(project,"进度表.xlsx","application-wps-office.xlsx");add(project,"参考图","folder");
    add(project,"图标库","folder");add(project,"配色规范.pdf","application-pdf");
    add(project,"交互说明与键盘操作指南.docx","application-wps-office.doc");
    add(archive,"十二月交付","folder");add(archive,"验收记录.pdf","application-pdf");
    add(archive,"版本说明.txt","text-plain");
    desktop.showAndActivate();
    QCursor::setPos(60,50);
    QElapsedTimer wait;wait.start();
    while ((!project->property("glassBuilds").toInt() || !archive->property("glassBuilds").toInt()) && wait.elapsed()<5000) settle(30);
    settle(200);
    check(project->property("glassBuilds").toInt()>0 && archive->property("glassBuilds").toInt()>0,"two cached glass surfaces ready");
    check(project->items().size()==8 && archive->items().size()==3,"studio example keeps every file");
    auto icons=project->findChildren<DesktopIcon *>();
    if (icons.size()!=8) return 2;
    const int builds=project->property("glassBuilds").toInt();
    const auto initial=desktop.grab(sample).toImage();
    check(initial.save(output+"/fences.png"),"save native Fences preview");
    icons.first()->setSelected(true);
    const auto selected=desktop.grab(sample).toImage();
    check(initial!=selected && selected.save(output+"/selection.png"),"selection has visible feedback");
    icons.first()->setSelected(false);
    check(project->property("glassBuilds").toInt()==builds,"selecting files reuses the glass surface");
    QImage last=initial;
    for (int preset : {0, 2, 3, 1}) {
        desktop.setGlassScrim(preset);
        const auto next=desktop.grab(sample).toImage();
        check(!next.isNull() && next!=last,"changing preset updates the real desktop material");
        if (preset==3) check(next.save(output+"/clear.png"),"save light-transmission sample");
        last=next;
    }
    check(last==initial,"balanced preset is repeatable after exploring every material");
    const auto geometry=project->geometry();
    project->setCollapsed(true);settle(50);
    check(project->height()==34,"saved collapsed geometry remains compatible");
    project->setCollapsed(false);settle(50);
    check(project->geometry()==geometry,"expansion restores layout");
    archive->setTitle("很长的分区名称不遮住文件数量和折叠箭头 · 设计参考资料与历史版本备份");
    const auto longTitle=desktop.grab(sample).toImage();
    check(longTitle.save(output+"/long-title.png"),"save title truncation fixture");
    return failures ? 1 : 0;
}
