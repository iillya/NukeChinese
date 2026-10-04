#define NUKE_LOCALIZER_MODULE_CACHE_TEST 1
#include "../hook.cpp"
#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonArray>
#include <QtCore/QTemporaryDir>
#include <QtQml/QQmlComponent>
#include <QtCore/QTranslator>
#include <QtGui/QImage>
#include <QtGui/QStandardItemModel>
#include <QtWidgets/QItemEditorFactory>
#include <QtWidgets/QListView>
#include <iostream>
#include "font_metrics_iat_tests.h"

class HostDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
};

class HostEditor final : public QLineEdit {
public:
    using QLineEdit::QLineEdit;
};

class InvalidIndexModel final : public QAbstractItemModel {
public:
    mutable int rowQueries = 0;
    QModelIndex index(int, int, const QModelIndex& = {}) const override { return {}; }
    QModelIndex parent(const QModelIndex&) const override { return {}; }
    int rowCount(const QModelIndex& = {}) const override { ++rowQueries; return 2; }
    int columnCount(const QModelIndex& = {}) const override { return 1; }
    QVariant data(const QModelIndex&, int = Qt::DisplayRole) const override { return {}; }
};

class FontChangeWidget final : public QWidget {
public:
    int changes = 0;
protected:
    void changeEvent(QEvent* event) override {
        if (event->type() == QEvent::FontChange) ++changes;
        QWidget::changeEvent(event);
    }
};

class HostPaintLabel final : public QLabel {
public:
    using QLabel::QLabel;
    int paintCalls = 0;
protected:
    void paintEvent(QPaintEvent* event) override {
        ++paintCalls;
        QLabel::paintEvent(event);
        QPainter painter(this);
        painter.fillRect(QRect(0, 0, 8, 8), QColor(231, 31, 45));
    }
};

class ViewerWarningPaintWidget final : public QWidget {
public:
    QString duringFont;
    QString restoredFont;
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setFont(QFont(QStringLiteral("Verdana"), 11));
        {
            ViewerWarningFont warning(&painter,
                QStringLiteral("The source clip is a static frame, no useful analysis will be possible."),
                QStringLiteral("源片段为静止帧，无法进行有效分析。"));
            duringFont = painter.font().family();
        }
        restoredFont = painter.font().family();
    }
};

class CompactTextButton final : public QPushButton {
public:
    using QPushButton::QPushButton;
    QSize sizeHint() const override { return QSize(24, 24); }
};

class HostToolTipWidget final : public QWidget {
public:
    QString chosenTip;
    int tooltipCalls = 0;
protected:
    bool event(QEvent* event) override {
        if (event->type() == QEvent::ToolTip) {
            ++tooltipCalls;
            auto* help = static_cast<QHelpEvent*>(event);
            QToolTip::showText(help->globalPos(), chosenTip, this);
            event->accept();
            return true;
        }
        return QWidget::event(event);
    }
};

class DeleteOnEvent final : public QObject {
public:
    explicit DeleteOnEvent(QEvent::Type type, QString action = {})
        : type_(type), action_(std::move(action)) {}
    bool eventFilter(QObject* object, QEvent* event) override {
        if (event->type() != type_) return false;
        if (!action_.isEmpty() &&
            static_cast<QActionEvent*>(event)->action()->objectName() != action_) return false;
        delete object;
        return true;
    }
private:
    QEvent::Type type_;
    QString action_;
};

class ClosePanelOnDisplayData final : public QStandardItemModel {
public:
    mutable QPointer<QWidget> panel;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override {
        const QVariant result = QStandardItemModel::data(index, role);
        // Native FontChange queries finish first. Close during the subsequent
        // display-width scan, after itemText has obtained its source index.
        if (role == Qt::DisplayRole && panel && !g_refreshingTextSizeCaches) {
            QWidget* closing = panel.data();
            panel.clear();
            delete closing;
        }
        return result;
    }
};

class LateHostTranslator final : public QTranslator {
public:
    bool isEmpty() const override { return false; }
    QString translate(const char* context, const char* source,
                      const char* = nullptr, int = -1) const override {
        return QByteArray(context) == "Review" && QByteArray(source) == "Panel"
            ? QStringLiteral("Host panel") : QString();
    }
};

// Mirrors a host style that inherits a factory name and QObject metadata but
// exposes additional C++ state to native host code.
class HostStyle final : public QProxyStyle {
public:
    mutable int textPasses = 0;
    explicit HostStyle(bool& destroyed) : QProxyStyle(QStringLiteral("Fusion")),
                                         destroyed_(destroyed) {
        setObjectName(QStringLiteral("fusion"));
        palette_.setColor(QPalette::Window, QColor(37, 41, 45));
    }
    ~HostStyle() override { destroyed_ = true; }
    QPalette hostPalette() const { return palette_; }
    void drawItemText(QPainter* painter, const QRect& rect, int flags,
                      const QPalette& palette, bool enabled, const QString& text,
                      QPalette::ColorRole role = QPalette::NoRole) const override {
        ++textPasses;
        QPalette shadow = palette;
        if (role != QPalette::NoRole) shadow.setColor(role, QColor(33, 33, 33));
        QProxyStyle::drawItemText(painter, rect.translated(1, 1), flags,
                                 shadow, enabled, text, role);
        QProxyStyle::drawItemText(painter, rect, flags, palette, enabled, text, role);
    }
private:
    bool& destroyed_;
    QPalette palette_;
};

// A host menu that deliberately omits hover backgrounds and draws two text
// passes. Compare hooked painting with an independently painted reference.
class LinkPaintMenuBar final : public QMenuBar {
public:
    bool reference = false;
    bool localCoordinates = false;
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), palette().color(QPalette::Window));
        for (QAction* action : actions()) {
            const QRect item = actionGeometry(action);
            const bool link = action == g_langAction || action == g_authorAction;
            if (reference && g_menuLinkHover.action == action)
                painter.fillRect(item, menuLinkHoverColor(palette()));
            painter.save();
            if (localCoordinates) painter.translate(item.topLeft());
            const QRect textRect = localCoordinates ? QRect(QPoint(), item.size()) : item;
            painter.setPen(palette().color(QPalette::Shadow));
            if (reference)
                g_drawRect(&painter, textRect.translated(1, 1), Qt::AlignCenter,
                           action->text(), nullptr);
            else
                hookedDrawRect(&painter, textRect.translated(1, 1), Qt::AlignCenter,
                               action->text(), nullptr);
            painter.setPen(reference && link ? QColor(102, 170, 255) :
                           palette().color(QPalette::WindowText));
            if (reference)
                g_drawRect(&painter, textRect, Qt::AlignCenter, action->text(), nullptr);
            else
                hookedDrawRect(&painter, textRect, Qt::AlignCenter, action->text(), nullptr);
            painter.restore();
        }
    }
};

int main(int argc, char** argv) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    qputenv("QT_QUICK_BACKEND", "software");
    std::cout.setf(std::ios::unitbuf);
    QApplication app(argc, argv);
    if (argc < 2) return 2;
    int failures = 0;
    auto check = [&](bool ok, const char* name) {
        std::cout << (ok ? "PASS " : "FAIL ") << name << '\n';
        if (!ok) ++failures;
    };
    g_guiThreadId.store(GetCurrentThreadId());
    g_plugInDir = QString::fromLocal8Bit(argv[1]);
    loadDictionaries();
    check(g_translations.size() > 5000, "dictionary load");
    check(loadOfficialQtTranslator(&app), "official Qt catalog loads");
    syncOfficialQtTranslator(&app);
    QAction nativeCacheAction(QStringLiteral("Cache"));
    check(g_officialQtTranslatorInstalled &&
          QCoreApplication::translate("QDialogButtonBox", "OK") == QStringLiteral("确定") &&
          QCoreApplication::translate("Nuke", "Cache") == QStringLiteral("Cache") &&
          nativeCacheAction.text() == QStringLiteral("Cache"),
          "official Qt translator covers Qt controls without changing host Cache lookup");
    g_enabled = false;
    syncOfficialQtTranslator(&app);
    check(!g_officialQtTranslatorInstalled &&
          QCoreApplication::translate("QDialogButtonBox", "OK") == QStringLiteral("OK") &&
          nativeCacheAction.text() == QStringLiteral("Cache"),
          "English toggle removes official Qt catalog and preserves host action");
    g_enabled = true;
    syncOfficialQtTranslator(&app);
    check(translated(QString(10000, QLatin1Char('A'))).isEmpty(), "oversized display text rejected before matching");
    {
        QTemporaryDir catalogs;
        QDir().mkpath(catalogs.filePath(QStringLiteral("translations")));
        QJsonObject entries;
        for (int i = 0; i < 100000; ++i)
            entries.insert(QStringLiteral("Entry %1").arg(i), QStringLiteral("条目"));
        auto writeCatalog = [&](const QString& name, const QJsonObject& values) {
            QFile file(catalogs.filePath(QStringLiteral("translations/") + name));
            return file.open(QIODevice::WriteOnly) &&
                file.write(QJsonDocument(QJsonObject{{QStringLiteral("translations"), values}}).toJson()) > 0;
        };
        check(writeCatalog(QStringLiteral("a_zh.json"), {{QStringLiteral("Éclair Settings"), QStringLiteral("测试设置")}}) &&
              writeCatalog(QStringLiteral("b_zh.json"), entries) &&
              writeCatalog(QStringLiteral("zz_zh.json"), {{QStringLiteral("Entry 0"), QStringLiteral("覆盖")},
                                                       {QStringLiteral("New Entry"), QStringLiteral("新条目")}}),
              "bounded override fixture written");
        const QString originalPath = g_plugInDir;
        g_plugInDir = catalogs.path();
        loadDictionaries();
        check(g_translations.size() == 100000 &&
              dictionaryExact(QStringLiteral("Entry 0")) == QStringLiteral("覆盖") &&
              dictionaryExact(QStringLiteral("New Entry")).isEmpty(),
              "catalog limit preserves later overrides and bounds new entries");
        check(translateElidedUncached(QStringLiteral("éclair...")) == QStringLiteral("测试设置"),
              "Unicode elided case folding");
        check(translateElidedUncached(QStringLiteral("Entry...")).isEmpty(), "ambiguous elided translation rejected");
        g_enabled = false;
        check(translateElidedUncached(QStringLiteral("Entry...")).isEmpty(), "elided English mode preserves source");
        g_enabled = true;
        g_plugInDir = originalPath;
        loadDictionaries();
    }
    {
        const QString source = QStringLiteral("CachedControlWidth");
        const QString display = QStringLiteral(
            "需要准确刷新缓存的较长中文控件标题，长度明显超过原始英文以区分两种布局");
        g_translations[source.toStdString()] = display.toUtf8().toStdString();
        QWidget controlsParent;
        QPushButton button(source, &controlsParent);
        QComboBox combo(&controlsParent);
        combo.addItem(source, 73);
        QPushButton referenceButton(display);
        QComboBox referenceCombo;
        referenceCombo.addItem(display, 73);
        const QSize englishButton = button.sizeHint();
        const QSize englishCombo = combo.sizeHint();
        const QSize chineseButton = referenceButton.sizeHint();
        const QSize chineseCombo = referenceCombo.sizeHint();
        const QFont buttonFont = button.font();
        const QFont comboFont = combo.font();
        check(chineseButton.width() > englishButton.width() &&
              chineseCombo.width() > englishCombo.width(),
              "cached-control fixture has distinct native English and Chinese widths");
        button.setFixedWidth(englishButton.width());
        combo.setFixedWidth(englishCombo.width());
        TranslatorFilter cacheFilter;
        app.installEventFilter(&cacheFilter);
        installDrawTextHooks();
        const WidgetSnapshot controls{&button, &combo};
        applyTranslations(controls);
        refreshLayouts(controls);
        check(button.sizeHint() == chineseButton && combo.sizeHint() == chineseCombo &&
              button.font() == buttonFont && combo.font() == comboFont,
              "late hook installation refreshes preexisting button and combo size caches");
        QStyleOptionComboBox comboOption;
        comboOption.initFrom(&combo);
        comboOption.currentText = combo.currentText();
        const QRect comboTextRect = combo.style()->subControlRect(
            QStyle::CC_ComboBox, &comboOption, QStyle::SC_ComboBoxEditField, &combo);
        const int chineseComboTextWidth = QFontMetrics(combo.font()).horizontalAdvance(display);
        check(button.minimumWidth() >= chineseButton.width() &&
              button.minimumWidth() <= chineseButton.width() + 2 &&
              button.maximumWidth() >= button.minimumWidth() &&
              combo.maximumWidth() >= combo.minimumWidth() &&
              comboTextRect.width() >= chineseComboTextWidth,
              "real event filter reserves parented controls only after native size caches refresh");
        toggleTranslation();
        check(button.sizeHint() == englishButton && combo.sizeHint() == englishCombo &&
              button.minimumWidth() == englishButton.width() &&
              button.maximumWidth() == englishButton.width() &&
              combo.minimumWidth() == englishCombo.width() &&
              combo.maximumWidth() == englishCombo.width(),
              "English toggle restores native button and combo natural sizes");
        toggleTranslation();
        check(button.sizeHint() == chineseButton && combo.sizeHint() == chineseCombo &&
              button.font() == buttonFont && combo.font() == comboFont &&
              button.minimumWidth() >= chineseButton.width() &&
              button.minimumWidth() <= chineseButton.width() + 2 &&
              button.text() == source && combo.itemText(0) == source &&
              combo.currentData().toInt() == 73,
              "Chinese toggle restores natural sizes without changing font or control data");
        app.removeEventFilter(&cacheFilter);
    }
    check(g_drawPoint && g_drawPointF && g_drawRect && g_drawRectFOption &&
          g_drawRectFAlign && g_drawXY && g_drawXYWH && g_drawPointF2, "8 draw exports");
    check(translated(QStringLiteral("Node Graph")) == QStringLiteral("节点图"), "Nuke panel lookup");
    check(translated(QStringLiteral("Start a new Project...")) == QStringLiteral("新建工程...") &&
          translated(QStringLiteral("Open a Project...")) == QStringLiteral("打开工程...") &&
          translated(QStringLiteral("Visit the NukeStudio Web Site")) ==
              QStringLiteral("访问 Nuke Studio 官网"),
          "Studio welcome actions translate");
    check(translated(QStringLiteral("&File")) == QStringLiteral("文件"), "mnemonics");
    check(translated(QStringLiteral("Open Comp...\tCtrl+O")) == QStringLiteral("打开合成\tCtrl+O"),
          "menu shortcut suffix preserved");
    check(translated(QStringLiteral("Undo change Viewer1.renderer_settings\tCtrl+Z")) ==
              QStringLiteral("撤销更改 Viewer1.renderer_settings\tCtrl+Z") &&
          translated(QStringLiteral("Redo change preferences.selectedGPUDeviceIndex")) ==
              QStringLiteral("重做更改 preferences.selectedGPUDeviceIndex"),
          "undo and redo translate only fixed text, preserving knob identifiers and shortcuts");
    check(translated(QStringLiteral("Undo change C:/renderer_settings")).isEmpty() &&
          translated(QStringLiteral("Undo change Viewer1.<b>renderer_settings</b>")).isEmpty(),
          "undo and redo reject paths and markup");
    check(translated(QStringLiteral("Undo FieldAttract\tCtrl+Z")) ==
              QStringLiteral("撤销 FieldAttract\tCtrl+Z") &&
          translated(QStringLiteral("Redo FieldAttract\tCtrl+Y")) ==
              QStringLiteral("重做 FieldAttract\tCtrl+Y"),
          "dynamic undo and redo menu labels preserve operation names and shortcuts");
    check(translated(QStringLiteral("Undo C:/comp.nk")).isEmpty() &&
          translated(QStringLiteral("Undo <b>FieldAttract</b>")).isEmpty(),
          "dynamic undo and redo menu labels reject paths and markup");
    const QString studioSave = QStringLiteral("Save Project (Untitled 1)");
    const QString studioSaveAs = QStringLiteral("Save Project As (Untitled 1)...");
    check(translated(studioSave + QStringLiteral("\tCtrl+S")) ==
              QStringLiteral("保存工程（Untitled 1）\tCtrl+S") &&
          translated(studioSaveAs + QStringLiteral("\tCtrl+Shift+S")) ==
              QStringLiteral("工程另存为（Untitled 1）...\tCtrl+Shift+S"),
          "Studio dynamic project menu templates preserve name and shortcuts");
    check(translated(QStringLiteral("Save Project &As (Untitled 1)...\tCtrl+Shift+S")) ==
              QStringLiteral("工程另存为（Untitled 1）...\tCtrl+Shift+S") &&
          translated(QStringLiteral("&Save Project As (Untitled 1)...")) ==
              QStringLiteral("工程另存为（Untitled 1）..."),
          "Studio mnemonic-marked project menu uses the dynamic template");
    check(translatePaint(nullptr, studioSaveAs) == QStringLiteral("工程另存为（Untitled 1）...") &&
          translatePaint(nullptr, QStringLiteral("Save Project &As (Untitled 1)...")) ==
              QStringLiteral("工程另存为（Untitled 1）...") &&
          translatePaint(nullptr, QStringLiteral("Save Project As (Untit...")).isEmpty(),
          "Studio paint hook translates full Save As label without guessing clipped names");
    check(translated(QStringLiteral("Prefix Save Project (Untitled 1)")).isEmpty() &&
          translated(QStringLiteral("Save Project (Untitled 1) suffix")).isEmpty() &&
          translated(QStringLiteral("Save Project (<b>Untitled 1</b>)")).isEmpty(),
          "Studio project menu templates stay anchored and reject markup");
    g_enabled = false;
    check(translated(studioSave).isEmpty() && translated(studioSaveAs).isEmpty(),
          "Studio dynamic project actions retain English mode");
    g_enabled = true;
    QAction channelAction(QStringLiteral("rgba.red"));
    check(translated(QStringLiteral("other layers")) == QStringLiteral("其他图层") &&
          translated(QStringLiteral("other channels")) == QStringLiteral("其他通道") &&
          translated(channelAction.text()) == QStringLiteral("红色") &&
          translated(QStringLiteral("normalsPass.x")) == QStringLiteral("法线 X") &&
          channelAction.text() == QStringLiteral("rgba.red"),
          "viewer channel menu labels translate without changing action source");
    check(translated(QStringLiteral("Changing this setting requires a restart to take effect.")) ==
              QStringLiteral("更改此设置后需重新启动才能生效。") &&
          translated(QStringLiteral("* Changing this setting requires a restart to take effect.")) ==
              QStringLiteral("* 更改此设置后需重新启动才能生效。"),
          "restart notice translates with or without footnote marker");
    check(translated(QStringLiteral("C:/assets/MyScene.nk")).isEmpty(), "path preservation");
    for (const auto& sample : std::initializer_list<std::pair<QString, QString>>{
        {QStringLiteral("Camera1"), QStringLiteral("摄像机1")},
        {QStringLiteral("ScanlineRender1"), QStringLiteral("扫描线渲染1")},
        {QStringLiteral("Constant2"), QStringLiteral("常量2")},
        {QStringLiteral("Viewer1"), QStringLiteral("检视器1")},
        {QStringLiteral("ParticleSettings1"), QStringLiteral("粒子设置1")},
        {QStringLiteral("CameraTracker1"), QStringLiteral("摄像机跟踪1")},
        {QStringLiteral("ViewMetaData1"), QStringLiteral("查看元数据1")},
        {QStringLiteral("F_Align1"), QStringLiteral("F_对齐1")},
        {QStringLiteral("F_Steadiness1"), QStringLiteral("F_稳定1")},
        {QStringLiteral("F_DeFlicker2_12"), QStringLiteral("F_去闪烁2_12")},
        {QStringLiteral("F_ReGrain1"), QStringLiteral("F_恢复颗粒1")},
        {QStringLiteral("F_RigRemoval1"), QStringLiteral("F_设备移除1")},
        {QStringLiteral("F_WireRemoval1"), QStringLiteral("F_去钢丝1")},
        {QStringLiteral("Expression42"), QStringLiteral("表达式42")},
        {QStringLiteral("AudioRead2"), QStringLiteral("读取音频2")},
        {QStringLiteral("GeoSphere3"), QStringLiteral("几何球体3")},
        {QStringLiteral("Scrn2"), QStringLiteral("滤色2")},
        {QStringLiteral("Card3D12"), QStringLiteral("三维卡片12")},
        {QStringLiteral("GridWarp3_12"), QStringLiteral("网格扭曲3_12")}})
        check(translated(sample.first) == sample.second, "native numbered node display alias");
    check(translated(QStringLiteral("Camera001*")) == QStringLiteral("摄像机001*"),
          "node number and state suffix preserved");
    check(translated(QStringLiteral("Scrn")) == QStringLiteral("滤色") &&
          translated(QStringLiteral("Scrn (screen)")) == QStringLiteral("滤色（滤色）"),
          "native Screen preset translates its unnumbered first instance and caption");
    for (const QString& source : {QStringLiteral("my_F_Align1"), QStringLiteral("ViewMetaData_custom1"),
         QStringLiteral("f_align1"), QStringLiteral("F_Align1.exr"), QStringLiteral("C:/ViewMetaData1"),
         QStringLiteral("Group1.F_Align1"), QStringLiteral("Offset42"), QStringLiteral("balance12")})
        check(translatedNodeName(source).isEmpty(), "native factory names exclude custom names paths and numbered parameters");
    bool allNativeNames = true;
    for (const auto& entry : NukeNodeNames::entries) {
        const QString base = QString::fromUtf8(entry.base);
        const QString exactBase = dictionaryExact(base);
        const QString display = exactBase.isEmpty()
            ? dictionaryExact(QString::fromUtf8(entry.label)) + QString::fromUtf8(entry.version)
            : exactBase;
        allNativeNames &= translatedNodeName(base + QStringLiteral("42")) ==
            display + QStringLiteral("42");
    }
    check(allNativeNames, "all inventoried native node name aliases covered");
    check(translated(QStringLiteral("EdgeDetectCore1")) == QStringLiteral("边缘检测核心1"),
          "exact node base overrides generated fallback alias");
    for (const auto& sample : std::initializer_list<std::pair<QString, QString>>{
        {QStringLiteral("Matte (matte)"), QStringLiteral("遮片（遮片合成）")},
        {QStringLiteral("Multiply (multiply)"), QStringLiteral("乘法（相乘）")},
        {QStringLiteral("In (in)"), QStringLiteral("输入（保留内部）")},
        {QStringLiteral("Out (out)"), QStringLiteral("输出（保留外部）")},
        {QStringLiteral("Merge12 (over)"), QStringLiteral("合并12（上覆）")},
        {QStringLiteral("hero_merge (screen)"), QStringLiteral("hero_merge（滤色）")}})
        check(translatedNodeCaption(sample.first) == sample.second &&
              translated(sample.first) == sample.second, "native operation caption composition");
    check(translated(QStringLiteral("Merge12 (over)*")) == QStringLiteral("合并12（上覆）*"),
          "operation caption retains state suffix and instance number");
    const QString fileCaption = QStringLiteral("Read1\nC:/项目/Beauty.exr\n(rgba)\n(Read - unchecked)\nmy_label");
    const QString fileCaptionZh = QStringLiteral("读取1\nC:/项目/Beauty.exr\n(rgba)\n（读取，未校验）\nmy_label");
    check(translated(fileCaption) == fileCaptionZh && translated(fileCaptionZh).isEmpty(),
          "multiline node caption preserves files channels user labels and avoids double translation");
    bool allCaptionStates = true;
    for (const char* source : NukeNodeCaptions::states) {
        const QString line = QString::fromUtf8(source);
        allCaptionStates &= translated(QStringLiteral("Read1\n") + line) ==
            QStringLiteral("读取1\n") + dictionaryExact(line);
    }
    check(allCaptionStates, "all reviewed native state caption lines covered");
    {
        QFile fixture(g_plugInDir + QStringLiteral("/../../source/review/node_caption_inventory.json"));
        check(fixture.open(QIODevice::ReadOnly), "native operation caption inventory readable");
        const auto inventory = QJsonDocument::fromJson(fixture.readAll()).object();
        const auto classes = inventory.value(QStringLiteral("operations")).toObject();
        bool allCaptions = classes.size() == 23 &&
            inventory.value(QStringLiteral("classes_checked")).toInt() == 534 &&
            inventory.value(QStringLiteral("failures")).toObject().isEmpty();
        for (auto node = classes.constBegin(); node != classes.constEnd(); ++node) {
            const auto data = node.value().toObject();
            const QString name = data.value(QStringLiteral("default_name")).toString();
            const QString nodeDisplay = translatedNodeName(name);
            allCaptions &= !nodeDisplay.isEmpty();
            for (const auto& value : data.value(QStringLiteral("values")).toArray()) {
                const QString operation = value.toObject().value(QStringLiteral("value")).toString();
                if (operation.isEmpty()) continue;
                const QString suffix = QStringLiteral("(") + operation + QLatin1Char(')');
                const QString suffixDisplay = dictionaryExact(suffix);
                allCaptions &= !suffixDisplay.isEmpty() &&
                    translatedNodeCaption(name + QLatin1Char(' ') + suffix) == nodeDisplay + suffixDisplay;
            }
        }
        check(allCaptions, "all native operation caption variants covered across 23 node classes");
    }
    for (const QString& source : {QStringLiteral("Merge1 (custom_operation)"),
         QStringLiteral("C:/Merge1 (over)"), QStringLiteral("print (filename)"),
         QStringLiteral("Read1.exr\n(Read)"), QStringLiteral("user note (over)")})
        check(translatedNodeCaption(source).isEmpty(), "caption matching excludes unknown operations paths and prose");
    const QString mixedMessage = QStringLiteral("The file 测试合成.nk could not be saved.");
    check(isPaintTextCandidate(mixedMessage) &&
          translatePaint(nullptr, mixedMessage) == QStringLiteral("无法保存文件 测试合成.nk。"),
          "mixed filename message reaches matching paint");
    check(translatePaint(nullptr, QStringLiteral("无法保存文件 测试合成.nk。")).isEmpty(),
          "mixed translated output is not translated twice");
    const QString exampleNote = QStringLiteral(
        "This example displaces a Card node \nbased on a noise image.");
    const QString exampleNoteZh = QStringLiteral(
        "此示例对卡片节点进行几何置换，\n依据的是一张噪波图像。");
    check(translated(exampleNote) == exampleNoteZh &&
          translatePaint(nullptr, exampleNote) == exampleNoteZh,
          "reviewed example note translates as one multiline paint string");
    check(translated(QStringLiteral("obj/scn")) == QStringLiteral("对象/场景") &&
          translatePaint(nullptr, QStringLiteral("obj/scn")) == QStringLiteral("对象/场景"),
          "ScanlineRender port caption translates in paint only");
    check(translatePaint(nullptr, QStringLiteral("This example displaces a Card node")) ==
              QStringLiteral("此示例对卡片节点进行几何置换，") &&
          translatePaint(nullptr, QStringLiteral("based on a noise image.")) ==
              QStringLiteral("依据的是一张噪波图像。"),
          "reviewed example note also translates when painted line by line");
    check(translated(QStringLiteral(
              "This example displaces a Card node based on my own image.")).isEmpty(),
          "unreviewed user note remains unchanged");
    for (const QString& fileName : {QStringLiteral("official_documentation_notes_zh.json"),
                                    QStringLiteral("official_toolset_notes_zh.json")}) {
        QFile fixture(g_plugInDir + QStringLiteral("/../../source/translations/") + fileName);
        const bool opened = fixture.open(QIODevice::ReadOnly);
        check(opened, "bundled note review source readable");
        if (!opened) continue;
        const QJsonObject entries = QJsonDocument::fromJson(fixture.readAll())
                                        .object().value(QStringLiteral("translations")).toObject();
        bool allNotes = !entries.isEmpty();
        for (auto it = entries.constBegin(); it != entries.constEnd(); ++it) {
            const QString target = it.value().toString();
            if (translated(it.key()) != target || translatePaint(nullptr, it.key()) != target) {
                allNotes = false;
                std::cout << "MISSING bundled note: "
                          << it.key().left(80).toUtf8().toStdString() << '\n';
                break;
            }
        }
        check(allNotes, "all reviewed bundled notes reach paint lookup");
    }
    for (const QString& source : {QStringLiteral("MyCamera1"), QStringLiteral("camera1"),
         QStringLiteral("Camera1_custom"), QStringLiteral("C:/Camera1"),
         QStringLiteral("Camera-1"), QStringLiteral("Camera 1"), QStringLiteral("1")})
        check(translatedNodeName(source).isEmpty(), "node display allowlist excludes renamed nodes and values");
    g_enabled = false;
    check(translated(QStringLiteral("Camera1")).isEmpty(), "English mode preserves native node display");
    check(translated(QStringLiteral("Merge12 (over)")).isEmpty() &&
          translated(fileCaption).isEmpty(), "English mode restores composite and multiline captions");
    check(translated(exampleNote).isEmpty() &&
          translatePaint(nullptr, QStringLiteral("based on a noise image.")).isEmpty() &&
          translated(QStringLiteral("obj/scn")).isEmpty(),
          "English mode preserves example note and port source");
    g_enabled = true;
    QStandardItemModel nodeModel;
    nodeModel.appendRow(new QStandardItem(QStringLiteral("Camera1")));
    ItemViewPaintProxyModel nodeDisplay;
    nodeDisplay.setSourceModel(&nodeModel);
    check(nodeDisplay.index(0, 0).data().toString() == QStringLiteral("摄像机1") &&
          nodeModel.index(0, 0).data().toString() == QStringLiteral("Camera1"),
          "node display translation leaves source model unchanged");
    nodeModel.appendRow(new QStandardItem(QStringLiteral("Merge12 (over)")));
    check(nodeDisplay.index(1, 0).data().toString() == QStringLiteral("合并12（上覆）") &&
          nodeModel.index(1, 0).data().toString() == QStringLiteral("Merge12 (over)"),
          "composite caption display preserves model source");
    g_enabled = false;
    check(nodeDisplay.index(0, 0).data().toString() == QStringLiteral("Camera1"),
          "item-view display proxy restores English without changing source model");
    g_enabled = true;
    NukeMatching::Catalog names;
    names.add(QStringLiteral("Enable Opacity Map"), QStringLiteral("启用不透明度贴图"));
    names.add(QStringLiteral("Upper Eyelashes"), QStringLiteral("上睫毛"));
    names.add(QStringLiteral("Opacity Map"), QStringLiteral("不透明度贴图"));
    names.finalize();
    check(names.fuzzy(QStringLiteral("Enable Opacit Map")) == QStringLiteral("启用不透明度贴图"),
          "bounded typo matching");
    check(names.fuzzy(QStringLiteral("Disable Opacity Map")).isEmpty() &&
          names.fuzzy(QStringLiteral("Lower Eyelashes")).isEmpty() &&
          names.fuzzy(QStringLiteral("C:/Opacity Map.nk")).isEmpty(), "fuzzy polarity and path guards");
    names.add(QStringLiteral("Opacity_Map"), QStringLiteral("冲突译文"));
    names.finalize();
    check(names.equivalent(QStringLiteral("Opacity-Map")).decided &&
          names.equivalent(QStringLiteral("Opacity-Map")).translation.isEmpty(), "equivalent-name ambiguity rejected");
    check(translated(QStringLiteral("The file MyComp.nk could not be opened.")) == QStringLiteral("无法打开文件 MyComp.nk。"), "dynamic filename preservation");
    check(translated(QStringLiteral("The file 测试合成.nk could not be saved.")) == QStringLiteral("无法保存文件 测试合成.nk。"), "dynamic Chinese name preservation");
    check(translated(QStringLiteral("Save changes to C:/项目/Comp.nk before closing?")) ==
          QStringLiteral("关闭前是否保存对 C:/项目/Comp.nk 的更改？"), "close prompt retains original project path");
    NukeTemplates::Catalog templates;
    templates.add(QStringLiteral("Would you like to create an alias for \"%1\" on \"%2\"?"),
                  QStringLiteral("是否为“%2”上的“%1”创建别名？"));
    check(templates.translate(QStringLiteral("Would you like to create an alias for \"Size %2\" on \"Figure\"?")) ==
          QStringLiteral("是否为“Figure”上的“Size %2”创建别名？"), "template substitution is not recursive");
    templates.add(QStringLiteral("The matching name %1 must equal %1."), QStringLiteral("名称 %1 必须等于 %1。"));
    check(templates.translate(QStringLiteral("The matching name A must equal A.")) == QStringLiteral("名称 A 必须等于 A。") &&
          templates.translate(QStringLiteral("The matching name A must equal B.")).isEmpty(), "repeated template argument consistency");
    templates.addNumbered(QStringLiteral("Locator %1"), QStringLiteral("定位器 %1"));
    check(templates.translate(QStringLiteral("Locator 078")) == QStringLiteral("定位器 078") &&
          templates.translate(QStringLiteral("Locator 78 extra")).isEmpty() &&
          templates.translate(QStringLiteral("Locator abc")).isEmpty(),
          "numbered display template preserves digits and matches the whole label");
    check(translated(QStringLiteral("Locator 78")) == QStringLiteral("定位器 78") &&
          translated(QStringLiteral("locatorVisible79")) == QStringLiteral("定位器 79 可见") &&
          translated(QStringLiteral("NodeColourSlot16")) == QStringLiteral("节点颜色槽 16"),
          "reviewed numbered labels survive removal of repeated exact entries");
    QFile numberedFile(g_plugInDir + QStringLiteral("/translations/dictionary_ui_zh.json"));
    bool numberedCatalogComplete = numberedFile.open(QIODevice::ReadOnly);
    const QJsonObject numberedCatalog = numberedCatalogComplete
        ? QJsonDocument::fromJson(numberedFile.readAll()).object()
            .value(QStringLiteral("numbered_templates")).toObject()
        : QJsonObject();
    numberedCatalogComplete = numberedCatalogComplete && numberedCatalog.size() >= 60;
    for (auto it = numberedCatalog.constBegin(); it != numberedCatalog.constEnd(); ++it) {
        for (const QString& digits : {QStringLiteral("0"), QStringLiteral("01"),
                                      QStringLiteral("79"), QStringLiteral("999999")}) {
            QString source = it.key();
            source.replace(QStringLiteral("%1"), digits);
            QString target = it.value().toString();
            target.replace(QStringLiteral("%1"), digits);
            if (translated(source) != target ||
                (source.startsWith(QStringLiteral("<b>")) &&
                 translatedRichLabel(source) != target))
                numberedCatalogComplete = false;
        }
    }
    check(numberedCatalogComplete, "all reviewed numbered templates match in the runtime catalog");
    templates.add(QStringLiteral("The matching name %1 must equal %1."), QStringLiteral("另一译文 %1 %1"));
    check(templates.translate(QStringLiteral("The matching name A must equal A.")).isEmpty(), "ambiguous template rejected");
    check(g_templates.translate(QStringLiteral("C:/When loading a DSON Character :")).isEmpty() &&
          g_templates.translate(QStringLiteral("prefix When loading a DSON Character :")).isEmpty(), "templates anchored not path fragments");
    check(g_templates.translate(QStringLiteral("When loading a <b>X</b> Character :")).isEmpty() &&
          g_templates.translate(QString(3000, QLatin1Char('A'))).isEmpty(), "template input bounds and markup exclusion");
    NukeTemplates::Catalog crowded;
    for (int i = 0; i < 100; ++i)
        crowded.add(QStringLiteral("Would you like to open panel ") + QString::number(i) + QStringLiteral(" for %1?"),
                    QStringLiteral("打开 %1 的面板？"));
    check(crowded.translate(QStringLiteral("Would you like to open panel 73 for Figure?")) ==
          QStringLiteral("打开 Figure 的面板？"), "large template catalog keeps full-prefix matches");
    crowded.add(QStringLiteral("The captured filename %1 cannot be saved."), QStringLiteral("无法保存文件。"));
    crowded.add(QStringLiteral("The selected filename %1 cannot be saved."), QStringLiteral("无法保存 %1 %1。"));
    check(crowded.translate(QStringLiteral("The captured filename MyFile cannot be saved.")).isEmpty() &&
          crowded.translate(QStringLiteral("The selected filename MyFile cannot be saved.")).isEmpty(),
          "template argument loss and duplication rejected");
    crowded.add(QStringLiteral("The matching name %1 must equal A."), QStringLiteral("名称 %1 必须等于 A。"));
    crowded.add(QStringLiteral("The matching name A must equal %1."), QStringLiteral("另一个名称 %1。"));
    check(crowded.translate(QStringLiteral("The matching name A must equal A.")).isEmpty(),
          "ambiguity across different prefix lengths rejected");
    QDialog preferences;
    TranslatorFilter nativeTitleFilter;
    preferences.installEventFilter(&nativeTitleFilter);
    preferences.setWindowTitle(QStringLiteral("Preferences"));
    preferences.show();
    QApplication::processEvents();
    const bool nativeWindowsCaption = QGuiApplication::platformName() == QLatin1String("windows");
    auto caption = [&] {
        HWND window = existingTopLevelHwnd(&preferences);
        return window ? nativeTitleText(window) : QString();
    };
    check(preferences.windowTitle() == QStringLiteral("Preferences") &&
          preferences.windowHandle()->title() == QStringLiteral("Preferences"),
          "native caption adapter preserves Qt title source");
    if (nativeWindowsCaption)
        check(caption() == QStringLiteral("首选项"), "reviewed native dialog caption translates");
    toggleTranslation();
    check(preferences.windowTitle() == QStringLiteral("Preferences") &&
          (!nativeWindowsCaption || caption() == QStringLiteral("Preferences")),
          "English toggle restores native dialog caption");
    preferences.setWindowTitle(QStringLiteral("BlinkScript Editor"));
    QApplication::processEvents();
    check(preferences.windowTitle() == QStringLiteral("BlinkScript Editor") &&
          (!nativeWindowsCaption || caption() == QStringLiteral("BlinkScript Editor")),
          "host title update stays authoritative in English mode");
    toggleTranslation();
    QApplication::processEvents();
    check(preferences.windowTitle() == QStringLiteral("BlinkScript Editor") &&
          preferences.windowHandle()->title() == QStringLiteral("BlinkScript Editor") &&
          (!nativeWindowsCaption || caption() == QStringLiteral("BlinkScript 编辑器")),
          "language toggle translates reviewed native title without changing Qt source");
    preferences.setWindowTitle(QStringLiteral("C:/Shots/my_project.nk - Nuke"));
    QApplication::processEvents();
    check(preferences.windowTitle() == QStringLiteral("C:/Shots/my_project.nk - Nuke") &&
          (!nativeWindowsCaption || caption() == QStringLiteral("C:/Shots/my_project.nk - Nuke")),
          "dynamic project title stays in the host language");
    preferences.setWindowTitle(QStringLiteral("User supplied title"));
    QApplication::processEvents();
    check(preferences.windowTitle() == QStringLiteral("User supplied title") &&
          (!nativeWindowsCaption || caption() == QStringLiteral("User supplied title")),
          "unreviewed host title stays unchanged");
    for (const QString& text : {QStringLiteral("Curve Editor"), QStringLiteral("Dope Sheet"),
         QStringLiteral("Project Settings"), QStringLiteral("Color Management"),
         QStringLiteral("Render in Background"), QStringLiteral("Node Graph"),
         QStringLiteral("MonitorOut")})
        check(containsCjk(translated(text)), "Nuke core panel display text");
    const QString html = QStringLiteral("<a href='https://example.com'>Help</a>");
    const QString htmlZh = QStringLiteral("<a href='https://example.com'>帮助</a>");
    g_translations[html.toUtf8().toStdString()] = htmlZh.toUtf8().toStdString();
    {
        TranslatorFilter filter;
        app.installEventFilter(&filter);
        QWidget tipOwner;
        tipOwner.setToolTip(html);
        tipOwner.show();
        QHelpEvent help(QEvent::ToolTip, QPoint(4, 4), tipOwner.mapToGlobal(QPoint(4, 4)));
        QApplication::sendEvent(&tipOwner, &help);
        QApplication::processEvents();
        check(help.isAccepted() && QToolTip::text() == htmlZh && tipOwner.toolTip() == html,
            "tooltip display translation preserves source and link");
        QToolTip::hideText();
        HostToolTipWidget dynamicOwner;
        dynamicOwner.setToolTip(html);
        dynamicOwner.chosenTip = QStringLiteral("Node Graph");
        dynamicOwner.show();
        QHelpEvent dynamicHelp(QEvent::ToolTip, QPoint(4, 4),
            dynamicOwner.mapToGlobal(QPoint(4, 4)));
        QApplication::sendEvent(&dynamicOwner, &dynamicHelp);
        QApplication::processEvents();
        check(dynamicOwner.tooltipCalls == 1 &&
              QToolTip::text() == QStringLiteral("节点图") &&
              dynamicOwner.toolTip() == html,
              "custom tooltip handler chooses translated display text and retains source property");
        QToolTip::hideText();
        g_enabled = false;
        QHelpEvent englishHelp(QEvent::ToolTip, QPoint(4, 4),
            tipOwner.mapToGlobal(QPoint(4, 4)));
        QApplication::sendEvent(&tipOwner, &englishHelp);
        QApplication::processEvents();
        check(QToolTip::text() == html && tipOwner.toolTip() == html,
            "tooltip English mode retains host handling");
        g_enabled = true;
        QToolTip::hideText();
        app.removeEventFilter(&filter);
    }
    QLabel rich(html);
    applyWidget(&rich);
    check(rich.text() == html, "rich label source remains untouched");
    toggleTranslation();
    check(rich.text() == html, "rich label English toggle preserves source");
    toggleTranslation();
    check(rich.text() == html, "rich label Chinese toggle preserves source");
    rich.setText(QStringLiteral("<b>New user value</b>"));
    applyWidget(&rich);
    check(rich.text() == QStringLiteral("<b>New user value</b>"), "host rich label update remains authoritative");
    const QString groupSource = QStringLiteral("<b>render params</b>");
    const QString groupTarget = QStringLiteral("<b>渲染参数</b>");
    g_translations[groupSource.toUtf8().toStdString()] = groupTarget.toUtf8().toStdString();
    QLabel groupLabel(groupSource);
    groupLabel.resize(180, 32);
    TranslatorFilter groupFilter;
    app.installEventFilter(&groupFilter);
    auto renderGroup = [&] {
        QImage image(groupLabel.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        groupLabel.render(&image);
        return image;
    };
    const QImage groupChinese = renderGroup();
    toggleTranslation();
    const QImage groupEnglish = renderGroup();
    check(groupChinese != groupEnglish && groupLabel.text() == groupSource,
          "ordinary rich QLabel paints Chinese without changing source");
    toggleTranslation();
    for (const auto& entry : {
             std::pair<QString, QString>{QStringLiteral("&lt;&lt; &gt;&gt; increment"),
                                         QStringLiteral("&lt;&lt; &gt;&gt; 步进")},
             {QStringLiteral("center <i>f</i>-stop"), QStringLiteral("中心光圈值")},
             {QStringLiteral("<b>Input Setup"), QStringLiteral("<b>输入设置")},
             {QStringLiteral("<b>Input Process"), QStringLiteral("<b>输入处理")},
             {QStringLiteral("<b>Output Setup"), QStringLiteral("<b>输出设置")},
             {QStringLiteral("<i>Changing the selected GPU device requires a restart to take effect</i>"),
              QStringLiteral("<i>更改所选 GPU 设备后须重启才能生效。</i>")},
             {QStringLiteral("<span style=\"color: #ffba63\">Non-uniform scaling or skew is invalid for SDFs</span>"),
              QStringLiteral("<span style=\"color: #ffba63\">有符号距离场不支持非均匀缩放或倾斜</span>")},
             {QStringLiteral("<i>Ctrl+Alt+Left Mouse Drag in Viewer</i>"),
              QStringLiteral("<i>在查看器中 Ctrl+Alt+鼠标左键拖动</i>")},
             {QStringLiteral("<p>This ViewerProcess is a pass-through, it has no effect on the image."),
              QStringLiteral("<p>此 ViewerProcess 直接传递图像，不产生影响。")}}) {
        QLabel richCaption(entry.first);
        richCaption.setTextFormat(Qt::RichText);
        richCaption.resize(180, 28);
        auto renderCaption = [&] {
            QImage image(richCaption.size(), QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            richCaption.render(&image);
            return image;
        };
        const QString display = richLabelTranslation(&richCaption);
        const QImage chinese = renderCaption();
        toggleTranslation();
        const QImage english = renderCaption();
        toggleTranslation();
        check(display == entry.second && chinese != english &&
              richCaption.text() == entry.first,
              "Nuke explicit-rich knob caption paints Chinese and retains source");
    }
    g_translations["Short"] = QStringLiteral("这是一段较长的中文控件标题").toUtf8().toStdString();
    QWidget captionParent;
    QLabel wideCaption(QStringLiteral("<b>Short"), &captionParent);
    wideCaption.setTextFormat(Qt::RichText);
    wideCaption.resize(40, 24);
    syncLabelDisplayWidth(&wideCaption);
    check(wideCaption.minimumWidth() > 40 &&
          wideCaption.text() == QStringLiteral("<b>Short"),
          "Nuke rich knob caption reserves measured Chinese width without source mutation");
    QLabel richHeightCaption(QStringLiteral("<i>Height Probe</i>"), &captionParent);
    richHeightCaption.setTextFormat(Qt::RichText);
    richHeightCaption.setFixedHeight(10);
    richHeightCaption.resize(240, 10);
    const QString heightDisplay = QStringLiteral("<i>中文高度测试</i>");
    QTextDocument heightDocument;
    heightDocument.setDocumentMargin(0);
    heightDocument.setDefaultFont(richHeightCaption.font());
    heightDocument.setHtml(heightDisplay);
    heightDocument.setTextWidth(richHeightCaption.contentsRect().width());
    const int heightRequired = static_cast<int>(std::ceil(heightDocument.size().height()));
    syncRichDisplayHeight(&richHeightCaption, heightDisplay);
    const int firstHeight = richHeightCaption.minimumHeight();
    for (int i = 0; i < 8; ++i)
        syncRichDisplayHeight(&richHeightCaption, heightDisplay);
    check(firstHeight >= heightRequired &&
          richHeightCaption.minimumHeight() == firstHeight &&
          richHeightCaption.text() == QStringLiteral("<i>Height Probe</i>"),
          "reviewed rich caption height follows Chinese glyphs without accumulation");
    syncRichDisplayHeight(&richHeightCaption, {});
    check(richHeightCaption.minimumHeight() == 10 &&
          richHeightCaption.maximumHeight() == 10 &&
          richHeightCaption.text() == QStringLiteral("<i>Height Probe</i>"),
          "English rich caption restores host height and source");
    g_translations.erase("Short");
    const QString proseSource = QStringLiteral(
        "Click the above check mark if you want the operator to read your mind "
        "and do the comp automatically. Uncheck, if you prefer manual labor.");
    const QString proseDisplay = dictionaryExact(proseSource);
    QWidget proseParent;
    QLabel proseLabel(proseSource, &proseParent);
    const int proseTargetWidth = proseLabel.fontMetrics().horizontalAdvance(proseDisplay);
    proseLabel.resize(qMax(20, proseTargetWidth - 3), 28);
    syncLabelDisplayWidth(&proseLabel);
    check(proseSource.size() > 128 && !proseDisplay.isEmpty() &&
          proseLabel.minimumWidth() >= proseTargetWidth + 2 &&
          proseLabel.text() == proseSource,
          "long reviewed node caption reserves Chinese width without mutating the label");
    HostPaintLabel hostLabel(QStringLiteral("Node Graph"));
    hostLabel.resize(220, 48);
    QImage hostPixels(hostLabel.size(), QImage::Format_ARGB32_Premultiplied);
    hostPixels.fill(Qt::transparent);
    hostLabel.render(&hostPixels);
    check(hostLabel.paintCalls > 0 &&
          hostPixels.pixelColor(2, 2) == QColor(231, 31, 45) &&
          hostLabel.text() == QStringLiteral("Node Graph"),
          "QLabel subclass paintEvent retains host drawing and source text");
    QLabel selectable(QStringLiteral("Node Graph"));
    selectable.setTextFormat(Qt::PlainText);
    selectable.setTextInteractionFlags(Qt::TextSelectableByMouse);
    selectable.resize(220, 48);
    auto renderSelectable = [&] {
        QImage image(selectable.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        selectable.render(&image);
        return image;
    };
    const bool selectableUsesNativePaint = !canPaintLabelDirectly(&selectable);
    renderSelectable();
    selectable.setSelection(0, 4);
    renderSelectable();
    check(selectable.selectedText() == QStringLiteral("Node") &&
          selectableUsesNativePaint && !canPaintLabelDirectly(&selectable) &&
          selectable.text() == QStringLiteral("Node Graph"),
          "selectable QLabel keeps native paint path and source text");
    app.removeEventFilter(&groupFilter);
    g_translations["BigCat"] = QStringLiteral("大规模机器学习训练").toUtf8().toStdString();
    toggleTranslation();
    QTabWidget widthTabs;
    QWidget firstTab;
    QWidget secondTab;
    widthTabs.addTab(&firstTab, QStringLiteral("BigCat"));
    auto* widthBar = widthTabs.tabBar();
    widthTabs.resize(800, 200);
    widthTabs.show();
    QApplication::processEvents();
    QStyle* originalTabStyle = widthBar->style();
    const int nativeTabWidth = widthBar->tabRect(0).width();
    toggleTranslation();
    check(widthBar->tabText(0) == QStringLiteral("BigCat") &&
          translated(widthBar->tabText(0)) == QStringLiteral("大规模机器学习训练") &&
          widthBar->style() == originalTabStyle &&
          widthBar->tabRect(0).width() > nativeTabWidth &&
          widthBar->tabRect(0).width() >=
              widthBar->fontMetrics().horizontalAdvance(
                  QStringLiteral("大规模机器学习训练")) &&
          widthBar->tabAt(widthBar->tabRect(0).center()) == 0,
          "property tab allocates Chinese glyph width while keeping host source and hit target");
    toggleTranslation();
    check(widthBar->tabText(0) == QStringLiteral("BigCat") &&
          widthBar->style() == originalTabStyle &&
          widthBar->tabRect(0).width() == nativeTabWidth,
          "property tab restores native geometry and host text in English mode");
    toggleTranslation();
    widthTabs.addTab(&secondTab, QStringLiteral("Node"));
    check(widthTabs.widget(0) == &firstTab && widthTabs.widget(1) == &secondTab,
          "property tab display hook preserves page identity");
    g_translations["LateTab"] =
        QStringLiteral("后来创建的中文属性页").toUtf8().toStdString();
    QTabBar lateBar;
    QStyle* lateHostStyle = lateBar.style();
    const bool lateHostOwnStyle = lateBar.testAttribute(Qt::WA_SetStyle);
    lateBar.addTab(QStringLiteral("LateTab"));
    check(lateBar.style() == lateHostStyle &&
          lateBar.tabText(0) == QStringLiteral("LateTab") &&
          lateBar.tabRect(0).width() >= lateBar.fontMetrics().horizontalAdvance(
              QStringLiteral("后来创建的中文属性页")) &&
          lateBar.tabAt(lateBar.tabRect(0).center()) == 0,
          "tab created after width hook gets its Chinese glyph width and hit area");
    toggleTranslation();
    check(lateBar.style() == lateHostStyle &&
          lateBar.tabText(0) == QStringLiteral("LateTab") &&
          lateBar.testAttribute(Qt::WA_SetStyle) == lateHostOwnStyle,
          "late property tab restores its host style in English mode");
    toggleTranslation();
    QTabBar styledTabs;
    styledTabs.setStyleSheet(QStringLiteral("QTabBar { background: #303030; }"));
    const bool styledTabsOwnStyle = styledTabs.testAttribute(Qt::WA_SetStyle);
    styledTabs.addTab(QStringLiteral("BigCat"));
    QStyle* styledTabStyle = styledTabs.style();
    check(styledTabs.tabRect(0).width() >= styledTabs.fontMetrics().horizontalAdvance(
              QStringLiteral("大规模机器学习训练")),
          "native stylesheet tab measurement fits Chinese text");
    styledTabs.setStyleSheet(QStringLiteral("QTabBar { background: #404040; }"));
    check(styledTabs.style() == styledTabStyle &&
          styledTabs.tabRect(0).width() >= styledTabs.fontMetrics().horizontalAdvance(
              QStringLiteral("大规模机器学习训练")),
          "stylesheet refresh preserves tab style and Chinese width");
    styledTabs.setStyleSheet(QStringLiteral("QTabBar::tab { padding: 4px; }"));
    for (int i = 0; i < 4; ++i) {
        styledTabs.setStyleSheet(QStringLiteral("QTabBar::tab { padding: %1px; }")
            .arg(4 + i));
    }
    check(styledTabs.style() == styledTabStyle,
          "item stylesheet updates preserve native tab style identity");
    check(styledTabs.tabRect(0).width() >= styledTabs.fontMetrics().horizontalAdvance(
              QStringLiteral("大规模机器学习训练")),
          "item stylesheet tab reserves translated glyph width");
    g_translations["AliasA"] = QStringLiteral("相同标题").toUtf8().toStdString();
    g_translations["AliasB"] = QStringLiteral("相同标题").toUtf8().toStdString();
    QTabWidget aliasTabs;
    QWidget aliasA;
    QWidget aliasB;
    aliasTabs.addTab(&aliasA, QStringLiteral("AliasA"));
    aliasTabs.addTab(&aliasB, QStringLiteral("AliasB"));
    aliasTabs.tabBar()->moveTab(0, 1);
    toggleTranslation();
    check(aliasTabs.widget(0) == &aliasB && aliasTabs.widget(1) == &aliasA &&
          aliasTabs.tabText(0) == QStringLiteral("AliasB") &&
          aliasTabs.tabText(1) == QStringLiteral("AliasA"),
          "reordered tabs retain each page's host source");
    toggleTranslation();
    QWidget widthParent;
    QLabel measuredLabel(QStringLiteral("WidthLabel"), &widthParent);
    measuredLabel.resize(60, 24);
    g_translations["WidthLabel"] = QStringLiteral("较长的中文标签测试").toUtf8().toStdString();
    syncLabelDisplayWidth(&measuredLabel);
    check(measuredLabel.minimumWidth() >= measuredLabel.fontMetrics().horizontalAdvance(
               QStringLiteral("较长的中文标签测试")) &&
           measuredLabel.text() == QStringLiteral("WidthLabel"),
           "label width follows translated glyphs without changing source");
    for (const bool viaEventFilter : {false, true}) {
        QWidget parent;
        parent.resize(320, 100);
        ClosePanelOnDisplayData model;
        model.appendRow(new QStandardItem(QStringLiteral("WidthLabel")));
        QPointer<QComboBox> combo = new QComboBox(&parent);
        combo->setModel(&model);
        parent.show();
        combo->showPopup();
        QCoreApplication::processEvents();
        QPointer<QWidget> popup = combo->view()->window();
        model.panel = combo;
        // A host model may synchronously close the panel while itemText is
        // read. The popup scanner already stops; its caller must stop as well.
        bool consumed = true;
        if (viaEventFilter) {
            TranslatorFilter filter;
            QEvent event(QEvent::Show);
            consumed = filter.eventFilter(popup.data(), &event);
        } else {
            refreshLayouts(WidgetSnapshot{popup.data()}, true);
        }
        check(!combo && !popup && consumed, viaEventFilter
            ? "width lifecycle filter consumes event after receiver deletion"
            : "visible layout refresh stops after width callback deletes receiver");
    }
    QLabel repeatedLabel(QStringLiteral("WidthLabel"), &widthParent);
    repeatedLabel.resize(60, 24);
    syncControlDisplayWidth(&repeatedLabel, repeatedLabel.text(), 30);
    const int firstReservation = repeatedLabel.minimumWidth();
    syncControlDisplayWidth(&repeatedLabel, repeatedLabel.text(), 30);
    check(firstReservation > 60 && repeatedLabel.minimumWidth() == firstReservation,
          "repeated width measurement does not compound a constrained label deficit");
    QLabel fixedLabel(QStringLiteral("WidthLabel"), &widthParent);
    fixedLabel.setFixedWidth(60);
    syncLabelDisplayWidth(&fixedLabel);
    const int fixedLabelTarget = fixedLabel.fontMetrics().horizontalAdvance(
        QStringLiteral("较长的中文标签测试"));
    const int fixedLabelReservation = fixedLabel.minimumWidth();
    for (int i = 0; i < 8; ++i) syncLabelDisplayWidth(&fixedLabel);
    check(fixedLabelReservation >= fixedLabelTarget &&
          fixedLabel.minimumWidth() == fixedLabelReservation &&
          fixedLabel.maximumWidth() == fixedLabelReservation &&
          fixedLabel.text() == QStringLiteral("WidthLabel"),
          "fixed-width label expands once for Chinese and keeps host source");
    fixedLabel.setText(QStringLiteral("Short"));
    syncLabelDisplayWidth(&fixedLabel);
    check(fixedLabel.minimumWidth() == 60 && fixedLabel.maximumWidth() == 60 &&
          !g_controlWidths.contains(&fixedLabel) &&
          fixedLabel.text() == QStringLiteral("Short"),
          "source change restores both native fixed-width constraints");
    QLabel retunedLabel(QStringLiteral("WidthLabel"), &widthParent);
    retunedLabel.setFixedWidth(55);
    syncLabelDisplayWidth(&retunedLabel);
    retunedLabel.setFixedWidth(78);
    syncLabelDisplayWidth(&retunedLabel);
    const bool retunedFits = retunedLabel.minimumWidth() >= fixedLabelTarget &&
        retunedLabel.maximumWidth() >= retunedLabel.minimumWidth();
    g_enabled = false;
    syncLabelDisplayWidth(&retunedLabel);
    const bool hostConstraintRetained = retunedLabel.minimumWidth() == 78 &&
        retunedLabel.maximumWidth() == 78;
    g_enabled = true;
    check(retunedFits && hostConstraintRetained &&
          retunedLabel.text() == QStringLiteral("WidthLabel"),
          "later host fixed-width change becomes the restoration baseline");
    QLabel oneSideLabel(QStringLiteral("WidthLabel"), &widthParent);
    oneSideLabel.resize(60, 24);
    oneSideLabel.setMaximumWidth(80);
    syncLabelDisplayWidth(&oneSideLabel);
    oneSideLabel.setMinimumWidth(90);
    syncLabelDisplayWidth(&oneSideLabel);
    g_enabled = false;
    syncLabelDisplayWidth(&oneSideLabel);
    const bool oneSideHostConstraintRetained =
        oneSideLabel.minimumWidth() == 90 && oneSideLabel.maximumWidth() == 90;
    g_enabled = true;
    check(oneSideHostConstraintRetained &&
          oneSideLabel.text() == QStringLiteral("WidthLabel"),
          "one-sided host minimum edit releases the hook-owned maximum");
    {
        TranslatorFilter sourceChangeFilter;
        app.installEventFilter(&sourceChangeFilter);
        QLabel changingLabel(QStringLiteral("WidthLabel"), &widthParent);
        changingLabel.resize(60, 24);
        syncLabelDisplayWidth(&changingLabel);
        const int oldMinimum = changingLabel.minimumWidth();
        changingLabel.setText(QStringLiteral("Short"));
        QImage render(changingLabel.size(), QImage::Format_ARGB32_Premultiplied);
        render.fill(Qt::transparent);
        changingLabel.render(&render);
        check(oldMinimum > 60 && changingLabel.minimumWidth() == 0 &&
              !g_controlWidths.contains(&changingLabel) &&
              changingLabel.text() == QStringLiteral("Short"),
              "paint releases stale reserved width after label source changes");
        app.removeEventFilter(&sourceChangeFilter);
    }
    QLabel fieldLabel(QStringLiteral("Output Resolution:"), &widthParent);
    fieldLabel.resize(260, 28);
    fieldLabel.setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    g_translations["Output Resolution:"] =
        QStringLiteral("输出分辨率：").toUtf8().toStdString();
    const QString fieldSource = fieldLabel.text();
    const QString fieldDisplay = translated(fieldSource);
    const QRect sourceRect = fieldLabel.contentsRect();
    int fieldFlags = static_cast<int>(fieldLabel.alignment());
    const QRect displayRect = fieldLabelPaintRect(
        &fieldLabel, sourceRect, fieldFlags, fieldSource, fieldDisplay);
    const QFontMetrics fieldMetrics(fieldLabel.font());
    int sourceRun = 0;
    int bearingCorrection = 0;
    {
        NukeFontMetricsHooks::RawMeasurementScope raw;
        sourceRun = fieldMetrics.horizontalAdvance(fieldSource);
        const int displayRun = fieldMetrics.horizontalAdvance(fieldDisplay);
        bearingCorrection = qBound(-fieldMetrics.height(),
            (displayRun - fieldMetrics.boundingRect(fieldDisplay).right()) -
            (sourceRun - fieldMetrics.boundingRect(fieldSource).right()),
            fieldMetrics.height());
    }
    check(!fieldDisplay.isEmpty() &&
          displayRect.left() == sourceRect.left() &&
          displayRect.width() == sourceRun + bearingCorrection &&
          (fieldFlags & Qt::AlignRight) &&
          fieldLabel.text() == fieldSource &&
          fieldLabel.alignment() == (Qt::AlignLeft | Qt::AlignVCenter),
          "shorter Chinese form label keeps native right edge and source alignment");
    fieldLabel.setAttribute(Qt::WA_TranslucentBackground);
    TranslatorFilter fieldFilter;
    app.installEventFilter(&fieldFilter);
    auto renderField = [&] {
        QImage image(fieldLabel.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        fieldLabel.render(&image);
        return image;
    };
    auto glyphRight = [](const QImage& image) {
        int right = -1;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (qAlpha(image.pixel(x, y)) > 64) right = qMax(right, x);
        return right;
    };
    g_enabled = false;
    const QImage englishField = renderField();
    g_enabled = true;
    const QImage chineseField = renderField();
    app.removeEventFilter(&fieldFilter);
    check(glyphRight(englishField) >= 0 &&
          qAbs(glyphRight(englishField) - glyphRight(chineseField)) <= 3 &&
          englishField != chineseField && fieldLabel.text() == fieldSource,
          "painted Chinese form label preserves the English glyph edge and host text");
    QPushButton measuredButton(QStringLiteral("WidthButton"), &widthParent);
    measuredButton.resize(90, 28);
    g_translations["WidthButton"] = QStringLiteral("较长的中文按钮测试").toUtf8().toStdString();
    syncButtonDisplayWidth(&measuredButton);
    check(measuredButton.minimumWidth() > 90 &&
          measuredButton.text() == QStringLiteral("WidthButton"),
          "button width follows translated glyphs without changing source");
    QPushButton naturalButton(QStringLiteral("WidthButton"), &widthParent);
    const int naturalButtonHint = naturalButton.sizeHint().width();
    naturalButton.resize(naturalButtonHint, naturalButton.sizeHint().height());
    syncButtonDisplayWidth(&naturalButton);
    check(naturalButton.minimumWidth() <= naturalButtonHint + 2 &&
          naturalButton.sizeHint().width() == naturalButtonHint,
          "naturally measured Chinese button receives no duplicate width compensation");
    CompactTextButton fixedTextButton(QStringLiteral("WidthButton"), &widthParent);
    fixedTextButton.setFixedWidth(50);
    syncButtonDisplayWidth(&fixedTextButton);
    const int fixedButtonTarget = fixedTextButton.fontMetrics().horizontalAdvance(
        QStringLiteral("较长的中文按钮测试"));
    check(fixedTextButton.sizeHint().width() <
              fixedTextButton.fontMetrics().horizontalAdvance(fixedTextButton.text()) &&
          fixedTextButton.minimumWidth() >= fixedButtonTarget &&
          fixedTextButton.maximumWidth() >= fixedTextButton.minimumWidth() &&
          fixedTextButton.text() == QStringLiteral("WidthButton"),
          "compact text button expands despite a narrow native size hint");
    QToolButton iconOnlyButton(&widthParent);
    iconOnlyButton.setText(QStringLiteral("WidthButton"));
    iconOnlyButton.setFixedWidth(32);
    syncButtonDisplayWidth(&iconOnlyButton);
    check(iconOnlyButton.minimumWidth() == 32 &&
          iconOnlyButton.maximumWidth() == 32 &&
          iconOnlyButton.text() == QStringLiteral("WidthButton"),
          "icon-only tool button keeps its native width and source");
    QComboBox measuredCombo(&widthParent);
    measuredCombo.addItem(QStringLiteral("Geo to"), 17);
    measuredCombo.resize(70, 28);
    syncComboDisplayWidth(&measuredCombo);
    check(measuredCombo.minimumWidth() > 70 &&
          measuredCombo.currentText() == QStringLiteral("Geo to") &&
          measuredCombo.currentData().toInt() == 17,
          "combo width grows while item text and data stay original");
    QComboBox fixedCombo(&widthParent);
    fixedCombo.addItem(QStringLiteral("Geo to"), 19);
    fixedCombo.setFixedWidth(70);
    syncComboDisplayWidth(&fixedCombo);
    check(fixedCombo.minimumWidth() > 70 &&
          fixedCombo.maximumWidth() >= fixedCombo.minimumWidth() &&
          fixedCombo.currentText() == QStringLiteral("Geo to") &&
          fixedCombo.currentData().toInt() == 19,
          "fixed-width combo expands without changing item text or data");
    QComboBox popupCombo(&widthParent);
    popupCombo.addItem(QStringLiteral("hiero/shot"), 42);
    popupCombo.setFixedWidth(95);
    popupCombo.show();
    popupCombo.showPopup();
    QApplication::processEvents();
    QWidget* comboPopup = popupCombo.view()->window();
    // Exercise host-specific fixed popup/view constraints even when native Qt
    // chooses a wider popup through the shared font-metrics hook.
    comboPopup->setFixedWidth(95);
    popupCombo.view()->setFixedWidth(95);
    syncComboPopupWidth(comboPopup);
    QApplication::processEvents();
    const int originalPopupMinimum = g_comboPopupWidths.value(comboPopup).originalMinimum;
    const int originalPopupViewMinimum =
        g_comboPopupWidths.value(comboPopup).originalViewMinimum;
    const QString popupTranslation = translated(QStringLiteral("hiero/shot"));
    const int popupTextWidth =
        popupCombo.fontMetrics().horizontalAdvance(popupTranslation);
    const bool popupTextFits = popupCombo.view()->isVisible() ?
        popupCombo.view()->viewport()->width() >= popupTextWidth :
        popupCombo.view()->minimumWidth() >= popupTextWidth;
    check(comboPopup && popupTextFits &&
          popupCombo.itemText(0) == QStringLiteral("hiero/shot") &&
          popupCombo.itemData(0).toInt() == 42,
          "combo popup fits translated item without changing source or data");
    const int translatedPopupMinimum = comboPopup->minimumWidth();
    popupCombo.setItemText(0, QStringLiteral("A"));
    syncComboPopupWidth(comboPopup);
    // Even a one-letter item may have a native delegate minimum (120 px on
    // Fusion). The fallback must shrink to that native requirement, not to a
    // host clamp that is too narrow for the delegate itself.
    const int shortPopupMinimum = qMax(qMax(originalPopupMinimum, popupCombo.width()),
        popupCombo.view()->sizeHintForColumn(0) +
            g_comboPopupWidths.value(comboPopup).originalOuterOverhead);
    check(comboPopup->minimumWidth() == shortPopupMinimum &&
          comboPopup->minimumWidth() < translatedPopupMinimum &&
          popupCombo.view()->minimumWidth() >= popupCombo.view()->sizeHintForColumn(0),
          "combo popup drops stale Chinese space while retaining native delegate width");
    syncComboPopupWidth(comboPopup);
    check(comboPopup->minimumWidth() == shortPopupMinimum &&
          g_comboPopupWidths.value(comboPopup).appliedMinimum == shortPopupMinimum,
          "short combo item does not repeatedly reapply stale popup width");
    popupCombo.setItemText(0, QStringLiteral("hiero/shot"));
    syncComboPopupWidth(comboPopup);
    check(g_comboPopupWidths.contains(comboPopup) &&
          g_comboPopupWidths.value(comboPopup).appliedMinimum > originalPopupMinimum,
          "combo popup reserves width again after its item grows");
    popupCombo.hidePopup();
    toggleTranslation();
    QMenuBar measuredMenu(&widthParent);
    QAction* fileAction = measuredMenu.addAction(QStringLiteral("File"));
    QMenu* cacheMenu = measuredMenu.addMenu(QStringLiteral("Cache"));
    g_translations["WidthMenuSource"] =
        QStringLiteral("这是用于自动扩展顶部菜单宽度的中文测试项").toUtf8().toStdString();
    QAction* wideAction = measuredMenu.addAction(QStringLiteral("WidthMenuSource"));
    g_translations["SecondWidthSource"] = QStringLiteral("短").toUtf8().toStdString();
    QAction* shortAction = measuredMenu.addAction(QStringLiteral("SecondWidthSource"));
    const QFont originalMenuFont = measuredMenu.font();
    QStyle* originalMenuStyle = measuredMenu.style();
    const int nativeWide = measuredMenu.actionGeometry(wideAction).width();
    const int nativeShort = measuredMenu.actionGeometry(shortAction).width();
    toggleTranslation();
    auto findHostMenu = [&measuredMenu](const QString& source) -> QMenu* {
        for (QAction* action : measuredMenu.actions())
            if (action->text() == source) return action->menu();
        return nullptr;
    };
    check(fileAction->text() == QStringLiteral("File") &&
          findHostMenu(QStringLiteral("Cache")) == cacheMenu &&
          wideAction->text() == QStringLiteral("WidthMenuSource") &&
          measuredMenu.font() == originalMenuFont &&
          measuredMenu.style() == originalMenuStyle &&
          measuredMenu.actionGeometry(wideAction).width() > nativeWide &&
          measuredMenu.actionGeometry(shortAction).width() < nativeShort &&
          measuredMenu.actionAt(measuredMenu.actionGeometry(wideAction).center()) ==
              wideAction &&
          measuredMenu.actionGeometry(wideAction).width() >=
              QFontMetrics(originalMenuFont).horizontalAdvance(
                  QStringLiteral("这是用于自动扩展顶部菜单宽度的中文测试项")),
          "menu layout reserves Chinese width without changing Nuke lookup labels");
    QMenuBar styledMenu;
    styledMenu.setStyleSheet(QStringLiteral("QMenuBar { background: #303030; }"));
    const bool styledMenuOwnStyle = styledMenu.testAttribute(Qt::WA_SetStyle);
    QAction* styledAction = styledMenu.addAction(QStringLiteral("WidthMenuSource"));
    QStyle* styledMenuStyle = styledMenu.style();
    check(styledMenu.actionGeometry(styledAction).width() >=
              styledMenu.fontMetrics().horizontalAdvance(
                  QStringLiteral("这是用于自动扩展顶部菜单宽度的中文测试项")),
          "native stylesheet menu measurement fits Chinese text");
    styledMenu.setStyleSheet(QStringLiteral("QMenuBar { background: #404040; }"));
    check(styledMenu.style() == styledMenuStyle &&
          styledMenu.actionGeometry(styledAction).width() >=
              styledMenu.fontMetrics().horizontalAdvance(
                  QStringLiteral("这是用于自动扩展顶部菜单宽度的中文测试项")),
          "stylesheet refresh preserves menu style and Chinese width");
    styledMenu.setStyleSheet(QStringLiteral("QMenuBar::item { padding: 4px; }"));
    for (int i = 0; i < 4; ++i) {
        styledMenu.setStyleSheet(QStringLiteral("QMenuBar::item { padding: %1px; }")
            .arg(4 + i));
    }
    check(styledMenu.style() == styledMenuStyle,
          "item stylesheet updates preserve native menu style identity");
    check(styledMenu.actionGeometry(styledAction).width() >=
              styledMenu.fontMetrics().horizontalAdvance(
                  QStringLiteral("这是用于自动扩展顶部菜单宽度的中文测试项")),
          "item stylesheet menu reserves translated glyph width");
    toggleTranslation();
    check(styledTabs.testAttribute(Qt::WA_SetStyle) == styledTabsOwnStyle &&
          styledMenu.testAttribute(Qt::WA_SetStyle) == styledMenuOwnStyle &&
          styledTabs.tabText(0) == QStringLiteral("BigCat") &&
          styledAction->text() == QStringLiteral("WidthMenuSource"),
          "English toggle restores stylesheet bar inheritance and host captions");
    toggleTranslation();
    QMenu measuredPopup(&widthParent);
    measuredPopup.setFixedWidth(120);
    QAction* popupAction = measuredPopup.addAction(QStringLiteral("PopupWidthSource"));
    popupAction->setData(31);
    g_translations["PopupWidthSource"] =
        QStringLiteral("Hiero 镜头（hiero/camera）").toUtf8().toStdString();
    syncMenuDisplayWidths(&measuredPopup);
    check(measuredPopup.minimumWidth() == 120 &&
          measuredPopup.maximumWidth() >= measuredPopup.sizeHint().width() &&
          measuredPopup.maximumWidth() >= measuredPopup.fontMetrics().horizontalAdvance(
              QStringLiteral("Hiero 镜头（hiero/camera）")) &&
          popupAction->data().toInt() == 31 &&
          popupAction->text() == QStringLiteral("PopupWidthSource"),
          "popup menu fits translated item without changing action text or data");
    measuredPopup.show();
    QApplication::processEvents();
    check(measuredPopup.width() >= measuredPopup.minimumWidth() &&
          measuredPopup.actionGeometry(popupAction).width() >=
              measuredPopup.fontMetrics().horizontalAdvance(
                  QStringLiteral("Hiero 镜头（hiero/camera）")),
          "visible popup allocates its translated item width");
    popupAction->setText(QStringLiteral("Short"));
    syncMenuDisplayWidths(&measuredPopup);
    check(measuredPopup.minimumWidth() == 120 && measuredPopup.maximumWidth() == 120 &&
          !g_menuWidths.contains(&measuredPopup),
          "menu releases stale Chinese width after its action becomes short");
    popupAction->setText(QStringLiteral("PopupWidthSource"));
    syncMenuDisplayWidths(&measuredPopup);
    check(g_menuWidths.contains(&measuredPopup),
          "menu reserves width again after its action grows");
    measuredPopup.hide();
    {
        TranslatorFilter widthFilter;
        app.installEventFilter(&widthFilter);
        QMenu batchedPopup(&widthParent);
        batchedPopup.setFixedWidth(120);
        for (int i = 0; i < 80; ++i)
            batchedPopup.addAction(QStringLiteral("PopupWidthSource"));
        check(g_pendingMenuWidthRefreshes.contains(&batchedPopup) &&
              !g_menuWidths.contains(&batchedPopup),
              "incremental menu actions queue one deferred width scan");
        QApplication::processEvents();
        check(!g_pendingMenuWidthRefreshes.contains(&batchedPopup) &&
              g_menuWidths.contains(&batchedPopup),
              "deferred menu scan reserves the translated width");
        QMenu shownPopup(&widthParent);
        shownPopup.setFixedWidth(120);
        shownPopup.addAction(QStringLiteral("PopupWidthSource"));
        check(g_pendingMenuWidthRefreshes.contains(&shownPopup),
              "menu action waits for a coalesced width refresh");
        shownPopup.show();
        check(!g_pendingMenuWidthRefreshes.contains(&shownPopup) &&
              g_menuWidths.contains(&shownPopup),
              "menu Show measures width synchronously");
        shownPopup.hide();

        QStandardItemModel popupModel;
        popupModel.appendRow(new QStandardItem(QStringLiteral("hiero/shot")));
        // A visible top-level combo is required: hidden parents can suppress
        // popup visibility on Nuke's Qt platform, so model refreshes should
        // correctly wait for the next Show in that case.
        QComboBox observedCombo;
        observedCombo.setModel(&popupModel);
        observedCombo.setFixedWidth(95);
        observedCombo.show();
        observedCombo.showPopup();
        QApplication::processEvents();
        QWidget* observedPopup = observedCombo.view()->window();
        observedPopup->setFixedWidth(95);
        observedCombo.view()->setFixedWidth(95);
        refreshComboPopupWidthNow(observedPopup);
        QApplication::processEvents();
        const int observedNativeMinimum =
            g_comboPopupWidths.value(observedPopup).originalMinimum;
        const int observedTranslatedMinimum = observedPopup->minimumWidth();
        check(g_comboPopupObservers.contains(observedPopup) &&
              g_comboPopupWidths.contains(observedPopup),
              "visible combo popup observes its source model");
        observedPopup->show();
        QApplication::processEvents();
        popupModel.setData(popupModel.index(0, 0), QStringLiteral("A"));
        check(g_pendingComboPopupWidthRefreshes.contains(observedPopup),
              "combo model data change queues a retained popup width refresh");
        QApplication::processEvents();
        const auto shrunkPopupState = g_comboPopupWidths.value(observedPopup);
        const int nativePopupCapacity = qBound(shrunkPopupState.originalMinimum,
            shrunkPopupState.originalWidth, shrunkPopupState.originalMaximum);
        const int nativeShortMinimum = observedCombo.width() > nativePopupCapacity ?
            observedCombo.width() : shrunkPopupState.originalMinimum;
        const int expectedShortMinimum = qMax(nativeShortMinimum,
            observedCombo.view()->sizeHintForColumn(0) + shrunkPopupState.originalOuterOverhead);
        check(observedPopup->minimumWidth() == expectedShortMinimum &&
              observedPopup->minimumWidth() < observedTranslatedMinimum,
              "combo popup releases translated width after model data shrinks");
        observedPopup->show();
        QApplication::processEvents();
        popupModel.appendRow(new QStandardItem(QStringLiteral("hiero/shot")));
        check(g_pendingComboPopupWidthRefreshes.contains(observedPopup),
              "combo model row insertion queues a retained popup width refresh");
        QApplication::processEvents();
        check(g_comboPopupWidths.contains(observedPopup) &&
              observedPopup->minimumWidth() > observedNativeMinimum,
              "combo popup grows after model row insertion");
        observedCombo.hidePopup();
        app.removeEventFilter(&widthFilter);
    }
    toggleTranslation();
    check(measuredLabel.minimumWidth() == 0, "English mode restores label width");
    check(measuredButton.minimumWidth() == 0, "English mode restores button width");
    check(measuredCombo.minimumWidth() == 0, "English mode restores combo width");
    check(fixedTextButton.minimumWidth() == 50 &&
          fixedTextButton.maximumWidth() == 50 &&
          fixedCombo.minimumWidth() == 70 && fixedCombo.maximumWidth() == 70,
          "English mode restores both constraints of fixed text controls");
    check(comboPopup->minimumWidth() == originalPopupMinimum &&
          popupCombo.view()->minimumWidth() == originalPopupViewMinimum &&
          popupCombo.itemText(0) == QStringLiteral("hiero/shot") &&
          !g_comboPopupWidths.contains(comboPopup),
          "English mode restores hidden combo popup width and source");
    check(fileAction->text() == QStringLiteral("File") &&
          findHostMenu(QStringLiteral("Cache")) == cacheMenu &&
          measuredMenu.font() == originalMenuFont &&
          measuredMenu.style() == originalMenuStyle &&
          measuredMenu.actionGeometry(wideAction).width() == nativeWide &&
          measuredMenu.actionGeometry(shortAction).width() == nativeShort,
          "English mode restores menu layout and retains native lookup labels");
    check(popupAction->text() == QStringLiteral("PopupWidthSource") &&
          measuredPopup.minimumWidth() == 120 && measuredPopup.maximumWidth() == 120 &&
          !g_menuWidths.contains(&measuredPopup),
          "English mode restores hidden popup text and host width");
    toggleTranslation();
    const QString richSource = QStringLiteral(
        "<b>Autosave of untitled script found.</b><br/>Restore autosaved script?");
    const QString richTarget = QStringLiteral(
        "<b>找到未命名工程的自动保存文件。</b><br/>是否恢复自动保存的工程？");
    g_translations[richSource.toUtf8().toStdString()] = richTarget.toUtf8().toStdString();
    QMessageBox richNotice;
    richNotice.setText(richSource);
    auto* messageLabel = richNotice.findChild<QLabel*>(QStringLiteral("qt_msgbox_label"));
    check(messageLabel && messageLabel->text() == richSource,
          "message box starts with its host source text");
    if (messageLabel) {
        messageLabel->resize(450, 90);
        TranslatorFilter richFilter;
        app.installEventFilter(&richFilter);
        auto renderRich = [&] {
            QImage image(messageLabel->size(), QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            messageLabel->render(&image);
            return image;
        };
        const QImage chinesePixels = renderRich();
        check(messageLabel->text() == richSource && richNotice.text() == richSource,
              "rich message paint preserves QLabel and QMessageBox source");
        toggleTranslation();
        const QImage englishPixels = renderRich();
        check(chinesePixels != englishPixels && messageLabel->text() == richSource &&
              richNotice.text() == richSource,
              "rich message pixels switch to English without changing host message");
        toggleTranslation();
        const QImage returnPixels = renderRich();
        check(returnPixels != englishPixels && messageLabel->text() == richSource &&
              richNotice.text() == richSource,
              "rich message pixels return to Chinese on language toggle");
        const bool messageUsesDirectPaintWhileIdle = canPaintLabelDirectly(messageLabel);
        messageLabel->setSelection(0, 8);
        renderRich();
        check(!messageLabel->selectedText().isEmpty() &&
              messageUsesDirectPaintWhileIdle &&
              !canPaintLabelDirectly(messageLabel) &&
              messageLabel->text() == richSource,
              "message box selection uses native paint without changing source");
        messageLabel->setSelection(0, 0);
        const QString changed = QStringLiteral("<b>New user value</b>");
        richNotice.setText(changed);
        check(messageLabel->text() == changed && richNotice.text() == changed,
              "host rich message update remains authoritative");
        app.removeEventFilter(&richFilter);
    }
    check(translated(QStringLiteral("Memory: 2.8 GB (4.4%) CPU: 121.7% Disk: 0.2 MB/s Network: 0.0 MB/s")) ==
          QStringLiteral("内存：2.8 GB（4.4%） CPU：121.7% 磁盘：0.2 MB/s 网络：0.0 MB/s"),
          "numeric statistics template preserves all five measurements");
    check(g_templates.translate(QStringLiteral("Memory: file GB (4.4%) CPU: 121.7% Disk: 0.2 MB/s Network: 0.0 MB/s")).isEmpty(),
          "statistics template excludes filenames and arbitrary text");
    {
        alignas(IMAGE_NT_HEADERS) std::array<unsigned char, 1024> image{};
        auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(image.data());
        dos->e_magic = IMAGE_DOS_SIGNATURE;
        dos->e_lfanew = 1020;
        patchModuleImports(reinterpret_cast<HMODULE>(image.data()), image.size(), {});
        dos->e_lfanew = 128;
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(image.data() + dos->e_lfanew);
        nt->Signature = IMAGE_NT_SIGNATURE;
        nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC;
        auto& imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        imports.VirtualAddress = 1000;
        imports.Size = 64;
        patchModuleImports(reinterpret_cast<HMODULE>(image.data()), image.size(), {});
        imports.VirtualAddress = 512;
        imports.Size = 2 * sizeof(IMAGE_IMPORT_DESCRIPTOR);
        auto* descriptor = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(image.data() + 512);
        descriptor->Name = 1023;
        descriptor->FirstThunk = 1023;
        patchModuleImports(reinterpret_cast<HMODULE>(image.data()), image.size(), {});
        check(true, "import scanner rejects truncated headers and out-of-image RVAs");
    }
    const QString en = QStringLiteral("Node Graph"), zh = QStringLiteral("节点图");
    auto draw = [&](const QString& text) {
        QImage image(260, 60, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.setPen(Qt::black);
        painter.drawText(image.rect(), Qt::AlignCenter, text);
        painter.end();
        return image;
    };
    check(draw(en) != draw(zh) &&
          draw(QStringLiteral("obj/scn")) != draw(QStringLiteral("对象/场景")),
          "offscreen image pixels retain their source text");
    {
        const QString source = QStringLiteral(
            "The source clip is a static frame, no useful analysis will be possible.");
        const bool previous = g_viewerOverlaySources.contains(source);
        g_viewerOverlaySources.insert(source);
        ViewerWarningPaintWidget widget;
        widget.resize(320, 36);
        QImage pixels(widget.size(), QImage::Format_ARGB32_Premultiplied);
        widget.render(&pixels);
        check(widget.duringFont == QStringLiteral("Microsoft YaHei UI") &&
              widget.restoredFont == QStringLiteral("Verdana"),
              "reviewed Viewer warning on QWidget uses CJK font and restores host font");
        if (!previous) g_viewerOverlaySources.remove(source);
    }
    {
        QImage image(220, 16, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setPen(Qt::white);
        painter.setFont(QFont(QStringLiteral("Verdana"), 11));
        painter.setClipRect(QRect(0, 0, image.width(), 5));
        const QRectF originalClip = painter.clipBoundingRect();
        const QString source = QStringLiteral(
            "The source clip is a static frame, no useful analysis will be possible.");
        const QString warning = QStringLiteral("源片段为静止帧，无法进行有效分析。");
        check(g_viewerOverlayTranslations.contains(warning) &&
              !g_viewerOverlayTranslations.contains(QStringLiteral("用户输入的中文")),
              "only reviewed Viewer warning translations may receive CJK font adaptation");
        const bool previous = g_viewerOverlaySources.contains(source);
        g_viewerOverlaySources.insert(source);
        QRectF ink;
        {
            ViewerWarningFont warningFont(&painter, source, warning);
            const QPoint at = warningFont.fitPoint(QPoint(0, 1), warning);
            ink = QFontMetricsF(painter.font(), &image)
                .tightBoundingRect(warning).translated(at);
            painter.drawText(at, warning);
            check(painter.font().family() == QStringLiteral("Microsoft YaHei UI"),
                  "reviewed Viewer QImage warning uses CJK font");
        }
        if (!previous) g_viewerOverlaySources.remove(source);
        int top = image.height(), bottom = -1;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (qAlpha(image.pixel(x, y)) != 0) {
                    top = qMin(top, y);
                    bottom = qMax(bottom, y);
                }
        check(ink.left() >= 0 && ink.right() < image.width() &&
              ink.top() >= 0 && ink.bottom() < image.height() &&
              top > 0 && bottom < image.height() - 1 &&
              painter.clipBoundingRect() == originalClip &&
              painter.font().family() == QStringLiteral("Verdana"),
              "Viewer warning fits CJK ink inside image and restores host clip");
    }
    auto drawUi = [](const QString& text) {
        QLabel label(text);
        label.setTextFormat(Qt::PlainText);
        label.setAlignment(Qt::AlignCenter);
        label.resize(300, 60);
        QImage image(label.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        label.render(&image);
        return image;
    };
    check(drawUi(en) == drawUi(zh), "widget paint pixels translate without changing label text");
    auto drawNote = [&](const QString& text) {
        QImage image(640, 100, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.setPen(Qt::black);
        painter.drawText(image.rect(), Qt::AlignLeft | Qt::TextWordWrap, text);
        painter.end();
        return image;
    };
    check(drawNote(exampleNote) != drawNote(exampleNoteZh),
          "offscreen multiline image pixels keep source text");
    {
        const QString source = QStringLiteral("* Changing this setting requires a restart to take effect.");
        const QString target = QStringLiteral("* 更改此设置后需重新启动才能生效。");
        auto renderNotice = [](const QString& text) {
            QLabel label(text);
            label.setTextFormat(Qt::PlainText);
            label.setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
            QFont font = label.font();
            font.setItalic(true);
            label.setFont(font);
            label.resize(620, 36);
            QImage image(label.size(), QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            label.render(&image);
            return image;
        };
        TranslatorFilter filter;
        app.installEventFilter(&filter);
        check(renderNotice(source) == renderNotice(target),
              "italic plain restart notice paints reviewed Chinese text");
        app.removeEventFilter(&filter);
    }
    check(drawUi(QStringLiteral("Merge12 (over)")) == drawUi(QStringLiteral("合并12（上覆）")),
          "operation caption paints in Chinese on a widget");
    {
        TranslatorFilter filter;
        app.installEventFilter(&filter);
        FontChangeWidget visible, hidden;
        visible.show();
        const int initialVisible = visible.changes;
        const int initialHidden = hidden.changes;
        toggleTranslation();
        toggleTranslation();
        check(visible.changes == initialVisible && hidden.changes == initialHidden &&
              !visible.property("_nuke_font_refresh_pending").isValid() &&
              !hidden.property("_nuke_font_refresh_pending").isValid(),
              "language toggle leaves ordinary host panels and their font properties alone");
        app.removeEventFilter(&filter);
    }
    check(drawUi(mixedMessage) == drawUi(QStringLiteral("无法保存文件 测试合成.nk。")),
          "mixed filename widget paint pixels match reviewed translation");
    check(QFontMetrics(app.font()).elidedText(mixedMessage, Qt::ElideRight, 1000) ==
              QStringLiteral("无法保存文件 测试合成.nk。") &&
          mixedMessage == QStringLiteral("The file 测试合成.nk could not be saved."),
          "mixed filename display elision preserves the filename and caller text");
    {
        QMenu menu;
        for (int i = 0; i < 50; ++i) menu.addAction(QStringLiteral("Test %1").arg(i));
        QSet<QMenu*> visited;
        int budget = 7;
        int labels = 0;
        collectMenuActions(&menu, [&](const QString&) { ++labels; }, visited, budget);
        check(labels == 7 && budget == 0, "menu capture shares strict action budget");
        InvalidIndexModel model;
        budget = 20;
        collectModelDeep(&model, {}, [&](const QString&) {}, 0, budget);
        check(model.rowQueries == 1 && budget == 18,
              "invalid model indices cannot recurse back into model root");

        auto* disappearing = new QStandardItemModel;
        disappearing->appendRow(new QStandardItem(QStringLiteral("Panel")));
        QPointer<QStandardItemModel> disappearingGuard(disappearing);
        budget = 20;
        int captured = 0;
        collectModelDeep(disappearing, {}, [&](const QString&) {
            ++captured;
            delete disappearing;
        }, 0, budget);
        check(!disappearingGuard && captured == 1 && budget == 19,
              "capture stops after a custom model is destroyed by a callback");
    }
    const QPalette previousPalette = app.palette();
    QPalette textPalette = previousPalette;
    textPalette.setColor(QPalette::WindowText, QColor(200, 200, 200));
    textPalette.setColor(QPalette::Shadow, QColor(33, 33, 33));
    app.setPalette(textPalette);
    auto paintLink = [&](bool hooked) {
        QImage image(240, 50, QImage::Format_ARGB32_Premultiplied);
        image.fill(QColor(50, 50, 50));
        QPainter painter(&image);
        const QString text = QStringLiteral("中/英");
        const QRect rect(10, 10, 220, 30);
        painter.setPen(QColor(33, 33, 33));
        if (hooked) hookedDrawRect(&painter, rect.translated(1, 1), Qt::AlignLeft, text, nullptr);
        else g_drawRect(&painter, rect.translated(1, 1), Qt::AlignLeft, text, nullptr);
        painter.setPen(QColor(200, 200, 200));
        if (hooked) hookedDrawRect(&painter, rect, Qt::AlignLeft, text, nullptr);
        else g_drawRect(&painter, rect, Qt::AlignLeft, text, nullptr);
        return image;
    };
    check(paintLink(true) == paintLink(false), "offscreen image keeps native text colors");
    QImage penImage(40, 40, QImage::Format_ARGB32_Premultiplied);
    QPainter penPainter(&penImage);
    penPainter.setPen(QColor(200, 200, 200, 96));
    const QPen originalPen = penPainter.pen();
    {
        PluginLabelPen tint(&penPainter, QStringLiteral("中/英"));
        check(penPainter.pen() == originalPen, "offscreen image pen is not tinted");
    }
    check(penPainter.pen() == originalPen, "link pen restored after painting");
    app.setPalette(previousPalette);
    bool hostStyleDestroyed = false;
    auto* hostStyle = new HostStyle(hostStyleDestroyed);
    app.setStyle(hostStyle);
    const QPalette expectedHostPalette = hostStyle->hostPalette();
    installProxyStyle();
    check(app.style() == hostStyle && !hostStyleDestroyed && !g_proxyStyleInstalled,
          "custom factory-named host style identity and lifetime preserved");
    if (g_enabled) toggleTranslation();
    QMenuBar hostMenu;
    hostMenu.resize(800, 34);
    QAction* hostMenuAction = hostMenu.addAction(QStringLiteral("WidthMenuSource"));
    const int hostNativeWidth = hostMenu.actionGeometry(hostMenuAction).width();
    toggleTranslation();
    const QRect hostChineseRect = hostMenu.actionGeometry(hostMenuAction);
    check(app.style() == hostStyle && !hostStyleDestroyed &&
          hostMenu.style() == hostStyle &&
          hostChineseRect.width() > hostNativeWidth &&
          hostMenu.actionAt(hostChineseRect.center()) == hostMenuAction &&
          hostMenuAction->text() == QStringLiteral("WidthMenuSource"),
          "host style supplies Chinese menu geometry and hit testing");
    hostMenu.show();
    QImage hostMenuImage(hostMenu.size(), QImage::Format_ARGB32_Premultiplied);
    hostMenuImage.fill(Qt::transparent);
    hostStyle->textPasses = 0;
    hostMenu.render(&hostMenuImage);
    check(hostStyle->textPasses > 0, "native menu retains host text painting");
    toggleTranslation();
    check(hostMenu.style() == hostStyle &&
          hostMenu.actionGeometry(hostMenuAction).width() == hostNativeWidth &&
          hostMenuAction->text() == QStringLiteral("WidthMenuSource"),
          "English toggle restores exact host menu style and action width");
    toggleTranslation();
    check(hostMenu.style() == hostStyle &&
          hostMenu.actionGeometry(hostMenuAction).width() > hostNativeWidth,
          "Chinese toggle reapplies native host menu sizing");
    hostMenu.hide();
    for (int i = 0; i < 20; ++i) {
        toggleTranslation();
        installProxyStyle();
    }
    check(app.style() == hostStyle && !hostStyleDestroyed &&
          hostStyle->hostPalette() == expectedHostPalette,
          "host-specific palette remains valid after language toggles");
    check(drawUi(en) == drawUi(zh), "custom host style retains widget text painting translation");
    {
        QListView hostView;
        QStandardItemModel sourceModel;
        QStandardItemModel referenceModel;
        sourceModel.appendRow(new QStandardItem(QStringLiteral("Camera1")));
        referenceModel.appendRow(new QStandardItem(QStringLiteral("摄像机1")));
        hostView.setModel(&sourceModel);
        auto* original = hostView.itemDelegate();
        applyWidget(&hostView);
        QStyleOptionViewItem option;
        option.initFrom(&hostView);
        option.widget = &hostView;
        option.rect = QRect(0, 0, 180, 30);
        auto paintCell = [&](QAbstractItemDelegate* painterDelegate,
                             const QModelIndex& index) {
            QImage pixels(option.rect.size(), QImage::Format_ARGB32_Premultiplied);
            pixels.fill(hostView.palette().color(QPalette::Base));
            QPainter painter(&pixels);
            painterDelegate->paint(&painter, option, index);
            return pixels;
        };
        hostStyle->textPasses = 0;
        const QImage translatedPixels = paintCell(hostView.itemDelegate(),
            sourceModel.index(0, 0));
        g_enabled = false;
        const QImage referencePixels = paintCell(original,
            referenceModel.index(0, 0));
        g_enabled = true;
        check(app.style() == hostStyle && translatedPixels == referencePixels &&
              sourceModel.index(0, 0).data().toString() == QStringLiteral("Camera1"),
              "stock item-view text matches Chinese reference through unchanged host style");
    }
    {
        bool settingsOpen = false;
        int settingsKey = Qt::Key_F12;
        ToggleHotkeyDialog settings(nullptr, settingsKey, settingsOpen, QString());
        auto* title = settings.findChild<QLabel*>(QStringLiteral("hotkeyTitle"));
        hostStyle->textPasses = 0;
        title->resize(title->sizeHint());
        title->ensurePolished();
        QImage titleImage(title->size(), QImage::Format_ARGB32_Premultiplied);
        titleImage.fill(Qt::transparent);
        title->render(&titleImage);
        check(hostStyle->textPasses == 0, "owned dialog title bypasses host embossed text style");
        check(app.style() == hostStyle && !hostStyleDestroyed,
              "owned dialog factory style leaves application style intact");
    }
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    check(hostStyleDestroyed, "custom host style destroyed only by host replacement");
    QListView view;
    auto* delegate = new HostDelegate(&view);
    view.setItemDelegate(delegate);
    applyWidget(&view);
    check(view.itemDelegate() == delegate, "custom delegate preservation");
    int nativeCommits = 0;
    int nativeCloses = 0;
    {
        const bool previousLanguage = g_enabled.exchange(false);
        QListView nativeView;
        QStandardItemModel nativeModel;
        nativeModel.appendRow(new QStandardItem(QStringLiteral("ItemViewWidthSource")));
        nativeView.setModel(&nativeModel);
        auto* nativeDelegate = dynamic_cast<QStyledItemDelegate*>(nativeView.itemDelegate());
        auto* nativeFactory = new QItemEditorFactory;
        nativeFactory->registerEditor(QMetaType::QString,
            new QItemEditorCreator<HostEditor>("text"));
        nativeDelegate->setItemEditorFactory(nativeFactory);
        QObject::connect(nativeDelegate, &QAbstractItemDelegate::commitData,
            &nativeView, [&](QWidget*) { ++nativeCommits; });
        QObject::connect(nativeDelegate, &QAbstractItemDelegate::closeEditor,
            &nativeView, [&](QWidget*, QAbstractItemDelegate::EndEditHint) { ++nativeCloses; });
        nativeView.show();
        const QModelIndex nativeIndex = nativeModel.index(0, 0);
        nativeView.edit(nativeIndex);
        auto* nativeEditor = nativeView.findChild<HostEditor*>();
        if (nativeEditor) {
            nativeEditor->setText(QStringLiteral("Edited source value"));
            QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QApplication::sendEvent(nativeEditor, &enter);
            QCoreApplication::processEvents();
        }
        check(nativeView.itemDelegate() == nativeDelegate && nativeEditor &&
              nativeCommits > 0 && nativeCloses > 0 &&
              nativeIndex.data(Qt::EditRole).toString() == QStringLiteral("Edited source value"),
              "native stock editor baseline uses original factory and commits source");
        nativeView.hide();
        g_enabled = previousLanguage;
    }
    {
        QListView stockView;
        QStandardItemModel stockModel;
        const QString source = QStringLiteral("ItemViewWidthSource");
        g_translations[source.toUtf8().toStdString()] =
            QStringLiteral("这是一个用于验证原始委托尺寸和编辑行为的中文长词条")
                .toUtf8().toStdString();
        stockModel.appendRow(new QStandardItem(source));
        stockView.setModel(&stockModel);
        auto* original = dynamic_cast<QStyledItemDelegate*>(stockView.itemDelegate());
        auto* editorFactory = new QItemEditorFactory;
        editorFactory->registerEditor(QMetaType::QString,
            new QItemEditorCreator<HostEditor>("text"));
        original->setItemEditorFactory(editorFactory);
        QPointer<QAbstractItemDelegate> originalGuard(original);
        int originalCommits = 0;
        int originalCloses = 0;
        QObject::connect(original, &QAbstractItemDelegate::commitData,
            &stockView, [&](QWidget*) { ++originalCommits; });
        QObject::connect(original, &QAbstractItemDelegate::closeEditor,
            &stockView, [&](QWidget*, QAbstractItemDelegate::EndEditHint) { ++originalCloses; });
        applyWidget(&stockView);
        auto* display = dynamic_cast<ItemViewPaintDelegate*>(stockView.itemDelegate());
        check(display && originalGuard && original->itemEditorFactory() == editorFactory,
              "stock item delegate retains host editor factory and original instance");
        if (display) {
            int wrapperCommits = 0;
            int wrapperCloses = 0;
            QObject::connect(display, &QAbstractItemDelegate::commitData,
                &stockView, [&](QWidget*) { ++wrapperCommits; });
            QObject::connect(display, &QAbstractItemDelegate::closeEditor,
                &stockView, [&](QWidget*, QAbstractItemDelegate::EndEditHint) { ++wrapperCloses; });
            QStyleOptionViewItem itemOption;
            itemOption.initFrom(&stockView);
            itemOption.widget = &stockView;
            const QModelIndex index = stockModel.index(0, 0);
            check(display->sizeHint(itemOption, index).width() >
                  original->sizeHint(itemOption, index).width() &&
                  index.data().toString() == source,
                  "item-view measurement uses translated DisplayRole only");
            stockView.show();
            stockView.edit(index);
            auto* editor = stockView.findChild<HostEditor*>();
            check(editor && editor->text() == source,
                  "stock item editing uses configured host editor and source text");
            if (editor) {
                editor->setText(QStringLiteral("Edited source value"));
                QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
                QApplication::sendEvent(editor, &enter);
                QCoreApplication::processEvents();
                check(originalCommits == nativeCommits &&
                      wrapperCommits == nativeCommits &&
                      originalCloses == nativeCloses && wrapperCloses == nativeCloses &&
                      index.data(Qt::EditRole).toString() == QStringLiteral("Edited source value"),
                      "stock editor Return matches native commit and close behavior");
            }
        }
        stockView.hide();
    }
    QComboBox combo;
    combo.addItems({en, QStringLiteral("Parameters")});
    applyWidget(&combo);
    check(combo.itemText(0) == en && combo.currentText() == en, "source model preservation");
    {
        QMainWindow ordinary;
        ordinary.show();
        ordinary.menuBar()->addMenu(QStringLiteral("&File"));
        ordinary.menuBar()->addMenu(QStringLiteral("&Help"));
        ordinary.menuBar()->show();
        installAuthorLink();
        check(g_authorLinkBar == ordinary.menuBar() && g_langAction && g_authorAction, "standard menu actions");
    }
    for (const auto type : {QEvent::ActionAdded, QEvent::ActionRemoved}) {
        QMainWindow doomedWindow;
        doomedWindow.setObjectName(QStringLiteral("NukeMainWindow"));
        QPointer<QMenuBar> doomedBar = doomedWindow.menuBar();
        doomedBar->addMenu(QStringLiteral("Help"));
        doomedWindow.show();
        if (type == QEvent::ActionRemoved) {
            installAuthorLink();
            doomedBar->removeAction(g_authorAction);
        }
        DeleteOnEvent destroyBar(type, QStringLiteral("nuke_lang"));
        doomedBar->installEventFilter(&destroyBar);
        installAuthorLink();
        check(!doomedBar, "menu installation tolerates host deletion during action callbacks");
    }
    QMainWindow window;
    window.setObjectName(QStringLiteral("NukeMainWindow"));
    window.setWindowTitle(QStringLiteral("Nuke test main window"));
    QWidget menuHost(&window);
    menuHost.setObjectName(QStringLiteral("MainWindowMenuWgt"));
    QMenuBar bar(&menuHost);
    bar.setObjectName(QStringLiteral("ActionMgr"));
    bar.addMenu(QStringLiteral("&File"));
    const auto* help = bar.addMenu(QStringLiteral("&Help"))->menuAction();
    window.show();
    menuHost.show();
    bar.show();
    installAuthorLink();
    check(g_authorLinkBar == &bar && g_langAction && g_authorAction, "nested Nuke main menu detected");
    installAuthorLink();
    check(bar.actions().size() == 4 && bar.actions()[1] == help &&
          bar.actions()[2] == g_langAction && bar.actions()[3] == g_authorAction, "actions follow Help once");
    {
        // Studio appends its full native menu after the first visible Help
        // action. The queued lifecycle observer must move our pair to the end.
        TranslatorFilter filter;
        app.installEventFilter(&filter);
        QMenu* project = bar.addMenu(QStringLiteral("&Project"));
        QMenu* timeline = bar.addMenu(QStringLiteral("&Timeline"));
        check(bar.actions()[2] == g_langAction && bar.actions().last() == timeline->menuAction(),
              "Studio late native actions reproduce early custom-menu placement");
        QCoreApplication::processEvents();
        const auto studioActions = bar.actions();
        check(studioActions.size() == 6 && studioActions[2] == project->menuAction() &&
              studioActions[3] == timeline->menuAction() &&
              studioActions[4] == g_langAction && studioActions[5] == g_authorAction,
              "late Studio native menus precede the custom action pair exactly once");
        const QRect lastNative = bar.actionGeometry(timeline->menuAction());
        const QRect language = bar.actionGeometry(g_langAction);
        const QRect author = bar.actionGeometry(g_authorAction);
        check(language.left() >= lastNative.right() && language.left() - lastNative.right() < 20 &&
              author.left() >= language.right(), "Studio menu actions have no extra insertion gap");
        // Help can disappear during a workspace rebuild. Keep the already
        // installed actions alive until the native Help menu is restored.
        bar.removeAction(const_cast<QAction*>(help));
        QCoreApplication::processEvents();
        check(bar.actions().size() == 5 && bar.actions()[3] == g_langAction &&
              bar.actions()[4] == g_authorAction,
              "removing Help does not drop or duplicate custom actions");
        bar.addAction(const_cast<QAction*>(help));
        QCoreApplication::processEvents();
        check(bar.actions().size() == 6 && bar.actions()[3] == help &&
              bar.actions()[4] == g_langAction && bar.actions()[5] == g_authorAction,
              "restored Help rejoins before the custom action pair");
        app.removeEventFilter(&filter);
        delete project;
        delete timeline;
        installAuthorLink();
        check(bar.actions().size() == 4 && bar.actions()[2] == g_langAction &&
              bar.actions()[3] == g_authorAction, "Studio menu rebuild leaves no duplicate links");
    }
    auto* oldLanguageAction = g_langAction.data();
    bar.removeAction(g_langAction);
    bar.removeAction(g_authorAction);
    installAuthorLink();
    check(bar.actions().size() == 4 && g_langAction == oldLanguageAction &&
          bar.actions()[2] == g_langAction && bar.actions()[3] == g_authorAction,
          "menu rebuild restores surviving actions");
    delete g_langAction.data();
    installAuthorLink();
    int mouseFilters = 0;
    for (QObject* child : bar.children())
        if (dynamic_cast<LangMouseFilter*>(child)) ++mouseFilters;
    check(bar.actions().size() == 4 && bar.actions()[2] == g_langAction && mouseFilters == 1,
          "deleted action recreated without duplicate filter");
    for (int width : {900, 1800}) {
        bar.resize(width, 28);
        const QRect hr = bar.actionGeometry(const_cast<QAction*>(help));
        const QRect lr = bar.actionGeometry(g_langAction);
        const QRect ar = bar.actionGeometry(g_authorAction);
        check(lr.left() >= hr.right() && lr.left() - hr.right() < 20 &&
              ar.left() >= lr.right() && ar.right() < width / 2,
              "links stay after Help on resize");
    }
    {
        const auto originalLanguage = g_langAction;
        const auto originalAuthor = g_authorAction;
        QMainWindow otherWindow;
        otherWindow.setObjectName(QStringLiteral("NukeMainWindow"));
        auto* otherBar = otherWindow.menuBar();
        otherBar->addMenu(QStringLiteral("Help"));
        otherWindow.show();
        for (int i = 0; i < 3; ++i) {
            bar.hide();
            otherBar->show();
            installAuthorLink();
            check(g_authorLinkBar == otherBar && otherBar->actions().size() == 3,
                  "new main menu reuses its own link actions");
            otherBar->hide();
            bar.show();
            installAuthorLink();
        }
        int originalFilters = 0, otherFilters = 0;
        for (QObject* child : bar.children())
            if (dynamic_cast<LangMouseFilter*>(child)) ++originalFilters;
        for (QObject* child : otherBar->children())
            if (dynamic_cast<LangMouseFilter*>(child)) ++otherFilters;
        check(g_langAction == originalLanguage && g_authorAction == originalAuthor &&
              bar.actions().size() == 4 && originalFilters == 1 && otherFilters == 1,
              "switching menu hosts preserves one action pair and one filter per bar");
    }
    g_langAction->trigger(); check(!g_enabled, "rebuilt menu action toggles once"); g_langAction->trigger();
    ChineseProxyStyle nativeStyle(QStringLiteral("Fusion"));
    auto paintMenu = [&](const QString& label, bool selected) {
        QImage image(200, 28, QImage::Format_ARGB32_Premultiplied);
        image.fill(QColor(30, 30, 30));
        QPainter painter(&image);
        QStyleOptionMenuItem option;
        option.rect = image.rect();
        option.state = QStyle::State_Enabled | (selected ? QStyle::State_Selected : QStyle::State_None);
        option.text = label;
        option.palette = app.palette();
        nativeStyle.drawControl(QStyle::CE_MenuBarItem, &option, &painter);
        return image;
    };
    for (bool selected : {false, true}) {
        const auto original = paintMenu(QStringLiteral("Help"), selected);
        const auto language = paintMenu(QStringLiteral("中/英"), selected);
        const auto author = paintMenu(QStringLiteral("Bilibili 神说要凑数汉化"), selected);
        bool sameEdges = true;
        for (int y = 0; y < 28; ++y)
            for (int x : {0, 1, 198, 199})
                sameEdges &= original.pixel(x, y) == language.pixel(x, y) &&
                             original.pixel(x, y) == author.pixel(x, y);
        check(sameEdges, selected ? "native hover background preserved" : "native idle background preserved");
    }
    {
        LinkPaintMenuBar hoverBar;
        hoverBar.resize(600, 28);
        QPalette palette = hoverBar.palette();
        palette.setColor(QPalette::Window, QColor(50, 50, 50));
        palette.setColor(QPalette::WindowText, QColor(200, 200, 200));
        palette.setColor(QPalette::Shadow, QColor(33, 33, 33));
        hoverBar.setPalette(palette);
        auto* native = hoverBar.addMenu(QStringLiteral("帮助"))->menuAction();
        bar.removeAction(g_langAction);
        bar.removeAction(g_authorAction);
        hoverBar.addAction(g_langAction);
        hoverBar.addAction(g_authorAction);
        LangMouseFilter hoverFilter(&hoverBar);
        hoverBar.installEventFilter(&hoverFilter);
        hoverBar.setMouseTracking(true);
        auto move = [&](QAction* action) {
            const QPointF point(hoverBar.actionGeometry(action).center());
            QMouseEvent event(QEvent::MouseMove, point, point, Qt::NoButton,
                              Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(&hoverBar, &event);
        };
        auto render = [&](bool reference) {
            hoverBar.reference = reference;
            QImage image(hoverBar.size(), QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            hoverBar.render(&image);
            return image;
        };
        const QImage idle = render(false);
        const bool enabled = g_enabled;
        int triggers = 0;
        QObject::connect(g_langAction, &QAction::triggered, &hoverBar, [&] { ++triggers; });
        QObject::connect(g_authorAction, &QAction::triggered, &hoverBar, [&] { ++triggers; });
        for (QAction* action : {g_langAction.data(), g_authorAction.data()}) {
            move(action);
            check(g_menuLinkHover.bar == &hoverBar && g_menuLinkHover.action == action &&
                  hoverBar.cursor().shape() == Qt::PointingHandCursor,
                  "each link enters hover with pointing cursor");
            const QImage actual = render(false);
            check(actual != idle, "hover background visible");
            check(actual == render(true), "hover preserves native shadow before one foreground pass");
            check(actual == render(false), "hover highlight stable across repaints");
            hoverBar.localCoordinates = true;
            check(render(false) == actual && render(false) == render(true),
                  "hover respects host local coordinates without shifting the background");
            hoverBar.localCoordinates = false;
            bool confined = true;
            const QRect item = hoverBar.actionGeometry(action);
            for (int y = 0; y < idle.height(); ++y)
                for (int x = 0; x < idle.width(); ++x)
                    if (!item.contains(x, y)) confined &= actual.pixel(x, y) == idle.pixel(x, y);
            check(confined, "hover background confined to selected link geometry");
            for (int i = 0; i < 100; ++i) move(action);
        }
        check(triggers == 0 && g_enabled == enabled, "hover never triggers actions or language changes");
        check(g_langAction->toolTip().contains(QStringLiteral("右键")) &&
              g_authorAction->toolTip().contains(QStringLiteral("Bilibili")),
              "both menu links have descriptive tooltips");
        move(native);
        check(!g_menuLinkHover.action && render(false) == idle,
              "moving to host menu clears only our highlight");
        g_langAction->setEnabled(false);
        move(g_langAction);
        check(!g_menuLinkHover.action, "disabled link has no custom hover");
        g_langAction->setEnabled(true);
        move(g_langAction);
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(&hoverBar, &leave);
        check(!g_menuLinkHover.action && hoverBar.cursor().shape() != Qt::PointingHandCursor &&
              render(false) == idle, "leaving menu clears highlight and cursor");
        move(g_authorAction);
        hoverBar.removeAction(g_authorAction);
        check(!g_menuLinkHover.action, "removing hovered action clears tracked state");
        hoverBar.addAction(g_authorAction);
        move(g_langAction);
        QEvent hide(QEvent::Hide);
        QApplication::sendEvent(&hoverBar, &hide);
        check(!g_menuLinkHover.action, "hidden menu cannot retain hover highlight");
        for (bool clearing : {false, true}) {
            QPointer<QMenuBar> doomedBar = new QMenuBar;
            doomedBar->resize(600, 28);
            doomedBar->addAction(g_langAction);
            LangMouseFilter standaloneFilter(nullptr);
            const QPointF point(doomedBar->actionGeometry(g_langAction).center());
            QMouseEvent movement(QEvent::MouseMove, point, point, Qt::NoButton,
                                 Qt::NoButton, Qt::NoModifier);
            if (clearing) standaloneFilter.eventFilter(doomedBar, &movement);
            DeleteOnEvent destroyCursor(QEvent::CursorChange);
            doomedBar->installEventFilter(&destroyCursor);
            QEvent exit(QEvent::Leave);
            const bool consumed = clearing ? standaloneFilter.eventFilter(doomedBar, &exit) :
                                            standaloneFilter.eventFilter(doomedBar, &movement);
            check(consumed && !doomedBar,
                  "hover cursor callbacks can delete menu without continuing event delivery");
        }
        hoverBar.removeAction(g_langAction);
        hoverBar.removeAction(g_authorAction);
        bar.addAction(g_langAction);
        bar.addAction(g_authorAction);
    }
    TranslatorFilter filter;
    {
        QDialog sourceDialog;
        sourceDialog.setWindowTitle(QStringLiteral("Preferences"));
        QLabel sourceLabel(html);
        for (const auto type : {QEvent::Show, QEvent::Polish, QEvent::Paint}) {
            QEvent lifecycle(type);
            filter.eventFilter(&sourceDialog, &lifecycle);
            filter.eventFilter(&sourceLabel, &lifecycle);
        }
        check(sourceDialog.windowTitle() == QStringLiteral("Preferences") && sourceLabel.text() == html,
              "lifecycle events preserve host source properties");
    }
    QKeyEvent key(QEvent::ShortcutOverride, Qt::Key_F12, Qt::NoModifier);
    check(filter.eventFilter(&window, &key) && key.isAccepted(), "shortcut priority");
    bool allFunctionKeys = true;
    for (int code = Qt::Key_F1; code <= Qt::Key_F24; ++code) {
        g_toggleKey = code;
        QKeyEvent reserved(QEvent::ShortcutOverride, code, Qt::NoModifier);
        allFunctionKeys &= filter.eventFilter(&window, &reserved) && reserved.isAccepted();
    }
    g_toggleKey = ChineseHotkeyConfig::defaultKey;
    check(allFunctionKeys, "all F1-F24 shortcut priorities");
    QTemporaryDir settings;
    const QString settingsPath = settings.filePath(QStringLiteral("hotkeys.json"));
    check(settings.isValid() && ChineseHotkeyConfig::save(settingsPath, Qt::Key_F7) &&
          ChineseHotkeyConfig::load(settingsPath) == Qt::Key_F7, "shortcut atomic save and reload");
    {
        QFile broken(settingsPath);
        if (broken.open(QIODevice::WriteOnly)) broken.write("{broken}");
    }
    check(ChineseHotkeyConfig::load(settingsPath) == ChineseHotkeyConfig::defaultKey,
          "invalid shortcut config falls back safely");
    {
        bool settingsOpen = false;
        int settingsKey = Qt::Key_F12;
        ToggleHotkeyDialog dialog(nullptr, settingsKey, settingsOpen, QString());
        auto* title = dialog.findChild<QLabel*>(QStringLiteral("hotkeyTitle"));
        dialog.move(200, 200);
        auto drag = [&](QEvent::Type type, const QPointF& global, Qt::MouseButtons buttons) {
            QMouseEvent event(type, QPointF(5, 5), global,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton,
                              buttons, Qt::NoModifier);
            QApplication::sendEvent(title, &event);
        };
        const QPoint initial = dialog.pos();
        drag(QEvent::MouseButtonPress, QPointF(210, 210), Qt::LeftButton);
        drag(QEvent::MouseMove, QPointF(280, 280), Qt::NoButton);
        check(dialog.pos() == initial, "missed mouse release cannot keep dragging hotkey dialog");
        drag(QEvent::MouseButtonPress, QPointF(210, 210), Qt::LeftButton);
        QEvent deactivate(QEvent::WindowDeactivate);
        QApplication::sendEvent(&dialog, &deactivate);
        drag(QEvent::MouseMove, QPointF(280, 280), Qt::LeftButton);
        check(dialog.pos() == initial, "deactivated hotkey dialog cancels active drag");
    }
    QQuickWidget quick;
    auto* root = new QQuickItem;
    root->setSize(QSizeF(400, 200));
    quick.setContent(QUrl(), nullptr, root);
    QQmlComponent component(quick.engine());
    component.setData("import QtQuick 2.15\nText { property string hostLabel: \"Node Graph\"; text: hostLabel }", QUrl());
    QPointer<QQuickItem> boundText = qobject_cast<QQuickItem*>(component.create());
    if (!boundText) std::cerr << component.errorString().toStdString() << '\n';
    check(bool(boundText), "real QML text binding created");
    if (boundText) {
        boundText->setParent(root);
        boundText->setParentItem(root);
        check(boundText->property("text").toString() == en && !boundText->property("nuke_text_source").isValid(),
              "QML text and binding source remain untouched");
        boundText->setProperty("hostLabel", QStringLiteral("Parameters"));
        check(boundText->property("text").toString() == QStringLiteral("Parameters"),
              "host QML binding remains authoritative");
    }
    LateHostTranslator hostTranslator;
    app.installTranslator(&hostTranslator);
    check(QCoreApplication::translate("Review", "Panel") == QStringLiteral("Host panel"),
          "host translator active before language toggle");
    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < 20; ++i) toggleTranslation();
    const auto elapsed = timer.elapsed();
    check(g_enabled && translated(en) == zh, "bidirectional toggle");
    check(preferences.windowTitle() == QStringLiteral("User supplied title") &&
          rich.text() == QStringLiteral("<b>New user value</b>") &&
          combo.itemText(0) == en && combo.currentText() == en,
          "toggle preserves host widget properties and model data");
    check(QCoreApplication::translate("Review", "Panel") == QStringLiteral("Host panel") &&
          (!boundText || boundText->property("text").toString() == QStringLiteral("Parameters")),
          "toggle preserves host tr result and QML binding");
    app.removeTranslator(&hostTranslator);
    std::cout << "Qt=" << qVersion() << " toggle_20_ms=" << elapsed << '\n';
    timer.restart();
    for (int i = 0; i < 200000; ++i) translated(en);
    std::cout << "cached_lookup_200000_ms=" << timer.elapsed() << '\n';
    patchLoadedModuleImports(true);
    const size_t initialModuleScans = g_moduleImportScanCount;
    timer.restart();
    for (int i = 0; i < 20; ++i) patchLoadedModuleImports();
    std::cout << "module_refresh_20_ms=" << timer.elapsed() << '\n';
    check(g_moduleImportScanCount == initialModuleScans,
          "unchanged module batches skip previously scanned import tables");
    patchLoadedModuleImports(true);
    check(g_moduleImportScanCount > initialModuleScans,
          "forced module recheck rescans imports for same-base reload safety");
    runFontMetricsIatChecks(app, check);
    g_guiThreadId.store(0);
    return failures ? 1 : 0;
}
