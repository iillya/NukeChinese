// Included only by an explicitly requested diagnostic build, never release.
// Default inventory reads widget properties on the GUI thread. GUI regression
// below is a separate opt-in for a disposable test session.
#include <QtCore/QJsonArray>
#include <QtWidgets/QGraphicsView>
#include <QtWidgets/QGraphicsTextItem>
#include <QtWidgets/QGraphicsSimpleTextItem>
#include <memory>
static void openWidthProbePanels() {
    if (qEnvironmentVariable("NUKE_CHINESE_WIDTH_PROBE") != QLatin1String("1")) return;
    HMODULE python = GetModuleHandleW(L"python311.dll");
    using Ensure = int(__cdecl*)();
    using Release = void(__cdecl*)(int);
    using Run = int(__cdecl*)(const char*);
    auto ensure = reinterpret_cast<Ensure>(python ? GetProcAddress(python, "PyGILState_Ensure") : nullptr);
    auto release = reinterpret_cast<Release>(python ? GetProcAddress(python, "PyGILState_Release") : nullptr);
    auto run = reinterpret_cast<Run>(python ? GetProcAddress(python, "PyRun_SimpleString") : nullptr);
    int result = -2;
    if (ensure && release && run) {
        const int gil = ensure();
        result = run("import nuke\n"
            "card = nuke.toNode('Card1')\n"
            "if card is not None: nuke.show(card)\n"
            "viewer = nuke.toNode('Viewer1')\n"
            "if viewer is not None: nuke.show(viewer)\n"
            "try:\n"
            "    shuffle = nuke.toNode('WidthProbeShuffle') or nuke.createNode('Shuffle', inpanel=False)\n"
            "    nuke.show(shuffle)\n"
            "except Exception:\n"
            "    pass\n"
            "prefs = nuke.toNode('preferences')\n"
            "if prefs is not None: nuke.show(prefs)\n"
            "nuke.showSettings()\n");
        release(gil);
    }
    QSaveFile output(g_plugInDir + QStringLiteral("/../extraction/width_action.json"));
    if (output.open(QIODevice::WriteOnly)) {
        output.write(QJsonDocument(QJsonObject{{"python_loaded", python != nullptr},
            {"python_result", result}}).toJson());
        output.commit();
    }
}

static void saveWidthProbe() {
    if (qEnvironmentVariable("NUKE_CHINESE_WIDTH_PROBE") != QLatin1String("1")) return;
    QJsonArray tabs;
    QJsonArray labels;
    QJsonArray menuActions;
    QJsonArray controls;
    for (const auto& guarded : guardedObjects(QApplication::allWidgets())) {
        QWidget* widget = guarded;
        if (!widget || !widget->isVisible()) continue;
        if (auto* menu = qobject_cast<QMenuBar*>(widget)) {
            for (QAction* action : menu->actions()) {
                if (!action || !action->isVisible()) continue;
                const QString source = action->text();
                const QString translation = translated(source);
                const QString display = translation.isEmpty() ? source : translation;
                const QRect bounds = menu->actionGeometry(action);
                menuActions.append(QJsonObject{{"source", source}, {"translation", display},
                    {"rect_width", bounds.width()}, {"rect_x", bounds.x()},
                    {"source_width", menu->fontMetrics().horizontalAdvance(source)},
                    {"translated_width", menu->fontMetrics().horizontalAdvance(display)},
                    {"object", menu->objectName()}});
            }
        }
        if (auto* bar = qobject_cast<QTabBar*>(widget)) {
            QJsonArray entries;
            for (int i = 0; i < bar->count() && i < 100; ++i) {
                const QString source = bar->tabText(i);
                const QString translation = translated(source);
                const QString display = translation.isEmpty() ? source : translation;
                const QRect rect = bar->tabRect(i);
                entries.append(QJsonObject{{"source", source}, {"translation", display},
                    {"rect_width", rect.width()},
                    {"source_width", bar->fontMetrics().horizontalAdvance(source)},
                    {"translated_width", bar->fontMetrics().horizontalAdvance(display)},
                    {"left_button_width", bar->tabButton(i, QTabBar::LeftSide) ?
                        bar->tabButton(i, QTabBar::LeftSide)->width() : 0},
                    {"right_button_width", bar->tabButton(i, QTabBar::RightSide) ?
                        bar->tabButton(i, QTabBar::RightSide)->width() : 0}});
            }
            tabs.append(QJsonObject{{"class", widget->metaObject()->className()},
                {"object", widget->objectName()},
                {"parent", widget->parentWidget() ? widget->parentWidget()->metaObject()->className() : ""},
                {"width", widget->width()}, {"entries", entries}});
        }
        if (auto* combo = qobject_cast<QComboBox*>(widget)) {
            const QString source = combo->currentText();
            const QString display = translatedUncached(source);
            QStyleOptionComboBox option;
            option.initFrom(combo);
            option.currentText = source;
            const int available = combo->style()->subControlRect(QStyle::CC_ComboBox,
                &option, QStyle::SC_ComboBoxEditField, combo).width();
            if (!display.isEmpty() && controls.size() < 2000)
                controls.append(QJsonObject{{"kind", "combo"}, {"source", source},
                    {"translation", display}, {"available", available},
                    {"required", combo->fontMetrics().horizontalAdvance(display)},
                    {"minimum_width", combo->minimumWidth()}, {"width", combo->width()},
                    {"class", widget->metaObject()->className()}});
        }
        if (auto* button = qobject_cast<QAbstractButton*>(widget)) {
            const QString source = button->text();
            const QString display = translatedUncached(source);
            const int sourceWidth = button->fontMetrics().horizontalAdvance(source);
            if (!display.isEmpty() && source.size() >= 2 &&
                button->sizeHint().width() >= sourceWidth + 4 && controls.size() < 2000) {
                const int available = button->width() -
                    qMax(0, button->sizeHint().width() - sourceWidth);
                controls.append(QJsonObject{{"kind", "button"}, {"source", source},
                    {"translation", display}, {"available", available},
                    {"required", button->fontMetrics().horizontalAdvance(display)},
                    {"minimum_width", button->minimumWidth()}, {"width", button->width()},
                    {"class", widget->metaObject()->className()}});
            }
        }
        if (auto* label = qobject_cast<QLabel*>(widget)) {
            const QString source = label->text();
            const QString display = translatedUncached(source);
            if ((display.isEmpty() && !source.contains(QLatin1String("render params"), Qt::CaseInsensitive) &&
                !source.contains(QLatin1String("geometry"), Qt::CaseInsensitive) &&
                !source.contains(QLatin1String("increment"), Qt::CaseInsensitive) &&
                !source.contains(QLatin1String("downrez"), Qt::CaseInsensitive)) ||
                labels.size() >= 1500) continue;
            labels.append(QJsonObject{{"source", source}, {"translation", display},
                {"class", widget->metaObject()->className()}, {"object", widget->objectName()},
                {"parent", widget->parentWidget() ? widget->parentWidget()->metaObject()->className() : ""},
                {"width", widget->width()}, {"contents_width", label->contentsRect().width()},
                {"minimum_width", widget->minimumWidth()}, {"maximum_width", widget->maximumWidth()},
                {"size_hint_width", widget->sizeHint().width()},
                {"source_width", label->fontMetrics().horizontalAdvance(source)},
                {"translated_width", label->fontMetrics().horizontalAdvance(display)},
                {"paint_hits", g_labelPaintHits.value(source)},
                {"word_wrap", label->wordWrap()}, {"alignment", int(label->alignment())}});
        }
    }
    QSaveFile output(g_plugInDir + QStringLiteral("/../extraction/width_geometry.json"));
    if (output.open(QIODevice::WriteOnly)) {
        output.write(QJsonDocument(QJsonObject{{"tabs", tabs}, {"labels", labels},
            {"menu_actions", menuActions}, {"controls", controls}}).toJson());
        output.commit();
    }
}
static void saveNodeSceneProbe() {
    if (qEnvironmentVariable("NUKE_CHINESE_NODE_PROBE") != QLatin1String("1")) return;
    QJsonArray widgetClasses;
    QJsonArray dagWidgets;
    QJsonArray graphics;
    QJsonArray quickTexts;
    for (const auto& guarded : guardedObjects(QApplication::allWidgets())) {
        QWidget* widget = guarded;
        if (!widget || !widget->isVisible()) continue;
        widgetClasses.append(QString::fromLatin1(widget->metaObject()->className()));
        const QString className = QString::fromLatin1(widget->metaObject()->className());
        if (className.contains(QLatin1String("DAG"))) {
            QString paintDeviceAddress;
            QString paintDeviceClass;
            if (className == QLatin1String("DAG_Window")) {
                using HostPaintDevice = QPaintDevice* (__fastcall*)(const void*);
                HMODULE ui = GetModuleHandleW(L"UI.dll");
                auto hostPaintDevice = reinterpret_cast<HostPaintDevice>(ui ? GetProcAddress(ui,
                    "?paintDevice@GLWidget@UI@Foundry@@QEBAPEAVQPaintDevice@@XZ") : nullptr);
                if (hostPaintDevice) {
                    QPaintDevice* device = hostPaintDevice(widget);
                    paintDeviceAddress = QString::number(reinterpret_cast<quintptr>(device));
                    if (device) paintDeviceClass = QString::fromLatin1(typeid(*device).name());
                }
            }
            dagWidgets.append(QJsonObject{{"class", className},
                {"object", widget->objectName()}, {"width", widget->width()},
                {"height", widget->height()}, {"children", widget->children().size()},
                {"paint_device_address", paintDeviceAddress},
                {"paint_device_class", paintDeviceClass}});
            widget->repaint();
        }
        auto* view = qobject_cast<QGraphicsView*>(widget);
        if (!view || !view->scene()) continue;
        QJsonArray texts;
        int total = 0;
        for (QGraphicsItem* item : view->scene()->items()) {
            if (++total > 10000) break;
            QString source;
            if (auto* rich = dynamic_cast<QGraphicsTextItem*>(item)) source = rich->toPlainText();
            if (auto* simple = dynamic_cast<QGraphicsSimpleTextItem*>(item)) source = simple->text();
            if (!source.isEmpty() && texts.size() < 300)
                texts.append(QJsonObject{{"source", source},
                    {"candidate", translatedUncached(source)},
                    {"type", item->type()}});
        }
        graphics.append(QJsonObject{{"class", widget->metaObject()->className()},
            {"object", widget->objectName()}, {"items", total}, {"texts", texts}});
        view->viewport()->repaint();
    }
    std::vector<QPointer<QQuickItem>> items;
    for (const auto& guarded : guardedObjects(QApplication::allWidgets())) {
        if (auto* widget = qobject_cast<QQuickWidget*>(guarded.data()))
            items.push_back(widget->rootObject());
    }
    for (QWindow* window : QGuiApplication::allWindows()) {
        if (auto* quick = qobject_cast<QQuickWindow*>(window))
            items.push_back(quick->contentItem());
    }
    int quickCount = 0;
    while (!items.empty() && quickCount < 10000) {
        QPointer<QQuickItem> item = items.back();
        items.pop_back();
        if (!item || !item->isVisible()) continue;
        ++quickCount;
        if (item->inherits("QQuickText") && quickTexts.size() < 300) {
            const QString source = item->property("text").toString();
            quickTexts.append(QJsonObject{{"source", source},
                {"candidate", translatedUncached(source)},
                {"class", item->metaObject()->className()}});
        }
        for (QQuickItem* child : item->childItems()) items.push_back(child);
    }
    QSaveFile output(g_plugInDir + QStringLiteral("/../extraction/node_scene.json"));
    if (output.open(QIODevice::WriteOnly)) {
        output.write(QJsonDocument(QJsonObject{{"widget_classes", widgetClasses},
            {"dag_widgets", dagWidgets},
            {"graphics", graphics}, {"quick_count", quickCount},
            {"quick_texts", quickTexts}}).toJson());
        output.commit();
    }
}
static void scheduleRichNoticeProbe(QApplication* app) {
    if (qEnvironmentVariable("NUKE_CHINESE_RICH_TEST") != QLatin1String("1")) return;
    QTimer::singleShot(5000, app, [app] {
        const QString source = QStringLiteral(
            "<b>Autosave of untitled script found.</b><br/>Restore autosaved script?");
        auto* box = new QMessageBox(QMessageBox::Question, QStringLiteral("Nuke"),
                                    source, QMessageBox::Yes | QMessageBox::No);
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->show();
        QPointer<QMessageBox> safe(box);
        QTimer::singleShot(1200, app, [safe, source] {
            if (!safe) return;
            const QString output = g_plugInDir + QStringLiteral("/../extraction/");
            auto* label = safe->findChild<QLabel*>(QStringLiteral("qt_msgbox_label"));
            const bool sourceIntact = safe->text() == source && label && label->text() == source;
            const QString display = label ? richLabelTranslation(label) : QString();
            QTextDocument document;
            if (label) setupRichMessageDocument(document, label, display);
            const QRect contents = label ? label->contentsRect() : QRect();
            document.setTextWidth(contents.width());
            const int beforeChinese = g_richMessagePaintCount;
            if (label) label->repaint();
            const int chinesePaints = g_richMessagePaintCount - beforeChinese;
            toggleTranslation();
            const int beforeEnglish = g_richMessagePaintCount;
            if (label) label->repaint();
            const int englishPaints = g_richMessagePaintCount - beforeEnglish;
            const bool englishSourceIntact = safe->text() == source && label && label->text() == source;
            toggleTranslation();
            QFile report(output + QStringLiteral("rich_notice.json"));
            if (report.open(QIODevice::WriteOnly))
                report.write(QJsonDocument(QJsonObject{
                    {"source_intact", sourceIntact && englishSourceIntact},
                    {"translated_text", document.toPlainText()},
                    {"chinese_paint_hits", chinesePaints},
                    {"english_paint_hits", englishPaints},
                    {"document_fits", document.size().height() <= contents.height()},
                    {"document_height", document.size().height()},
                    {"contents_height", contents.height()},
                    {"width", safe->width()}, {"height", safe->height()},
                    {"label_width", label ? label->width() : 0},
                    {"label_height", label ? label->height() : 0}}).toJson());
            safe->close();
        });
    });
}
// Explicit diagnostic opt-in. Exercises only the disposable, empty Nuke
// session launched for this test; it never opens/saves a project or sets keys.
static void scheduleUiRegression(QApplication* app) {
    if (qEnvironmentVariable("NUKE_CHINESE_UI_TEST") != QLatin1String("1")) return;
    struct State {
        QPointer<QStyle> hostStyle;
        QJsonObject report;
    };
    auto state = std::make_shared<State>();
    state->hostStyle = app->style();
    state->report.insert("host_style", typeid(*app->style()).name());
    QTimer::singleShot(8000, app, [app, state] {
        const QString output = g_plugInDir + QStringLiteral("/../extraction/");
        if (g_authorLinkBar) g_authorLinkBar->grab().save(output + QStringLiteral("menu_fixed.png"));
        if (g_authorLinkBar) {
            const QPalette palette = g_authorLinkBar->palette();
            state->report.insert("menu_palette", QJsonObject{
                {"text", palette.color(QPalette::WindowText).name()},
                {"button_text", palette.color(QPalette::ButtonText).name()},
                {"shadow", palette.color(QPalette::Shadow).name()},
                {"dark", palette.color(QPalette::Dark).name()}});
        }
        openHotkeyDialog();
        QTimer::singleShot(800, app, [app, state, output] {
            for (const auto& guarded : guardedObjects(QApplication::topLevelWidgets())) {
                auto* dialog = qobject_cast<QDialog*>(guarded.data());
                if (!dialog || dialog->objectName() != QLatin1String("qt_chinese_hotkey_settings")) continue;
                dialog->grab().save(output + QStringLiteral("hotkey_fixed.png"));
                if (auto* title = dialog->findChild<QLabel*>(QStringLiteral("hotkeyTitle"))) {
                    title->grab().save(output + QStringLiteral("title_fixed.png"));
                    state->report.insert("title_style", typeid(*title->style()).name());
                    state->report.insert("title_font", title->font().toString());
                }
                dialog->close();
            }
            const QStringList nodes{QStringLiteral("Blur"), QStringLiteral("Grade"),
                                    QStringLiteral("Transform"), QStringLiteral("Merge")};
            for (int index = 0; index < nodes.size(); ++index) {
                QTimer::singleShot(1000 * (index + 1), app, [state, node = nodes[index]] {
                    QPointer<QAction> command;
                    for (const auto& guarded : guardedObjects(QApplication::allWidgets())) {
                        auto* menu = qobject_cast<QMenu*>(guarded.data());
                        if (!menu || !QString::fromLatin1(menu->metaObject()->className()).startsWith(
                            QLatin1String("Foundry::UI::"))) continue;
                        for (QAction* action : menu->actions()) {
                            if (!action->menu() && action->isEnabled() && action->text() == node) {
                                command = action;
                                break;
                            }
                        }
                        if (command) break;
                    }
                    state->report.insert(node + QStringLiteral("_action_found"), !command.isNull());
                    if (command) command->trigger();
                });
            }
            QTimer::singleShot(6500, app, [app, state, output] {
                QJsonArray elapsed;
                for (int count = 0; count < 10 && g_langAction; ++count) {
                    const ULONGLONG begin = GetTickCount64();
                    g_langAction->trigger();
                    elapsed.append(double(GetTickCount64() - begin));
                }
                state->report.insert("toggle_ms", elapsed);
                state->report.insert("language_enabled", g_enabled.load());
                state->report.insert("host_style_preserved", app->style() == state->hostStyle);
                state->report.insert("widgets", QApplication::allWidgets().size());
                QTimer::singleShot(1500, app, [state, output] {
                    if (g_authorLinkBar) g_authorLinkBar->grab().save(output + QStringLiteral("menu_after_toggle.png"));
                    QFile file(output + QStringLiteral("ui_regression.json"));
                    if (file.open(QIODevice::WriteOnly)) file.write(QJsonDocument(state->report).toJson());
                });
            });
        });
    });
}

static void scheduleStartupProbe(QApplication* app) {
    scheduleRichNoticeProbe(app);
    scheduleUiRegression(app);
    if (qEnvironmentVariable("NUKE_CHINESE_WIDTH_PROBE") == QLatin1String("1")) {
        QTimer::singleShot(6000, app, [] { openWidthProbePanels(); });
        QTimer::singleShot(12000, app, [] { saveWidthProbe(); });
        QTimer::singleShot(25000, app, [] { saveWidthProbe(); });
    }
    if (qEnvironmentVariable("NUKE_CHINESE_NODE_PROBE") == QLatin1String("1")) {
        auto* paintProbeTimer = new QTimer(app);
        QObject::connect(paintProbeTimer, &QTimer::timeout, app, [] { savePaintDeviceProbe(); });
        paintProbeTimer->start(10000);
        QObject::connect(app, &QCoreApplication::aboutToQuit, app, [] { savePaintDeviceProbe(); });
        QTimer::singleShot(15000, app, [] { saveNodeSceneProbe(); });
        QTimer::singleShot(35000, app, [] { saveNodeSceneProbe(); });
    }
    for (int delay : {5000, 20000, 60000}) {
        QTimer::singleShot(delay, app, [app] {
            QJsonObject words;
            QJsonArray windows;
            QJsonArray messageLabels;
            int count = 0;
            for (const auto& guarded : guardedObjects(QApplication::allWidgets())) {
                QWidget* widget = guarded;
                if (!widget) continue;
                ++count;
                if (widget->isWindow() && widget->isVisible()) windows.append(QJsonObject{
                    {"class", widget->metaObject()->className()},
                    {"object", widget->objectName()}, {"title", widget->windowTitle()},
                    {"width", widget->width()}, {"height", widget->height()}});
                if (auto* label = qobject_cast<QLabel*>(widget); isMessageBoxLabel(label))
                    messageLabels.append(QJsonObject{
                        {"object", label->objectName()}, {"text", label->text()},
                        {"width", label->width()}, {"height", label->height()},
                        {"x", label->x()}, {"y", label->y()},
                        {"contents_width", label->contentsRect().width()},
                        {"margin", label->margin()}, {"alignment", int(label->alignment())}});
                auto add = [&](QString text) {
                    text = text.trimmed();
                    if (text.isEmpty() || text.size() > 4000 || containsCjk(text)) return;
                    words.insert(text, QJsonObject{{"class", widget->metaObject()->className()},
                        {"translation", translatedUncached(text)}});
                };
                add(widget->windowTitle());
                if (auto* label = qobject_cast<QLabel*>(widget)) add(label->text());
                if (auto* button = qobject_cast<QAbstractButton*>(widget)) add(button->text());
                if (auto* combo = qobject_cast<QComboBox*>(widget)) {
                    for (int i = 0; i < combo->count() && i < 1000; ++i) add(combo->itemText(i));
                }
                if (auto* tabs = qobject_cast<QTabBar*>(widget)) {
                    for (int i = 0; i < tabs->count(); ++i) add(tabs->tabText(i));
                }
                for (QAction* action : widget->actions()) add(action->text());
            }
            QFile file(g_plugInDir + QStringLiteral("/../extraction/live_ui.json"));
            if (file.open(QIODevice::WriteOnly)) file.write(QJsonDocument(QJsonObject{
                {"qt", qVersion()}, {"widgets", count}, {"style", app->style()->metaObject()->className()},
                {"style_type", typeid(*app->style()).name()},
                {"enabled", g_enabled.load()}, {"proxy", g_proxyStyleInstalled},
                {"menu", !g_authorLinkBar.isNull()},
                {"windows", windows}, {"message_labels", messageLabels},
                {"words", words}}).toJson());
        });
    }
}
