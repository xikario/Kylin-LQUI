#include "SettingsBridge.h"
#include <QApplication>
#include <QWidget>
#include <QProcess>
#include <QDir>
#include <QFileInfo>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusConnectionInterface>
#include <QJsonDocument>
#include <QJsonValue>
#include <QAbstractButton>
#include <QCheckBox>
#include <QRadioButton>
#include <QSlider>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QComboBox>
#include <QLineEdit>
#include <QLabel>
#include <QFormLayout>
#include <QGroupBox>
#include <QDialogButtonBox>
#include <QAbstractItemView>
#include <QTimer>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QBuffer>
#include <QPixmap>
#include <QtMath>
#include <QTabBar>
#include <QTabWidget>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QListWidget>
#include <QItemSelectionModel>
#include <QLayout>
#include <QGridLayout>
#include <QScrollArea>
#include <QSet>
#include <QImage>
#include <algorithm>
#include <cmath>

namespace LquiSettings
{
namespace
{
int formDepth = 0;
QString json(const QJsonObject &value)
{
    return QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact));
}
QString error(const QString &message)
{
    return json({{"ok", false}, {"error", message}});
}
QString plain(QString text)
{
    return text.replace('&', QString()).trimmed();
}
bool inputWidget(QWidget *w)
{
    return qobject_cast<QAbstractButton *>(w) || qobject_cast<QAbstractSpinBox *>(w) ||
           qobject_cast<QSlider *>(w) || qobject_cast<QComboBox *>(w) ||
           qobject_cast<QLineEdit *>(w) || qobject_cast<QPlainTextEdit *>(w) ||
           qobject_cast<QTextEdit *>(w) || qobject_cast<QListWidget *>(w);
}
void inputs(QLayoutItem *item, QList<QWidget *> &result)
{
    if (!item)
        return;
    if (auto *w = item->widget()) {
        if (inputWidget(w)) {
            result.append(w);
            return;
        }
        if (w->layout())
            for (int i = 0; i < w->layout()->count(); ++i)
                inputs(w->layout()->itemAt(i), result);
    } else if (auto *layout = item->layout())
        for (int i = 0; i < layout->count(); ++i)
            inputs(layout->itemAt(i), result);
}
struct SemanticWalk {
    QList<QWidget *> widgets;
    QSet<QWidget *> visited, ownedLabels;
    QHash<QWidget *, QString> labels;
    void widget(QWidget *w)
    {
        if (!w || visited.contains(w))
            return;
        visited.insert(w);
        widgets.append(w);
        if (auto *label = qobject_cast<QLabel *>(w))
            if (label->buddy()) {
                labels[label->buddy()] = plain(label->text());
                ownedLabels.insert(label);
            }
        if (inputWidget(w))
            return; // Never traverse combo/list internal editors.
        if (auto *area = qobject_cast<QScrollArea *>(w))
            widget(area->widget());
        layout(w->layout());
    }
    void item(QLayoutItem *i)
    {
        if (!i)
            return;
        if (i->widget())
            widget(i->widget());
        else
            layout(i->layout());
    }
    void layout(QLayout *l)
    {
        if (!l)
            return;
        if (auto *form = qobject_cast<QFormLayout *>(l)) {
            for (int row = 0; row < form->rowCount(); ++row) {
                auto *labelItem = form->itemAt(row, QFormLayout::LabelRole);
                auto *field = form->itemAt(row, QFormLayout::FieldRole);
                auto *label = labelItem ? qobject_cast<QLabel *>(labelItem->widget()) : nullptr;
                QList<QWidget *> fields;
                inputs(field, fields);
                if (label && fields.size() == 1) {
                    labels[fields.first()] = plain(label->text());
                    ownedLabels.insert(label);
                }
                item(labelItem);
                item(field);
                item(form->itemAt(row, QFormLayout::SpanningRole));
            }
        } else if (auto *grid = qobject_cast<QGridLayout *>(l)) {
            QList<QPair<QPair<int, int>, int>> order;
            for (int i = 0; i < grid->count(); ++i) {
                int row, col, rs, cs;
                grid->getItemPosition(i, &row, &col, &rs, &cs);
                order.append({{row, col}, i});
            }
            std::stable_sort(order.begin(), order.end(),
                             [](const auto &a, const auto &b) { return a.first < b.first; });
            for (const auto &entry : order)
                item(grid->itemAt(entry.second));
        } else
            for (int i = 0; i < l->count(); ++i)
                item(l->itemAt(i));
    }
};
QJsonObject uiFor(QWidget *w, QWidget *root)
{
    QJsonObject ui;
    const QList<QPair<QString, QString>> strings = {
        {"group", "Group"},         {"row", "Row"},           {"role", "Role"},     {"for", "For"},
        {"component", "Component"}, {"emphasis", "Emphasis"}, {"entity", "Entity"}, {"alt", "Alt"}};
    for (const auto &key : strings) {
        QVariant value = w->property(qPrintable("settingsUi" + key.second));
        if (key.first == "group")
            for (auto *p = w->parentWidget(); !value.isValid() && p;
                 p = p == root ? nullptr : p->parentWidget())
                value = p->property("settingsUiGroup");
        if (value.type() == QVariant::String && !value.toString().isEmpty())
            ui[key.first] = value.toString();
    }
    auto order = w->property("settingsUiOrder");
    if (order.type() == QVariant::Int)
        ui["order"] = order.toInt();
    auto collapsible = w->property("settingsUiCollapsible");
    if (collapsible.type() == QVariant::Bool)
        ui["collapsible"] = collapsible.toBool();
    const auto condition = w->property("settingsUiVisibleWhen").toMap();
    if (condition.value("name").type() == QVariant::String && condition.contains("equals")) {
        auto v = condition.value("equals");
        if (v.type() == QVariant::String || v.type() == QVariant::Bool ||
            v.type() == QVariant::Int ||
            (v.type() == QVariant::Double && std::isfinite(v.toDouble())))
            ui["visibleWhen"] = QJsonObject{{"name", condition["name"].toString()},
                                            {"equals", QJsonValue::fromVariant(v)}};
    }
    return ui;
}
} // namespace
bool buildingForm()
{
    return formDepth > 0;
}
FormScope::FormScope()
{
    ++formDepth;
}
FormScope::~FormScope()
{
    --formDepth;
}
bool open(const QString &page)
{
    if (buildingForm() || qEnvironmentVariableIsSet("LQUI_SETTINGS_LEGACY"))
        return false;
    const QString launcher = QDir::homePath() + "/.local/bin/kylin-lqui-settings";
    if (!QFileInfo(launcher).isExecutable())
        return false;
    auto bus = QDBusConnection::sessionBus();
    if (bus.interface() &&
        bus.interface()->isServiceRegistered("org.kylin.Lqui.Settings").value()) {
        auto message = QDBusMessage::createMethodCall("org.kylin.Lqui.Settings", "/Settings",
                                                      "org.kylin.Lqui.Settings", "Open");
        message.setArguments({page});
        bus.asyncCall(message);
        return true;
    }
    return QProcess::startDetached(launcher, {"--page", page});
}
Bridge::Bridge(QString name, Factory f, CatalogFactory c, QObject *parent)
    : QObject(parent), module(std::move(name)), factory(std::move(f)), catalog(std::move(c))
{
}
bool Bridge::registerOnSession()
{
    registered = QDBusConnection::sessionBus().registerObject(
        "/org/kylin/Lqui/Settings", this, QDBusConnection::ExportScriptableSlots);
    return registered;
}
Bridge::~Bridge()
{
    if (registered)
        QDBusConnection::sessionBus().unregisterObject("/org/kylin/Lqui/Settings");
}
QString Bridge::Catalog()
{
    return json({{"ok", true}, {"module", module}, {"pages", catalog()}});
}
QString Bridge::controlId(QWidget *widget)
{
    QString id = widget->property("lquiControlId").toString();
    if (id.isEmpty()) {
        id = QString::number(nextId++);
        widget->setProperty("lquiControlId", id);
        controls[id] = widget;
        connect(widget, &QObject::destroyed, this, [this, id, widget] {
            controls.remove(id);
            previews.remove(widget);
        });
    }
    return id;
}
QString Bridge::label(QWidget *widget, QWidget *root) const
{
    if (auto *button = qobject_cast<QAbstractButton *>(widget))
        if (!button->text().isEmpty() && !button->property("color").isValid())
            return plain(button->text());
    if (!widget->accessibleName().isEmpty())
        return plain(widget->accessibleName());
    for (QWidget *field = widget; field && field != root; field = field->parentWidget()) {
        auto *parent = field->parentWidget();
        if (parent)
            if (auto *form = qobject_cast<QFormLayout *>(parent->layout()))
                if (auto *text = qobject_cast<QLabel *>(form->labelForField(field)))
                    return plain(text->text());
        if (parent && parent->layout()) {
            const int index = parent->layout()->indexOf(field);
            for (int i = index - 1; i >= 0; --i)
                if (auto *text = qobject_cast<QLabel *>(parent->layout()->itemAt(i)->widget()))
                    if (!text->text().isEmpty())
                        return plain(text->text());
        }
    }
    if (!widget->toolTip().isEmpty())
        return plain(widget->toolTip());
    return widget->objectName().isEmpty() ? QStringLiteral("选项") : widget->objectName();
}
QJsonObject Bridge::snapshot(const QString &page)
{
    bool valid = false;
    for (const auto &v : catalog())
        if (v.toObject().value("id").toString() == page)
            valid = true;
    if (!valid)
        return {{"ok", false}, {"error", "设置页不存在，请刷新分类"}};
    QPointer<QWidget> root;
    {
        FormScope scope;
        root = factory(page);
        roots[page] = root;
    }
    if (!root)
        return {{"ok", false}, {"error", "模块未提供此设置页"}};
    QJsonArray fields;
    bool dirty = false;
    QList<QWidget *> widgets{root};
    widgets.append(root->findChildren<QWidget *>());
    const bool semantic = root->property("settingsUiVersion").type() == QVariant::Int &&
                          root->property("settingsUiVersion").toInt() == 1;
    SemanticWalk walk;
    if (semantic) {
        walk.widget(root);
        for (auto *w : widgets)
            if (!walk.visited.contains(w))
                walk.widget(w);
        widgets = walk.widgets;
    }
    for (auto *w : widgets) {
        dirty |= w->property("settingsDirty").toBool();
        if (w != root && !w->isVisibleTo(root))
            continue;
        bool internal = false;
        for (auto *p = w->parentWidget(); p && p != root; p = p->parentWidget())
            if (p->isWindow() || qobject_cast<QComboBox *>(p) ||
                qobject_cast<QAbstractSpinBox *>(p) || qobject_cast<QAbstractItemView *>(p) ||
                qobject_cast<QTextEdit *>(p) || qobject_cast<QPlainTextEdit *>(p) ||
                p->objectName() == "liquidDialogTitlebar" ||
                (semantic &&
                 (inputWidget(p) ||
                  (!p->property("settingsPreviewRole").toString().isEmpty() && !inputWidget(w)))))
                internal = true;
        if (internal)
            continue;
        if (semantic && walk.ownedLabels.contains(w))
            continue;
        QJsonObject field{{"id", controlId(w)},
                          {"name", w->objectName()},
                          {"label", label(w, root)},
                          {"enabled", w->isEnabled()},
                          {"help", w->property("settingsHelp").toString().isEmpty()
                                       ? w->toolTip()
                                       : w->property("settingsHelp").toString()}};
        if (semantic) {
            auto ui = uiFor(w, root);
            if (!ui.isEmpty())
                field["ui"] = ui;
            if (!w->property("settingsUiLabel").toString().isEmpty())
                field["label"] = w->property("settingsUiLabel").toString();
            else if (!w->accessibleName().isEmpty())
                field["label"] = plain(w->accessibleName());
            else if (walk.labels.contains(w))
                field["label"] = walk.labels.value(w);
        }
        if (semantic && !w->property("settingsPreviewRole").toString().isEmpty()) {
            field["kind"] = "preview";
            QPixmap picture;
            QString status = w->property("settingsPreviewAlt").toString();
            QList<QLabel *> labels;
            if (auto *text = qobject_cast<QLabel *>(w))
                labels.append(text);
            else
                labels = w->findChildren<QLabel *>();
            for (auto *text : labels)
                if (text->isVisibleTo(root) && text->pixmap() && !text->pixmap()->isNull()) {
                    picture = *text->pixmap();
                    break;
                }
            if (picture.isNull())
                for (auto *text : labels)
                    if (text->isVisibleTo(root) && !text->text().isEmpty())
                        status = text->text();
            QString encoded;
            const qint64 key = picture.isNull() ? 0 : picture.cacheKey();
            if (auto *cached = previews.object(w); cached && cached->first == key) {
                encoded = cached->second;
                if (encoded.isEmpty() && !picture.isNull())
                    status = "预览不可用：编码失败或超过大小限制。";
            } else if (!picture.isNull()) {
                auto image = picture.toImage();
                if (image.width() > 1360 || image.height() > 800)
                    image = image.scaled(1360, 800, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                setProperty("previewEncodeCount", property("previewEncodeCount").toInt() + 1);
                QByteArray bytes;
                QBuffer buffer(&bytes);
                buffer.open(QIODevice::WriteOnly);
                image.save(&buffer, "PNG");
                if (!bytes.isEmpty() && bytes.size() <= 2 * 1024 * 1024)
                    encoded = QString::fromLatin1(bytes.toBase64());
                else
                    status = "预览不可用：编码失败或超过大小限制。";
                if (previews.size() >= 4)
                    previews.remove(previews.keys().first());
                previews.insert(w, new QPair<qint64, QString>(key, encoded),
                                qMax(1, encoded.size() * 2 / 1024 + 1));
            }
            field["value"] = encoded;
            field["previewStatus"] = status;
            const auto bounds = w->property("settingsPreviewGeometry").toRect();
            if (bounds.isValid())
                field["previewRect"] =
                    QJsonArray{bounds.x(), bounds.y(), bounds.width(), bounds.height()};
        } else if (w->objectName() == "settingsPreview") {
            field["kind"] = "preview";
            field["label"] = "候选窗预览";
            QByteArray bytes;
            QBuffer buffer(&bytes);
            buffer.open(QIODevice::WriteOnly);
            QImage image = w->grab().toImage();
            const qreal dpr = qMax<qreal>(1, image.devicePixelRatio());
            const int nativeWidth = qMax(1, image.width());
            // Grabbed in device pixels; the settings app draws it 1:1 on device
            // pixels. previewScale = image pixels per device pixel (<1 only when
            // shrunk to fit the size limit). Pre-shrinking to 680 px and then
            // enlarging it again in the page made the preview blurry.
            if (image.width() > 1360 || image.height() > 800)
                image = image.scaled(1360, 800, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            image.save(&buffer, "PNG");
            field["value"] = QString::fromLatin1(bytes.toBase64());
            Q_UNUSED(dpr);
            field["previewScale"] = qreal(image.width()) / nativeWidth;
        } else if (auto *check = qobject_cast<QCheckBox *>(w)) {
            field["kind"] = "boolean";
            field["value"] = check->isChecked();
        } else if (auto *radio = qobject_cast<QRadioButton *>(w)) {
            field["kind"] = "boolean";
            field["value"] = radio->isChecked();
        } else if (auto *slider = qobject_cast<QSlider *>(w)) {
            field["kind"] = "number";
            field["value"] = slider->value();
            field["min"] = slider->minimum();
            field["max"] = slider->maximum();
            field["step"] = slider->singleStep();
            field["suffix"] = slider->property("settingsSuffix").toString();
            field["valueLabels"] =
                QJsonArray::fromStringList(slider->property("settingsValueLabels").toStringList());
        } else if (auto *spin = qobject_cast<QSpinBox *>(w)) {
            field["kind"] = "number";
            field["value"] = spin->value();
            field["min"] = spin->minimum();
            field["max"] = spin->maximum();
            field["step"] = spin->singleStep();
            field["suffix"] = spin->suffix();
        } else if (auto *spin = qobject_cast<QDoubleSpinBox *>(w)) {
            field["kind"] = "number";
            field["value"] = spin->value();
            field["min"] = spin->minimum();
            field["max"] = spin->maximum();
            field["step"] = spin->singleStep();
            field["decimals"] = spin->decimals();
            field["suffix"] = spin->suffix();
        } else if (auto *combo = qobject_cast<QComboBox *>(w)) {
            field["kind"] = "choice";
            field["value"] = combo->currentIndex();
            QJsonArray options, allowed;
            for (int i = 0; i < combo->count(); ++i) {
                options.append(combo->itemText(i));
                allowed.append(bool(combo->model()->flags(combo->model()->index(
                                        i, combo->modelColumn(), combo->rootModelIndex())) &
                                    Qt::ItemIsEnabled));
            }
            field["options"] = options;
            field["optionsEnabled"] = allowed;
            field["editable"] = combo->isEditable();
            field["text"] = combo->currentText();
        } else if (auto *edit = qobject_cast<QLineEdit *>(w)) {
            field["kind"] = "text";
            field["value"] = edit->echoMode() == QLineEdit::Normal ? edit->text() : QString();
            field["placeholder"] = edit->placeholderText();
            field["maxLength"] = edit->maxLength();
            field["readOnly"] = edit->isReadOnly();
            field["secret"] = edit->echoMode() != QLineEdit::Normal;
        } else if (auto *tabs = qobject_cast<QTabBar *>(w)) {
            field["kind"] = "tabs";
            field["label"] = "分类";
            field["value"] = tabs->currentIndex();
            QJsonArray options;
            for (int i = 0; i < tabs->count(); ++i)
                options.append(tabs->tabText(i));
            field["options"] = options;
        } else if (auto *edit = qobject_cast<QPlainTextEdit *>(w)) {
            field["kind"] = "multiline";
            field["value"] = edit->toPlainText();
            field["readOnly"] = edit->isReadOnly();
        } else if (auto *edit = qobject_cast<QTextEdit *>(w)) {
            field["kind"] = edit->isReadOnly() ? "note" : "multiline";
            field["value"] = edit->toPlainText();
            field["readOnly"] = edit->isReadOnly();
        } else if (auto *list = qobject_cast<QListWidget *>(w)) {
            field["kind"] = "list";
            field["multiple"] = list->selectionMode() == QAbstractItemView::ExtendedSelection ||
                                list->selectionMode() == QAbstractItemView::MultiSelection;
            QJsonArray items;
            for (int i = 0; i < list->count(); ++i) {
                const auto *item = list->item(i);
                items.append(QJsonObject{{"text", item->text()},
                                         {"selected", item->isSelected()},
                                         {"checkable", item->data(Qt::CheckStateRole).isValid()},
                                         {"checked", item->checkState() == Qt::Checked},
                                         {"enabled", bool(item->flags() & Qt::ItemIsEnabled)}});
            }
            field["items"] = items;
            field["value"] = list->currentRow();
        } else if (auto *button = qobject_cast<QAbstractButton *>(w)) {
            const QString title = plain(button->text());
            if (title.isEmpty() && button->toolTip().isEmpty() &&
                button->accessibleName().isEmpty())
                continue;
            if (title == "关闭" || title == "Close" || title == "取消" || title == "Cancel" ||
                title == "×" || title == "−")
                continue;
            // A host dialog's own close buttons (保存并关闭, 关闭（不保存预览）) have
            // nothing to close once the page is embedded in the settings app.
            if (auto *box = qobject_cast<QDialogButtonBox *>(button->parentWidget())) {
                const auto role = box->buttonRole(button);
                if (role == QDialogButtonBox::AcceptRole || role == QDialogButtonBox::RejectRole)
                    continue;
            }
            if (button->property("color").isValid())
                field["label"] = field["label"].toString() + " · " + title;
            field["kind"] = button->isCheckable() ? "toggle" : "action";
            field["value"] = button->isChecked();
        } else if (auto *text = qobject_cast<QLabel *>(w)) {
            const bool statusField = semantic && (w->property("settingsUiRole") == "status" ||
                                                  w->property("settingsUiRole") == "warning");
            if ((text->text().isEmpty() && !statusField) || text->pixmap() ||
                w->property("sliderValue").toBool())
                continue;
            // Form labels are already associated with their input, so avoid duplicates.
            auto *parent = w->parentWidget();
            if (auto *form = qobject_cast<QFormLayout *>(parent ? parent->layout() : nullptr)) {
                int row = -1;
                QFormLayout::ItemRole role = QFormLayout::SpanningRole;
                form->getWidgetPosition(w, &row, &role);
                if (row >= 0 && role == QFormLayout::LabelRole)
                    continue;
            }
            field["kind"] = (w->objectName() == "cardHeading" || w->objectName() == "pageHeading" ||
                             w->property("settingsSection").toBool() ||
                             w->property("settingsSectionTitle").toBool())
                                ? "heading"
                                : "note";
            field["value"] = text->text();
        } else if (auto *group = qobject_cast<QGroupBox *>(w)) {
            if (group->title().isEmpty())
                continue;
            field["kind"] = "heading";
            field["value"] = group->title();
        } else
            continue;
        fields.append(field);
    }
    QJsonObject result{{"ok", true},     {"module", module},
                       {"page", page},   {"fields", fields},
                       {"dirty", dirty}, {"modalActive", bool(QApplication::activeModalWidget())}};
    if (root->property("lquiDiscardOnLeave").toBool())
        result["discardOnLeave"] = true;
    if (root->property("settingsCommit").isValid()) {
        result["commitControl"] = root->property("settingsCommit").toString();
        bool applying = false;
        for (auto *w : widgets) {
            applying |= w->property("settingsApplyBusy").toBool();
            const auto issue = w->property("settingsIssue").toString();
            if (!issue.isEmpty())
                result["draftIssue"] = issue;
        }
        result["applying"] = applying;
    }
    if (semantic) {
        QJsonArray groups;
        for (const auto &v : root->property("settingsUiGroups").toList()) {
            const auto group = v.toMap();
            QJsonObject item;
            for (const QString &key : {"key", "title"})
                if (group.value(key).type() == QVariant::String)
                    item[key] = group.value(key).toString();
            for (const QString &key : {"order", "columns"})
                if (group.value(key).type() == QVariant::Int)
                    item[key] = group.value(key).toInt();
            groups.append(item);
        }
        result["ui"] = QJsonObject{{"version", 1}, {"layout", "grouped"}, {"groups", groups}};
    }
    return result;
}
QString Bridge::Page(const QString &page)
{
    return json(snapshot(page));
}
QString Bridge::Discard(const QString &page)
{
    auto root = roots.value(page);
    if (root && root->property("settingsCommit").isValid()) {
        if (root->property("settingsApplyBusy").toBool())
            return error("请等待应用操作完成。");
        for (auto *w : root->findChildren<QWidget *>())
            if (w->property("settingsApplyBusy").toBool())
                return error("请等待应用操作完成。");
        if (root->isVisible() || QApplication::activeModalWidget())
            return error("请先完成当前操作。");
    }
    if (root && root->property("lquiDiscardOnLeave").toBool() && !root->isVisible() &&
        !QApplication::activeModalWidget()) {
        roots.remove(page);
        delete root.data();
    }
    return json({{"ok", true}});
}
QString Bridge::Set(const QString &page, const QString &id, const QString &encoded)
{
    auto root = roots.value(page);
    auto widget = controls.value(id);
    if (!root || !widget || !(root == widget || root->isAncestorOf(widget)))
        return error("设置项已经刷新，请重试");
    if (!widget->isEnabled() || QApplication::activeModalWidget())
        return error("请先完成当前确认或等待设置就绪");
    const auto data = QJsonDocument::fromJson(encoded.toUtf8());
    if (!data.isObject() || !data.object().contains("value"))
        return error("无效的设置值");
    const auto value = data.object()["value"];
    if (auto *check = qobject_cast<QAbstractButton *>(widget.data())) {
        if (!check->isCheckable() || !value.isBool())
            return error("无效的开关值");
        if (check->isChecked() != value.toBool())
            check->click();
    } else if (auto *spin = qobject_cast<QSpinBox *>(widget.data())) {
        if (!value.isDouble() || qFloor(value.toDouble()) != value.toDouble() ||
            value.toDouble() < spin->minimum() || value.toDouble() > spin->maximum())
            return error("数值超出范围");
        spin->setValue(value.toInt());
    } else if (auto *spin = qobject_cast<QDoubleSpinBox *>(widget.data())) {
        if (!value.isDouble() || value.toDouble() < spin->minimum() ||
            value.toDouble() > spin->maximum())
            return error("数值超出范围");
        spin->setValue(value.toDouble());
    } else if (auto *slider = qobject_cast<QSlider *>(widget.data())) {
        if (!value.isDouble() || qFloor(value.toDouble()) != value.toDouble() ||
            value.toDouble() < slider->minimum() || value.toDouble() > slider->maximum())
            return error("数值超出范围");
        slider->setValue(value.toInt());
        if (widget)
            QMetaObject::invokeMethod(slider, "sliderReleased", Qt::DirectConnection);
    } else if (auto *combo = qobject_cast<QComboBox *>(widget.data())) {
        if (value.isString() && combo->isEditable()) {
            if (!combo->lineEdit())
                return error("此设置项不可编辑");
            if (value.toString().size() > combo->lineEdit()->maxLength())
                return error("文本过长");
            combo->setEditText(value.toString());
            if (widget && combo->lineEdit())
                QMetaObject::invokeMethod(combo->lineEdit(), "editingFinished",
                                          Qt::DirectConnection);
        } else {
            const int index = value.toInt(-1);
            if (index < 0 || index >= combo->count() ||
                !(combo->model()->flags(
                      combo->model()->index(index, combo->modelColumn(), combo->rootModelIndex())) &
                  Qt::ItemIsEnabled))
                return error("选项已经变化或不可用，请刷新");
            combo->setCurrentIndex(index);
            if (widget)
                QMetaObject::invokeMethod(combo, "activated", Qt::DirectConnection, Q_ARG(int, index));
        }
    } else if (auto *edit = qobject_cast<QLineEdit *>(widget.data())) {
        if (edit->isReadOnly() || !value.isString() || value.toString().size() > edit->maxLength())
            return error("无效的文本值");
        edit->setText(value.toString());
        if (widget)
            QMetaObject::invokeMethod(edit, "editingFinished", Qt::DirectConnection);
    } else if (auto *tabs = qobject_cast<QTabBar *>(widget.data())) {
        const int index = value.toInt(-1);
        if (index < 0 || index >= tabs->count() || !tabs->isTabEnabled(index))
            return error("无效的分类");
        tabs->setCurrentIndex(index);
    } else if (auto *edit = qobject_cast<QPlainTextEdit *>(widget.data())) {
        if (!value.isString() || edit->isReadOnly() || value.toString().size() > 1048576)
            return error("无效的文本");
        edit->setPlainText(value.toString());
    } else if (auto *edit = qobject_cast<QTextEdit *>(widget.data())) {
        if (!value.isString() || edit->isReadOnly() || value.toString().size() > 1048576)
            return error("无效的文本");
        edit->setPlainText(value.toString());
    } else if (auto *list = qobject_cast<QListWidget *>(widget.data())) {
        if (!value.isObject())
            return error("无效的列表值");
        const auto change = value.toObject();
        const int row = change["row"].toInt(-1);
        if (row < 0 || row >= list->count())
            return error("列表内容已变化，请刷新");
        auto *item = list->item(row);
        if (!(item->flags() & Qt::ItemIsEnabled))
            return error("此项目不可修改");
        if (change.contains("checked")) {
            if (!item->data(Qt::CheckStateRole).isValid() || !change["checked"].isBool())
                return error("项目不可勾选");
            item->setCheckState(change["checked"].toBool() ? Qt::Checked : Qt::Unchecked);
        } else if (change.contains("selectedRows")) {
            if (!change["selectedRows"].isArray())
                return error("无效的选择");
            const auto rows = change["selectedRows"].toArray();
            if (list->selectionMode() == QAbstractItemView::SingleSelection && rows.size() > 1)
                return error("此列表只能选择一项");
            QItemSelection selection;
            for (const auto &entry : rows) {
                const int selected = entry.toInt(-1);
                if (selected < 0 || selected >= list->count() ||
                    !(list->item(selected)->flags() & Qt::ItemIsEnabled))
                    return error("无效的列表项");
                const auto index = list->model()->index(selected, 0);
                selection.select(index, index);
            }
            list->setCurrentRow(row, QItemSelectionModel::NoUpdate);
            if (!widget)
                return json(snapshot(page));
            if (list->selectionModel())
                list->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect);
        } else {
            if (!change["selected"].isBool())
                return error("无效的选择");
            if (list->selectionMode() == QAbstractItemView::SingleSelection)
                list->clearSelection();
            if (!widget)
                return json(snapshot(page));
            list->setCurrentRow(row, QItemSelectionModel::NoUpdate);
            if (!widget)
                return json(snapshot(page));
            if (auto *liveItem = list->item(row))
                liveItem->setSelected(change["selected"].toBool());
        }
    } else
        return error("此设置项不可修改");
    return json(snapshot(page));
}
QString Bridge::Activate(const QString &page, const QString &id)
{
    auto root = roots.value(page);
    auto widget = controls.value(id);
    auto *button = qobject_cast<QAbstractButton *>(widget.data());
    if (!root || !button || !root->isAncestorOf(button) || !button->isEnabled())
        return error("操作暂时不可用");
    if (QApplication::activeModalWidget())
        return error("请先完成当前确认");
    QTimer::singleShot(0, button, [button] { button->click(); });
    return json({{"ok", true}, {"queued", true}});
}
} // namespace LquiSettings
