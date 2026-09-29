// ============================================================================
//  Nuke Chinese Localizer - Translation Engine (Hook DLL)
// ============================================================================
//  Architecture mirrors the Substance 3D Painter/Designer localizer, adapted
//  using a dedicated launcher and display hooks for the installed Qt 6 runtime:
//
//  Dictionaries  sp-translation-v1 JSON in <plug-in>/translations/*_zh.json,
//                loaded sorted & merged (later files win).
//  Lookup        Exact, reviewed parameter templates, equivalent names,
//                then bounded fuzzy matching; ambiguous matches are rejected.
//  DisplayLayer  QProxyStyle (drawItemText / itemTextRect) for every style-drawn
//                control (buttons, checkboxes, menus, group-box titles, tab
//                bars, combo buttons, headers). Uses only Qt's public virtual
//                API -- no mangled symbols, no hand-written x64 sret ABI -- so
//                it follows the Qt 6 public style API.
//  ItemViewLayer Read-only DisplayRole proxy for stock list/tree/table
//                delegates; their original editor behavior remains active.
//  PaintLayer    QPainter::drawText IAT hook for QWidget text and reviewed
//                visible Viewer warning overlays only.
//                All 8 overloads return void, so the hook is ABI-safe; it never
//                double-translates because lookup requires English source labels.
//  MeasureLayer  Unified QFontMetrics/F hooks measure translated text in UI
//                modules, so native layout and painting use the same strings.
//                Original metrics remain available for graph anchor offsets.
//  Qt catalog    The official, context-scoped Qt Chinese QTranslator supplements
//                display hooks for stock Qt dialogs and controls. Nuke's own
//                action text and internal lookup identifiers stay host-owned.
//  Data model    Node/knob values, models and QML bindings retain their source values.
//                Host QAction and property-tab captions retain their source
//                text; only paint and widget layout are localized.
//                Reviewed top-level window captions use a native display-only
//                adapter; QWidget/QWindow title properties remain host-owned.
//                Qt Quick scene-graph text remains English.
//  Controls      F12 enable/disable by default; Shift+` captures untranslated text.
//
//  Delivery      launcher.cpp waits for the host GUI, then loads this DLL.
//                Original program/resource files stay intact.
// ============================================================================

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "hook_lifecycle.h"
#include "version.h"
#include "qt_compatibility.h"
#include "translation_matching.h"
#include "translation_templates.h"
#include "node_names.h"
#include "node_captions.h"
#include "hotkey_settings.h"
#include <shlobj.h>
#include <tlhelp32.h>
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <algorithm>
#include <cstring>
#include <cwchar>
#include <utility>
#include <functional>
#include <atomic>
#include <cmath>
#include <typeinfo>

#include <QtCore/QCoreApplication>
#include <QtCore/QCache>
#include <QtCore/QHash>
#include <QtCore/QVector>
#include <QtCore/QMetaObject>
#include <QtCore/QString>
#include <QtCore/QVariant>
#include <QtCore/QLocale>
#include <QtCore/QTimer>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QSaveFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonParseError>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QScopedValueRollback>
#include <QtCore/QTranslator>
#include <QtCore/QModelIndex>
#include <QtCore/QAbstractItemModel>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QtGui/QAction>
#else
#include <QtWidgets/QAction>
#endif
#include <QtGui/QPainter>
#include <QtGui/QOpenGLContext>
#include <QtGui/QColor>
#include <QtGui/QFontMetrics>
#include "viewer_warning_layout.h"
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include "viewer_warning_gl.h"
#endif
#include <QtGui/QTextDocument>
#include <QtGui/QTextOption>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QHelpEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QStyledItemDelegate>
#include <QtWidgets/QProxyStyle>
#include <QtWidgets/QStyleFactory>
#include <QtWidgets/QStyleOption>
#include <QtWidgets/QLabel>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QRadioButton>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMenuBar>
#include <QtWidgets/QMainWindow>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QTabBar>
#include <QtWidgets/QToolButton>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QGroupBox>
#include <QtWidgets/QLayout>
#include <QtCore/QIdentityProxyModel>
#include <QtWidgets/QItemDelegate>
#include <QtWidgets/QToolBar>
#include <QtWidgets/QToolTip>
#include <QtGui/QDesktopServices>
#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>
#include <QtCore/QUrl>
#include <QtQuick/QQuickWindow>
#include <QtQuick/QQuickItem>
#include <QtQuickWidgets/QQuickWidget>

#include "font_metrics_hooks.h"

// ---------------------------------------------------------------------------
// Version / identity
// ---------------------------------------------------------------------------
extern "C" __declspec(dllexport) int __cdecl nuke_localizer_api_version() { return 1; }
extern "C" __declspec(dllexport) const char* __cdecl nuke_localizer_version() {
    return NUKE_CHINESE_VERSION;
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
static const wchar_t* kGuiModule = L"Qt6Gui.dll";
static const wchar_t* kCoreModule = L"Qt6Core.dll";
static const wchar_t* kWidgetsModule = L"Qt6Widgets.dll";
static constexpr const char* kGuiImportModule = "Qt6Gui.dll";
#else
static const wchar_t* kGuiModule = L"Qt5Gui.dll";
static const wchar_t* kCoreModule = L"Qt5Core.dll";
static const wchar_t* kWidgetsModule = L"Qt5Widgets.dll";
static constexpr const char* kGuiImportModule = "Qt5Gui.dll";
#endif
static const wchar_t* kHookDllPrefix = L"NukeChineseHook";

// ---------------------------------------------------------------------------
// Global state
// ---------------------------------------------------------------------------
static std::atomic<bool> g_enabled{true};
static QPointer<QTranslator> g_officialQtTranslator;
static bool g_officialQtTranslatorInstalled = false;
static int       g_toggleKey        = Qt::Key_F12;    // 中/英 toggle hotkey (default F12)
static bool      g_hotkeyDlgOpen    = false;         // while the rebind dialog is up
static QString   g_plugInDir;
static HMODULE   g_selfModule       = nullptr;
static bool      g_hooksInstalled   = false;
static std::unordered_map<void*, void*> g_fontMetricReplacements;
// Checking QThread::currentThread() can adopt an otherwise native host worker.
// Reject non-GUI hook calls before touching Qt thread state or widget objects.
static std::atomic<DWORD> g_guiThreadId{0};
static bool onGuiThread() {
    return GetCurrentThreadId() == g_guiThreadId.load(std::memory_order_relaxed);
}

static std::unordered_map<std::string, std::string> g_translations;       // global
static NukeMatching::Catalog g_matching;
static NukeTemplates::Catalog g_templates;
static QHash<QString, QString> g_nodeDisplayNames;
static QHash<QString, QString> g_nodeCaptionOperations;
static QHash<QString, QString> g_nodeCaptionStates;
static QSet<QString> g_cachedNoteSizeSources;
static QSet<QString> g_viewerOverlaySources;
static QSet<QString> g_viewerOverlayTranslations;
// Lower-cased dictionary keys sorted for O(log N) elided-text lookups.
static std::vector<std::pair<std::string, std::string>> g_sortedKeys;     // lowercased -> original
// Cache complete results, including misses, in Qt's native string format.
// Cost includes UTF-16 payload plus an allowance for entry metadata. QCache
// evicts least recently used entries; dynamic scene text cannot grow it forever.
static constexpr int kLookupCacheCost = 1024 * 1024;
static constexpr int kElidedCacheCost = 256 * 1024;
static constexpr int kCacheEntryOverhead = 128;
static constexpr int kMaxCachedTextLength = 1024;
static std::atomic<unsigned> g_dictionaryGeneration{0};
struct TranslationCache {
    unsigned generation = 0;
    QCache<QString, QString> lookup{kLookupCacheCost};
    QCache<QString, QString> elided{kElidedCacheCost};
};
static TranslationCache& translationCache() {
    static thread_local TranslationCache cache;
    const unsigned generation = g_dictionaryGeneration.load(std::memory_order_acquire);
    if (cache.generation != generation) {
        cache.lookup.clear();
        cache.elided.clear();
        cache.generation = generation;
    }
    return cache;
}
static void cacheResult(QCache<QString, QString>& cache,
                        const QString& source, const QString& result) {
    if (source.size() > kMaxCachedTextLength || result.size() > kMaxCachedTextLength) return;
    // Own compact strings: a small QString may share a much larger allocation
    // after chopping/slicing, or may reference caller-owned fromRawData memory.
    QString key(source.constData(), source.size());
    auto* value = new QString(result.constData(), result.size());
    cache.insert(key, value, (source.size() + result.size()) * 2 + kCacheEntryOverhead);
}

static bool containsCjk(const QString& text);
static void installAuthorLink();
static void registerDagPaintDevice(QWidget* widget);
using WidgetSnapshot = std::vector<QPointer<QWidget>>;
static void repaintAll(const WidgetSnapshot& widgets);
static void refreshLayouts(const WidgetSnapshot& widgets, bool visibleOnly = false);
static void patchLoadedModuleImports(bool forceFullScan = false);

static void queueModuleHookRefresh() {
    static bool queued = false;
    if (queued || QCoreApplication::closingDown()) return;
    queued = true;
    // Plugin DLLs may load after startup. A short, event-triggered batch avoids
    // scanning the process once for every control in a newly opened panel.
    QTimer::singleShot(100, QApplication::instance(), [] {
        queued = false;
        patchLoadedModuleImports();
    });
}

// Host callbacks may close other controls while we send language/layout events.
// Hold weak references before the first callback instead of keeping raw lists.
template <typename T>
static std::vector<QPointer<T>> guardedObjects(const QList<T*>& objects) {
    std::vector<QPointer<T>> result;
    result.reserve(static_cast<size_t>(objects.size()));
    for (T* object : objects) result.emplace_back(object);
    return result;
}
static void captureUntranslated();
static void trackWidthLifetime(QWidget* widget);

// Nuke's node graph paints through a GLWindow QPaintDevice rather than a
// QWidget. Resolve the host's public export at runtime and admit only the
// paint device owned by an actual DAG_Window. Other GL windows include the
// Viewer and render paths, and must keep their source text and pixels.
using HostDagPaintDevice = QPaintDevice* (__fastcall*)(const void*);
static HostDagPaintDevice g_hostDagPaintDevice = nullptr;
static QHash<const QPaintDevice*, QPointer<QWidget>> g_dagPaintDevices;
static QHash<QWidget*, const QPaintDevice*> g_widgetDagDevices;

static HostDagPaintDevice hostDagPaintDevice() {
    if (g_hostDagPaintDevice) return g_hostDagPaintDevice;
    HMODULE ui = GetModuleHandleW(L"UI.dll");
    if (ui) g_hostDagPaintDevice = reinterpret_cast<HostDagPaintDevice>(
        GetProcAddress(ui, "?paintDevice@GLWidget@UI@Foundry@@QEBAPEAVQPaintDevice@@XZ"));
    return g_hostDagPaintDevice;
}

static void registerDagPaintDevice(QWidget* widget) {
    if (!onGuiThread() || !widget || !widget->inherits("DAG_Window")) return;
    HostDagPaintDevice lookup = hostDagPaintDevice();
    if (!lookup) return;  // An older host may not export this ABI.
    QPaintDevice* device = lookup(widget);
    if (!device || !dynamic_cast<QWindow*>(device)) return;
    const QPaintDevice* previous = g_widgetDagDevices.value(widget, nullptr);
    if (previous == device) return;
    if (previous) g_dagPaintDevices.remove(previous);
    else QObject::connect(widget, &QObject::destroyed, QApplication::instance(),
        [widget] {
            const QPaintDevice* owned = g_widgetDagDevices.take(widget);
            if (owned) g_dagPaintDevices.remove(owned);
        });
    g_widgetDagDevices.insert(widget, device);
    g_dagPaintDevices.insert(device, QPointer<QWidget>(widget));
}

static bool isDagPainter(const QPainter* painter) {
    if (!onGuiThread() || !painter || !painter->isActive()) return false;
    const QPaintDevice* device = painter->device();
    const auto found = g_dagPaintDevices.constFind(device);
    if (found == g_dagPaintDevices.cend() || !*found || !(*found)->isVisible()) return false;
    const QWindow* window = dynamic_cast<const QWindow*>(device);
    const QOpenGLContext* context = QOpenGLContext::currentContext();
    return window && context && context->surface() == window &&
        hostDagPaintDevice() && hostDagPaintDevice()(*found) == device;
}

// ---------------------------------------------------------------------------
// Paths / logging
// ---------------------------------------------------------------------------
static std::wstring SelfDirW() {
    std::vector<wchar_t> buf(1024);
    while (buf.size() <= 32768) {
        DWORD n = GetModuleFileNameW(g_selfModule, buf.data(),
                                     static_cast<DWORD>(buf.size()));
        if (!n) return L"";
        if (n < buf.size() - 1) {
            std::wstring path(buf.data(), n);
            size_t slash = path.find_last_of(L"\\/");
            return slash == std::wstring::npos ? L"" : path.substr(0, slash);
        }
        buf.resize(buf.size() * 2);
    }
    return L"";
}

static void clearViewerWarningMasks();
static void loadDictionaries() {
    clearViewerWarningMasks();
    g_translations.clear();
    g_matching.clear();
    g_templates.clear();
    g_nodeDisplayNames.clear();
    g_nodeCaptionOperations.clear();
    g_nodeCaptionStates.clear();
    g_cachedNoteSizeSources.clear();
    g_viewerOverlaySources.clear();
    g_viewerOverlayTranslations.clear();
    g_sortedKeys.clear();
    // Loading is a startup/idle operation, never concurrent with lookups.
    // Invalidate every thread's cache lazily, including when the folder is gone.
    g_dictionaryGeneration.fetch_add(1, std::memory_order_release);
    QDir dir(g_plugInDir + "/translations");
    if (!dir.exists()) return;
    QStringList files = dir.entryList({"*_zh.json"}, QDir::Files, QDir::Name);
    for (const QString& name : files) {
        QFile file(dir.filePath(name));
        if (!file.open(QIODevice::ReadOnly)) continue;
        if (file.size() > 32 * 1024 * 1024) continue;
        QJsonParseError error{};
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
        if (error.error != QJsonParseError::NoError || !document.isObject()) continue;
        const QJsonObject map = document.object()
                                    .value(QLatin1String("translations"))
                                    .toObject();
        const QJsonObject numbered = document.object()
            .value(QLatin1String("numbered_templates")).toObject();
        for (auto it = numbered.constBegin(); it != numbered.constEnd(); ++it) {
            if (it.value().isString())
                g_templates.addNumbered(it.key(), it.value().toString());
        }
        for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
            if (!it.value().isString()) continue;
            const QString value = it.value().toString();
            if (it.key().trimmed().isEmpty() || value.trimmed().isEmpty() ||
                it.key().contains(QChar(0)) || value.contains(QChar(0))) continue;
            if (it.key().size() > 5000 || value.size() > 10000) continue;
            const std::string key = it.key().toUtf8().toStdString();
            if (g_translations.size() >= 100000 &&
                g_translations.find(key) == g_translations.end()) continue;
            g_translations[key] = value.toUtf8().toStdString();
        }
        const QJsonArray cachedNotes = document.object()
            .value(QLatin1String("cached_note_size_sources")).toArray();
        for (const QJsonValue& entry : cachedNotes) {
            if (entry.isString() && map.contains(entry.toString()))
                g_cachedNoteSizeSources.insert(entry.toString());
        }
        const QJsonArray viewerMessages = document.object()
            .value(QLatin1String("viewer_overlay_sources")).toArray();
        for (const QJsonValue& entry : viewerMessages) {
            if (entry.isString() && map.contains(entry.toString()))
                g_viewerOverlaySources.insert(entry.toString());
        }
    }
    // Equivalent names and typo candidates use Houdini's guarded catalog.
    // Build once after merging all dictionaries so overrides remain exact.
    for (const auto& kv : g_translations) {
        g_matching.add(QString::fromUtf8(kv.first.c_str()),
                       QString::fromUtf8(kv.second.c_str()));
        g_templates.add(QString::fromUtf8(kv.first.c_str()),
                        QString::fromUtf8(kv.second.c_str()));
    }
    g_matching.finalize();
    // Native instance names append a number to a verified default base. Build
    // their exact display aliases once, after custom dictionary overrides.
    for (const auto& entry : NukeNodeNames::entries) {
        const auto exact = g_translations.find(entry.base);
        if (exact != g_translations.end()) {
            g_nodeDisplayNames.insert(QString::fromUtf8(entry.base),
                QString::fromUtf8(exact->second.c_str()));
        } else if (const auto found = g_translations.find(entry.label);
                   found != g_translations.end()) {
            g_nodeDisplayNames.insert(QString::fromUtf8(entry.base),
                QString::fromUtf8(found->second.c_str()) + QString::fromUtf8(entry.version));
        }
    }
    for (const char* source : NukeNodeCaptions::operations) {
        const auto found = g_translations.find(source);
        if (found != g_translations.end())
            g_nodeCaptionOperations.insert(QString::fromUtf8(source),
                QString::fromUtf8(found->second.c_str()));
    }
    for (const char* source : NukeNodeCaptions::states) {
        const auto found = g_translations.find(source);
        if (found != g_translations.end())
            g_nodeCaptionStates.insert(QString::fromUtf8(source),
                QString::fromUtf8(found->second.c_str()));
    }
    for (const QString& source : g_viewerOverlaySources) {
        const auto found = g_translations.find(source.toUtf8().toStdString());
        if (found != g_translations.end())
            g_viewerOverlayTranslations.insert(QString::fromUtf8(found->second.c_str()));
    }
    // Build the sorted, lower-cased key table for O(log N) elided-text lookups.
    g_sortedKeys.reserve(g_translations.size());
    for (const auto& kv : g_translations) {
        std::string low = QString::fromUtf8(kv.first.c_str()).toCaseFolded().toUtf8().toStdString();
        g_sortedKeys.emplace_back(std::move(low), kv.first);
    }
    std::sort(g_sortedKeys.begin(), g_sortedKeys.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
}

// Qt's own context-scoped catalog covers stock dialogs that never enter our
// paint hooks. It is deliberately separate from the flat Nuke UI dictionary:
// using the flat catalog as a QTranslator would also change strings that host
// code passes to menu()/knob() as lookup identifiers.
static bool loadOfficialQtTranslator(QApplication* app) {
    if (!app) return false;
    if (g_officialQtTranslator) return true;
    auto* translator = new QTranslator(app);
    if (!translator->load(g_plugInDir + QStringLiteral("/translations/qt_official_zh_CN.qm"))) {
        delete translator;
        return false;
    }
    g_officialQtTranslator = translator;
    return true;
}

static void syncOfficialQtTranslator(QApplication* app) {
    if (!app || !g_officialQtTranslator ||
        g_officialQtTranslatorInstalled == g_enabled.load()) return;
    if (g_enabled) {
        g_officialQtTranslatorInstalled = app->installTranslator(g_officialQtTranslator);
    } else {
        app->removeTranslator(g_officialQtTranslator);
        g_officialQtTranslatorInstalled = false;
    }
}

// ---------------------------------------------------------------------------
// Display lookup: exact dictionary entries, known dynamic messages, then the
// equivalent-name and bounded typo matcher shared with the Houdini localizer.
// ---------------------------------------------------------------------------
static bool containsCjk(const QString& text) {
    for (QChar ch : text) {
        const ushort u = ch.unicode();
        if ((u >= 0x3400 && u <= 0x9FFF) || (u >= 0xF900 && u <= 0xFAFF))
            return true;
    }
    return false;
}

// JSON-string escape for a UTF-8 key/value (quotes, backslash, control chars).
static std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c < 0x20) {
                    const char* hex = "0123456789abcdef";
                    out += "\\u00";
                    out.push_back(hex[(c >> 4) & 0xF]);
                    out.push_back(hex[c & 0xF]);
                } else {
                    out.push_back((char)c);
                }
        }
    }
    return out;
}

// Plain display-layer lookup: exact first, then fuzzy.
static QString dictionaryExact(const QString& key) {
    const auto found = g_translations.find(key.toUtf8().toStdString());
    return found == g_translations.end() ? QString() : QString::fromUtf8(found->second.c_str());
}

// Qt exposes no paint hook for the operating-system caption. Only observed,
// fixed top-level titles may be presented through the HWND; project names,
// paths, filenames, and other dynamic host titles never enter this adapter.
// SetWindowTextW changes the native caption, not QWidget::windowTitle() or the
// QWindow title property used by the host.
static QString reviewedNativeTitleTranslation(const QString& source) {
    static const QStringList reviewed = {
        QStringLiteral("Node Graph"), QStringLiteral("Profile"),
        QStringLiteral("Dope Sheet"), QStringLiteral("Properties"),
        QStringLiteral("Scene Graph"), QStringLiteral("Viewer"),
        QStringLiteral("Variables"), QStringLiteral("Pixel Analyzer"),
        QStringLiteral("Toolbar"), QStringLiteral("Preferences"),
        QStringLiteral("Script Editor"), QStringLiteral("Background Renders"),
        QStringLiteral("Progress"), QStringLiteral("Reformat"),
        QStringLiteral("Curve Editor"), QStringLiteral("Error Console"),
        QStringLiteral("Viewer Monitor Out"),
        QStringLiteral("Untitled [modified] - Nuke"),
        QStringLiteral("BlinkScript Editor"), QStringLiteral("Sequence"),
        QStringLiteral("Metadata"), QStringLiteral("Untitled - NukeX"),
        QStringLiteral("Untitled [modified] - NukeX"),
        QStringLiteral("Project"), QStringLiteral("Export Queue"),
        QStringLiteral("Annotations"), QStringLiteral("Tags"),
        QStringLiteral("Sync Session"), QStringLiteral("Sequence Properties")
    };
    return reviewed.contains(source) ? dictionaryExact(source) : QString();
}

struct NativeTitleDisplay {
    HWND window = nullptr;
    QString display;
};
static QHash<QWidget*, NativeTitleDisplay> g_nativeTitleDisplays;
static QSet<QWidget*> g_pendingNativeTitleRefreshes;
static bool g_nativeTitleWriting = false;

static HWND existingTopLevelHwnd(QWidget* widget) {
    if (!onGuiThread() || !widget || !widget->isWindow()) return nullptr;
    const WId id = widget->internalWinId();  // Never create a host HWND for this.
    if (!id) return nullptr;
    HWND window = reinterpret_cast<HWND>(id);
    if (!IsWindow(window) || (GetWindowLongPtrW(window, GWL_STYLE) & WS_CHILD))
        return nullptr;
    DWORD process = 0;
    if (GetWindowThreadProcessId(window, &process) != GetCurrentThreadId() ||
        process != GetCurrentProcessId()) return nullptr;
    return window;
}

static QString nativeTitleText(HWND window) {
    const int length = GetWindowTextLengthW(window);
    if (length < 0 || length > 512) return {};
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    const int copied = GetWindowTextW(window, &text[0], length + 1);
    return QString::fromWCharArray(text.data(), copied);
}

static void syncNativeTitleDisplay(QWidget* widget) {
    HWND window = existingTopLevelHwnd(widget);
    if (!window) return;
    QPointer<QWidget> safe(widget);
    auto state = g_nativeTitleDisplays.find(widget);
    if (state != g_nativeTitleDisplays.end() && state->window != window) {
        g_nativeTitleDisplays.erase(state);
        state = g_nativeTitleDisplays.end();
    }
    const QString source = widget->windowTitle();
    const QString display = g_enabled ? reviewedNativeTitleTranslation(source) : QString();
    const QString native = nativeTitleText(window);
    const bool ourCaption = state != g_nativeTitleDisplays.end() &&
                            native == state->display;
    if (display.isEmpty() || display == source) {
        if (ourCaption && native != source) {
            QScopedValueRollback<bool> writing(g_nativeTitleWriting, true);
            if (!SetWindowTextW(window, reinterpret_cast<LPCWSTR>(source.utf16())))
                return;
        }
        if (!safe) return;
        state = g_nativeTitleDisplays.find(widget);
        if (state != g_nativeTitleDisplays.end()) g_nativeTitleDisplays.erase(state);
        return;
    }
    // An independently customized native caption belongs to the host.
    if (native != source && !ourCaption) {
        if (state != g_nativeTitleDisplays.end()) g_nativeTitleDisplays.erase(state);
        return;
    }
    if (native != display) {
        QScopedValueRollback<bool> writing(g_nativeTitleWriting, true);
        if (!SetWindowTextW(window, reinterpret_cast<LPCWSTR>(display.utf16()))) return;
        if (!safe) return;
        state = g_nativeTitleDisplays.find(widget);
    }
    if (nativeTitleText(window) != display) return;
    if (state == g_nativeTitleDisplays.end()) {
        g_nativeTitleDisplays.insert(widget, {window, display});
        QObject::connect(widget, &QObject::destroyed, QApplication::instance(),
            [widget] {
                g_nativeTitleDisplays.remove(widget);
                g_pendingNativeTitleRefreshes.remove(widget);
            });
    } else {
        state->display = display;
    }
}

static void queueNativeTitleRefresh(QWidget* widget) {
    if (!widget || !widget->isWindow() || g_nativeTitleWriting ||
        g_pendingNativeTitleRefreshes.contains(widget)) return;
    g_pendingNativeTitleRefreshes.insert(widget);
    QPointer<QWidget> safe(widget);
    QTimer::singleShot(0, QApplication::instance(), [safe, widget] {
        g_pendingNativeTitleRefreshes.remove(widget);
        if (safe) syncNativeTitleDisplay(safe.data());
    });
}

// Optional, bounded paint-path diagnostics. Enabled only for disposable audit
// sessions; normal launches incur just one branch per draw call. Source text is
// observed after the host chooses what to paint, without changing host data.
struct PaintAuditEntry {
    int translated = 0;
    int knownButMissed = 0;
    int unknown = 0;
};
static QHash<QString, PaintAuditEntry> g_paintAudit;
#ifdef NUKE_LOCALIZER_PROBE_BUILD
static QHash<QString, int> g_paintTranslationHits;
static QHash<QString, QJsonObject> g_dagPointSamples;
static QHash<QString, int> g_metricProbeCalls;
static void observeMetricText(const QString& source, const char* operation) {
    if (qEnvironmentVariable("NUKE_CHINESE_NODE_PROBE") != QLatin1String("1") ||
        (!source.contains(QLatin1String("This example displaces")) &&
         !source.contains(QLatin1String("based on a noise image")))) return;
    ++g_metricProbeCalls[QString::fromLatin1(operation) + QChar(0x1f) + source];
}
#endif
static bool paintAuditEnabled() {
    static const bool enabled = [] {
        wchar_t value[2] = {};
        return GetEnvironmentVariableW(L"NUKE_CHINESE_AUDIT", value, 2) == 1 && value[0] == L'1';
    }();
    return enabled;
}
static void recordPaintAudit(const QString& source, const QString& result) {
#ifdef NUKE_LOCALIZER_PROBE_BUILD
    if (qEnvironmentVariable("NUKE_CHINESE_NODE_PROBE") == QLatin1String("1") &&
        !result.isEmpty()) ++g_paintTranslationHits[source];
#endif
    if (!paintAuditEnabled() || !onGuiThread() || !g_enabled ||
        source.size() < 3 || source.size() > 256 || containsCjk(source)) return;
    // A reviewed rich caption such as "center <i>f</i>-stop" contains '/',
    // while paths and knob command identifiers should stay out of this audit.
    if ((source.contains(QLatin1Char('/')) || source.contains(QLatin1Char('\\')) ||
         source.contains(QLatin1Char('@'))) && dictionaryExact(source).isEmpty() &&
        g_templates.translate(source).isEmpty()) return;
    bool hasLetter = false;
    for (QChar c : source) if (c.isLetter()) { hasLetter = true; break; }
    if (!hasLetter) return;
    if (!g_paintAudit.contains(source) && g_paintAudit.size() >= 10000) return;
    auto& entry = g_paintAudit[source];
    if (!result.isEmpty()) ++entry.translated;
    else if (!dictionaryExact(source.trimmed()).isEmpty() ||
             !g_templates.translate(source.trimmed()).isEmpty()) ++entry.knownButMissed;
    else ++entry.unknown;
}
static void savePaintAudit() {
    if (!paintAuditEnabled() || g_paintAudit.isEmpty()) return;
    wchar_t desktop[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, 0, desktop))) return;
    QJsonArray entries;
    for (auto it = g_paintAudit.cbegin(); it != g_paintAudit.cend(); ++it) {
        QJsonObject row;
        row.insert(QStringLiteral("source"), it.key());
        row.insert(QStringLiteral("translated"), it->translated);
        row.insert(QStringLiteral("known_but_missed"), it->knownButMissed);
        row.insert(QStringLiteral("unknown"), it->unknown);
        entries.append(row);
    }
    QJsonObject root;
    root.insert(QStringLiteral("schema"), QStringLiteral("nuke-paint-audit-v1"));
    root.insert(QStringLiteral("entries"), entries);
#ifdef NUKE_LOCALIZER_PROBE_BUILD
    QSaveFile output(g_plugInDir + QStringLiteral("/../extraction/Nuke_render_audit_%1.json")
        .arg(GetCurrentProcessId()));
#else
    QSaveFile output(QString::fromWCharArray(desktop) +
        QStringLiteral("/Nuke_render_audit_%1.json").arg(GetCurrentProcessId()));
#endif
    if (output.open(QIODevice::WriteOnly)) {
        output.write(QJsonDocument(root).toJson());
        output.commit();
    }
}

static QString translatedNodeName(const QString& source) {
    if (source.size() < 2 || source.size() > 128) return {};
    int split = source.size();
    while (split > 0 && source[split - 1] >= QLatin1Char('0') &&
           source[split - 1] <= QLatin1Char('9')) --split;
    if (split == 0 || split == source.size()) return {};
    const auto found = g_nodeDisplayNames.constFind(source.left(split));
    // Exact case and base only: paths, renamed nodes and numeric parameters
    // cannot acquire a translation merely by resembling a node class.
    return found == g_nodeDisplayNames.cend() ? QString() : *found + source.mid(split);
}

// Native autolabel.py appends " (operation)" and may add channels, file names,
// states and user labels on later lines. Translate only the header and known
// state lines. Unrecognized suffixes and all user/file/channel lines stay intact.
static QString translatedNodeCaption(const QString& source) {
    const int newline = source.indexOf(QLatin1Char('\n'));
    if (newline < 0 && !source.endsWith(QLatin1Char(')'))) return {};
    const QString header = newline < 0 ? source : source.left(newline);
    const int separator = header.indexOf(QLatin1String(" ("));
    const QString name = separator < 0 ? header : header.left(separator);
    if (name.isEmpty() || name.size() > 128 ||
        !(name.at(0).isLetter() || name.at(0) == QLatin1Char('_'))) return {};
    for (QChar ch : name)
        if (!ch.isLetterOrNumber() && ch != QLatin1Char('_')) return {};

    QString target = dictionaryExact(name);
    if (target.isEmpty()) target = translatedNodeName(name);
    if (separator >= 0) {
        const auto suffix = g_nodeCaptionOperations.constFind(header.mid(separator + 1));
        if (suffix == g_nodeCaptionOperations.cend()) return {};
        // A user-chosen instance name is retained; its native operation can
        // still display in Chinese without renaming the node in the project.
        if (target.isEmpty()) target = name;
        target += *suffix;
    } else if (target.isEmpty()) {
        return {};
    }
    if (newline < 0) return target;

    int offset = newline + 1;
    while (offset <= source.size()) {
        const int next = source.indexOf(QLatin1Char('\n'), offset);
        const QString line = next < 0 ? source.mid(offset) : source.mid(offset, next - offset);
        const auto state = g_nodeCaptionStates.constFind(line);
        target += QLatin1Char('\n');
        target += state == g_nodeCaptionStates.cend() ? line : *state;
        if (next < 0) break;
        offset = next + 1;
    }
    return target;
}

static QString translatedUncached(const QString& raw) {
    QString key = raw.trimmed();
    if (key.isEmpty() || raw.size() > 5000) return {};

    // Nuke's bundled StickyNote and Backdrop labels may intentionally end in
    // a newline or spaces. Honor a reviewed full-source entry before the
    // ordinary trimmed UI lookup so its original text layout can be kept.
    if (raw != key) {
        const QString full = dictionaryExact(raw);
        if (!full.isEmpty()) return full;
    }
    const QString exact = dictionaryExact(key);
    if (!exact.isEmpty()) return exact;
    // Nuke's menu options append the shortcut after a tab. Translate only the
    // label and preserve the original shortcut spelling and separator.
    const auto tab = key.indexOf(QLatin1Char('\t'));
    if (tab > 0) {
        const QString label = translatedUncached(key.left(tab));
        if (!label.isEmpty()) return label + key.mid(tab);
    }
    const QString expanded = g_templates.translate(key);
    if (!expanded.isEmpty()) return expanded;

    // mnemonic / state suffix handling
    QString stateSuffix;
    const bool hasSuffix = key.endsWith(QLatin1Char('*'));
    const bool hasMnemonic = key.contains(QLatin1Char('&'));
    if (hasSuffix) { key.chop(1); key = key.trimmed(); stateSuffix = "*"; }
    if (hasMnemonic) key.remove(QLatin1Char('&'));
    if (hasSuffix || hasMnemonic) {
        const QString found = dictionaryExact(key);
        if (!found.isEmpty()) return found + stateSuffix;
        // QAction text can place '&' inside a dynamic Studio menu label.
        // Recheck reviewed templates after removing that display mnemonic;
        // exact lookup alone cannot match the embedded project name.
        const QString templated = g_templates.translate(key);
        if (!templated.isEmpty()) return templated + stateSuffix;
    }

    const QString caption = translatedNodeCaption(key);
    if (!caption.isEmpty()) return caption + stateSuffix;
    if (containsCjk(key)) return {};
    const QString nodeName = translatedNodeName(key);
    if (!nodeName.isEmpty()) return nodeName + stateSuffix;

    // Keep the existing plain-label ellipsis fallback. Operators and paths
    // are never normalized by deleting their punctuation.
    while (key.endsWith(QChar(0x2026))) key.chop(1);
    while (key.endsWith(QLatin1String("..."))) key.chop(3);
    const auto equivalent = g_matching.equivalent(key);
    if (equivalent.decided)
        return equivalent.translation.isEmpty() ? QString() : equivalent.translation + stateSuffix;
    const QString fuzzy = g_matching.fuzzy(key);
    return fuzzy.isEmpty() ? QString() : fuzzy + stateSuffix;
}

static QString cachedTranslation(const QString& raw) {
    if (raw.isEmpty()) return {};
    auto& cache = translationCache().lookup;
    if (const QString* result = cache.object(raw)) return *result;
    const QString result = translatedUncached(raw);
    cacheResult(cache, raw, result);
    return result;
}

static QString translated(const QString& raw) {
    return g_enabled ? cachedTranslation(raw) : QString();
}

// Nuke prefixes section headings with an unclosed <b> tag. Keep that display
// markup while looking up only the exact, reviewed heading text.
static QString translatedRichLabel(const QString& source) {
    if (!g_enabled) return {};
    const QString exact = dictionaryExact(source);
    if (!exact.isEmpty()) return exact;
    const QString numbered = g_templates.translate(source);
    if (!numbered.isEmpty()) return numbered;
    if (!source.startsWith(QLatin1String("<b>"))) return {};
    const bool closed = source.endsWith(QLatin1String("</b>"));
    const QString body = source.mid(3, source.size() - 3 - (closed ? 4 : 0));
    if (body.isEmpty() || body.contains(QLatin1Char('<')) ||
        body.contains(QLatin1Char('>'))) return {};
    QString display = dictionaryExact(body);
    if (display.isEmpty()) display = g_templates.translate(body);
    return display.isEmpty() ? QString() :
        QStringLiteral("<b>") + display +
        (closed ? QStringLiteral("</b>") : QString());
}

// Nuke uses a QLabel subclass for a few rich preference and node notices.
// Their reviewed HTML can be painted without touching the host's text value;
// other subclasses may draw extra content and remain under native painting.
static bool isReviewedRichTextWidget(const QLabel* label) {
    if (!label || label->textFormat() == Qt::PlainText ||
        QLatin1String(label->metaObject()->className()) !=
            QLatin1String("TextWidget")) return false;
    const QString source = label->text();
    return source.startsWith(QLatin1Char('<')) &&
        source.contains(QLatin1Char('>')) &&
        !source.contains(QLatin1String("<a"), Qt::CaseInsensitive) &&
        (!dictionaryExact(source).isEmpty() ||
         !g_templates.translate(source).isEmpty());
}

// Nuke caches StickyNote background size across language switches. Reserve
// both languages for reviewed complete annotations; ordinary control sizes and
// every line's horizontal advance continue to follow the displayed language.
static QString cachedNoteSizeTranslation(const QString& source) {
    return g_cachedNoteSizeSources.contains(source) ? cachedTranslation(source) : QString();
}

// ---------------------------------------------------------------------------
// Item-view delegate: translate only the index handed to the original
// delegate for painting and measurement. The view's source model and every
// editor callback continue to use the original index.
// ---------------------------------------------------------------------------
class ItemViewPaintProxyModel final : public QIdentityProxyModel {
public:
    using QIdentityProxyModel::QIdentityProxyModel;

    bool setData(const QModelIndex&, const QVariant&, int) override { return false; }
    bool setItemData(const QModelIndex&, const QMap<int, QVariant>&) override { return false; }

    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override {
        const QVariant source = QIdentityProxyModel::data(index, role);
        if (role != Qt::DisplayRole || !g_enabled) return source;
        const QString display = translated(source.toString());
        return display.isEmpty() ? source : QVariant(display);
    }
};

class ItemViewPaintDelegate final : public QAbstractItemDelegate {
public:
    ItemViewPaintDelegate(QAbstractItemView* view, QAbstractItemDelegate* original)
        : QAbstractItemDelegate(view), original_(original), proxy_(this), fallback_(this) {
        connect(original, &QAbstractItemDelegate::commitData,
                this, &QAbstractItemDelegate::commitData);
        connect(original, &QAbstractItemDelegate::closeEditor,
                this, &QAbstractItemDelegate::closeEditor);
        connect(original, &QAbstractItemDelegate::sizeHintChanged,
                this, &QAbstractItemDelegate::sizeHintChanged);
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        if (!index.isValid()) return;
        ensureSourceModel(index.model());
        activeDelegate()->paint(painter, option, proxy_.mapFromSource(index));
    }

    QSize sizeHint(const QStyleOptionViewItem& option,
                   const QModelIndex& index) const override {
        if (!index.isValid()) return {};
        ensureSourceModel(index.model());
        return activeDelegate()->sizeHint(option, proxy_.mapFromSource(index));
    }

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option,
                          const QModelIndex& index) const override {
        QWidget* editor = activeDelegate()->createEditor(parent, option, index);
        // Qt installs this wrapper as the view's active filter. Install the
        // original delegate too so its host-specific Return/Escape behavior
        // remains exactly as it was without localization.
        if (editor && original_) editor->installEventFilter(original_);
        return editor;
    }
    void destroyEditor(QWidget* editor, const QModelIndex& index) const override {
        activeDelegate()->destroyEditor(editor, index);
    }
    void setEditorData(QWidget* editor, const QModelIndex& index) const override {
        activeDelegate()->setEditorData(editor, index);
    }
    void setModelData(QWidget* editor, QAbstractItemModel* model,
                      const QModelIndex& index) const override {
        activeDelegate()->setModelData(editor, model, index);
    }
    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option,
                              const QModelIndex& index) const override {
        activeDelegate()->updateEditorGeometry(editor, option, index);
    }
    bool editorEvent(QEvent* event, QAbstractItemModel* model,
                     const QStyleOptionViewItem& option,
                     const QModelIndex& index) override {
        return activeDelegate()->editorEvent(event, model, option, index);
    }
    bool helpEvent(QHelpEvent* event, QAbstractItemView* view,
                   const QStyleOptionViewItem& option,
                   const QModelIndex& index) override {
        return activeDelegate()->helpEvent(event, view, option, index);
    }

private:
    QAbstractItemDelegate* activeDelegate() const {
        return original_ ? original_.data() : &fallback_;
    }
    void ensureSourceModel(const QAbstractItemModel* model) const {
        if (proxy_.sourceModel() != model)
            proxy_.setSourceModel(const_cast<QAbstractItemModel*>(model));
    }

    QPointer<QAbstractItemDelegate> original_;
    mutable ItemViewPaintProxyModel proxy_;
    mutable QStyledItemDelegate fallback_;
};

// Qt Quick scene-graph text does not enter the widget painter hooks.
// It remains in its host-provided language; the capture tool below may read
// those source strings without changing their bindings or display properties.

// ---------------------------------------------------------------------------
// DisplayLayer: QProxyStyle-based painting + sizing translation.
//
// This covers every control whose text is drawn through QStyle (buttons,
// checkboxes, menu items, group-box titles, tab bars, combo buttons, header
// sections, tool buttons). It uses only Qt's public virtual API: no hard-coded
// mangled symbol names and no hand-written x64 sret ABI model, so it is safe
// within the supported Qt 6 family. The widget text is never mutated; translation happens at
// the style boundary. The PaintLayer (drawText IAT) below never double-
// translates because it short-circuits on any string that already contains CJK.
// ---------------------------------------------------------------------------
class ChineseProxyStyle : public QProxyStyle {
public:
    using QProxyStyle::QProxyStyle;

    void drawControl(ControlElement element, const QStyleOption* option,
                     QPainter* painter, const QWidget* widget = nullptr) const override {
        if (option && element == CE_ItemViewItem) {
            if (const auto* item = qstyleoption_cast<const QStyleOptionViewItem*>(option)) {
                const QString tr = translated(item->text);
                recordPaintAudit(item->text, tr);
                if (!tr.isEmpty()) {
                    QStyleOptionViewItem copy(*item);
                    copy.text = tr;
                    QProxyStyle::drawControl(element, &copy, painter, widget);
                    return;
                }
            }
        } else if (option && element == CE_MenuItem) {
            // QComboBox popups use Qt's menu-style delegate instead of the
            // ordinary item-view delegate. Translate its paint option only;
            // the combo model, currentText, index and user data stay original.
            if (const auto* item = qstyleoption_cast<const QStyleOptionMenuItem*>(option)) {
                const QString tr = translated(item->text);
                recordPaintAudit(item->text, tr);
                if (!tr.isEmpty()) {
                    QStyleOptionMenuItem copy(*item);
                    copy.text = tr;
                    QProxyStyle::drawControl(element, &copy, painter, widget);
                    return;
                }
            }
        }
        QProxyStyle::drawControl(element, option, painter, widget);
    }

    void drawItemText(QPainter* painter, const QRect& rect, int flags,
                      const QPalette& pal, bool enabled, const QString& text,
                      QPalette::ColorRole textRole = QPalette::NoRole) const override {
        const QString tr = translated(text);
        recordPaintAudit(text, tr);
        const QString draw = tr.isEmpty() ? text : tr;
        // Plugin menu actions share the attribution blue.
        if (text == QStringLiteral("中/英") ||
            text == QStringLiteral("Bilibili 神说要凑数汉化")) {
            // The base drawItemText() re-selects the pen from the palette, so a
            // setPen() here would be overridden.  Pass a palette whose ButtonText
            // (the role CE_MenuBarItem uses) is blue instead.
            QPalette p = pal;
            const QColor blue(0x66, 0xAA, 0xFF);   // same #66aaff as the old links
            p.setColor(QPalette::WindowText, blue);
            p.setColor(QPalette::ButtonText, blue);
            QProxyStyle::drawItemText(painter, rect, flags, p, enabled, draw, textRole);
            return;
        }
        QProxyStyle::drawItemText(painter, rect, flags, pal, enabled,
                                  draw, textRole);
    }

    QRect itemTextRect(const QFontMetrics& fm, const QRect& r, int flags,
                       bool enabled, const QString& text) const override {
        QString tr = translated(text);
        return QProxyStyle::itemTextRect(fm, r, flags, enabled,
                                         tr.isEmpty() ? text : tr);
    }

};

static bool g_proxyStyleInstalled = false;

static void installProxyStyle() {
    if (g_proxyStyleInstalled || !QApplication::instance()) return;
    QStyle* original = QApplication::style();
    if (!original) return;
    QStyle* base = QStyleFactory::create(original->objectName());
    if (!base) return;
    // A custom style can inherit a factory style's objectName (FoundryStyle
    // advertises "fusion"). Replacing it invalidates the host's cached style
    // pointers and its calls to FoundryStyle::palette(). QObject metadata can
    // also be inherited, so compare the actual C++ types before replacement.
    // Preserve custom styles, including their ownership and proxy chains;
    // widget painter hooks and read-only delegates still translate their text.
    if (typeid(*original) != typeid(*base)) {
        delete base;
        return;
    }

    // Qt owns the original; the proxy must own only this fresh factory clone.
    QApplication::setStyle(new ChineseProxyStyle(base));
    g_proxyStyleInstalled = true;
}

// ---------------------------------------------------------------------------
// Item-view delegation: list/tree/table items are translated only in the
// original delegate's paint/sizeHint input. Editing keeps the source index.
// Everything else is translated only at QPainter::drawText call time.
// ---------------------------------------------------------------------------
static void applyWidget(QWidget* w);

static void applyTranslations(const WidgetSnapshot& widgets) {
    if (!g_enabled) return;
    for (const auto& w : widgets)
        applyWidget(w);
}

// ---------------------------------------------------------------------------
// CElidingLabel (Qt Advanced Docking) read-only full-text access.
// Its tooltip retains the full source while QLabel::text() may be elided.
// ---------------------------------------------------------------------------
static bool isElidingLabel(QWidget* w) {
    return w && std::strcmp(w->metaObject()->className(), "ads::CElidingLabel") == 0;
}

// Full source text for a label, masking Qt Advanced Docking eliding labels.
static QString labelSource(QLabel* lbl) {
    if (!lbl) return {};
    QString t = lbl->text();
    // ads::CElidingLabel keeps the FULL source in the toolTip (set by its own
    // setText) while QLabel::text() holds only the elided fragment drawn
    // (e.g. "Mater…" for "Material").  Reading the toolTip therefore recovers
    // the complete string for dictionary lookup without a by-value call.
    if (isElidingLabel(lbl)) {
        QString tip = lbl->toolTip();
        if (!tip.isEmpty()) return tip;
        return t;
    }
    // 原生控件（普通 QLabel）的 text() 就是完整原文（省略只发生在绘制阶段，
    // 不修改存值），直接返回即可。不再回退到 toolTip。
    return t;
}

struct ControlWidthState {
    int originalMinimum = 0;
    int originalMaximum = QWIDGETSIZE_MAX;
    int appliedMinimum = 0;
    int appliedMaximum = QWIDGETSIZE_MAX;
    int originalWidth = 0;
    int originalAvailable = 0;
    QString source;
};
static QHash<QWidget*, ControlWidthState> g_controlWidths;

struct RichTextHeightState {
    int originalMinimum = 0;
    int originalMaximum = QWIDGETSIZE_MAX;
    int appliedMinimum = 0;
    int appliedMaximum = QWIDGETSIZE_MAX;
    int originalHeight = 0;
    int originalAvailable = 0;
    QString source;
};
static QHash<QWidget*, RichTextHeightState> g_richTextHeights;

static void syncRichDisplayHeight(QLabel* label, const QString& display) {
    if (!label || !label->parentWidget()) return;
    static QSet<QLabel*> sizing;
    if (sizing.contains(label)) return;
    sizing.insert(label);
    struct SizingGuard {
        QSet<QLabel*>& active;
        QLabel* label;
        ~SizingGuard() { active.remove(label); }
    } guard{sizing, label};
    QPointer<QLabel> lifetime(label);
    const QString source = label->text();
    auto existing = g_richTextHeights.find(label);
    if (existing != g_richTextHeights.end() &&
        (existing->source != source ||
         label->minimumHeight() != existing->appliedMinimum ||
         label->maximumHeight() != existing->appliedMaximum || display.isEmpty())) {
        const RichTextHeightState old = *existing;
        g_richTextHeights.erase(existing);
        existing = g_richTextHeights.end();
        if (label->minimumHeight() == old.appliedMinimum)
            label->setMinimumHeight(qMin(old.originalMinimum, label->maximumHeight()));
        if (!lifetime) return;
        if (label->maximumHeight() == old.appliedMaximum)
            label->setMaximumHeight(qMax(old.originalMaximum, label->minimumHeight()));
        if (!lifetime) return;
        label->updateGeometry();
    }
    if (display.isEmpty()) return;
    const int margin = label->margin();
    const int available = qMax(0, label->contentsRect().height() - 2 * margin);
    const int textWidth = qMax(1, label->contentsRect().width() - 2 * margin);
    QTextDocument document;
    document.setDocumentMargin(0);
    document.setDefaultFont(label->font());
    document.setHtml(display);
    document.setTextWidth(textWidth);
    const int baseHeight = existing == g_richTextHeights.end() ?
        label->height() : existing->originalHeight;
    const int baseAvailable = existing == g_richTextHeights.end() ?
        available : existing->originalAvailable;
    const int shortfall = qMax(0, static_cast<int>(std::ceil(document.size().height())) -
                               baseAvailable);
    const int originalMinimum = existing == g_richTextHeights.end() ?
        label->minimumHeight() : existing->originalMinimum;
    const int originalMaximum = existing == g_richTextHeights.end() ?
        label->maximumHeight() : existing->originalMaximum;
    const int required = shortfall ? baseHeight + shortfall : originalMinimum;
    if (required <= originalMinimum) {
        if (existing != g_richTextHeights.end()) {
            const RichTextHeightState old = *existing;
            g_richTextHeights.erase(existing);
            if (label->minimumHeight() == old.appliedMinimum)
                label->setMinimumHeight(old.originalMinimum);
            if (!lifetime) return;
            if (label->maximumHeight() == old.appliedMaximum)
                label->setMaximumHeight(old.originalMaximum);
            if (!lifetime) return;
            label->updateGeometry();
        }
        return;
    }
    const int requiredMaximum = qMax(originalMaximum, required);
    if (existing == g_richTextHeights.end()) {
        g_richTextHeights.insert(label, {originalMinimum, originalMaximum,
            required, requiredMaximum, baseHeight, baseAvailable, source});
        trackWidthLifetime(label);
    } else {
        existing->appliedMinimum = required;
        existing->appliedMaximum = requiredMaximum;
    }
    if (label->maximumHeight() < requiredMaximum) label->setMaximumHeight(requiredMaximum);
    if (!lifetime) return;
    if (label->minimumHeight() != required) label->setMinimumHeight(required);
    if (!lifetime) return;
    if (label->maximumHeight() > requiredMaximum) label->setMaximumHeight(requiredMaximum);
    if (!lifetime) return;
    label->updateGeometry();
}

static void syncRichTextWidgetHeight(QLabel* label) {
    if (!label) return;
    const QString display = g_enabled && isReviewedRichTextWidget(label) ?
        translatedRichLabel(label->text()) : QString();
    syncRichDisplayHeight(label, display);
}

// All QWidget text controls share this display-only sizing rule: compare the
// glyph run with the actual text field, reserve the measured shortfall, and
// restore both host constraints when English is selected or the source changes.
static void syncControlDisplayWidth(QWidget* widget, const QString& source,
                                    int available) {
    if (!widget || !widget->parentWidget()) return;
    static QSet<QWidget*> sizing;
    if (sizing.contains(widget)) return;
    sizing.insert(widget);
    struct SizingGuard {
        QSet<QWidget*>& active;
        QWidget* widget;
        ~SizingGuard() { active.remove(widget); }
    } sizingGuard{sizing, widget};
    QPointer<QWidget> lifetime(widget);
    auto existing = g_controlWidths.find(widget);
    if (existing != g_controlWidths.end() &&
        (widget->minimumWidth() != existing->appliedMinimum ||
         widget->maximumWidth() != existing->appliedMaximum)) {
        // The host changed a constraint after our reservation. Release only
        // the other side if it still carries our value. Qt's min <= max
        // invariant takes precedence when the new host limit crosses the
        // original opposite limit; never overwrite the side the host edited.
        const ControlWidthState old = *existing;
        const bool minimumChanged = widget->minimumWidth() != old.appliedMinimum;
        const bool maximumChanged = widget->maximumWidth() != old.appliedMaximum;
        g_controlWidths.erase(existing);
        existing = g_controlWidths.end();
        if (minimumChanged && !maximumChanged) {
            widget->setMaximumWidth(qMax(old.originalMaximum,
                                         widget->minimumWidth()));
        } else if (maximumChanged && !minimumChanged) {
            widget->setMinimumWidth(qMin(old.originalMinimum,
                                         widget->maximumWidth()));
        }
        if (!lifetime) return;
    }
    if (existing != g_controlWidths.end() && existing->source != source) {
        const int nativeMinimum = existing->originalMinimum;
        const int nativeMaximum = existing->originalMaximum;
        g_controlWidths.erase(existing);
        existing = g_controlWidths.end();
        widget->setMinimumWidth(nativeMinimum);
        if (!lifetime) return;
        widget->setMaximumWidth(nativeMaximum);
        if (!lifetime) return;
    }
    const auto* richLabel = qobject_cast<QLabel*>(widget);
    // Nuke's TimeWarp script button paints its caption as rich text too.
    // The generic button path deliberately rejects markup, so reserve its
    // reviewed display text here without changing QAbstractButton::text().
    const bool richButton = qobject_cast<QAbstractButton*>(widget) &&
        QLatin1String(widget->metaObject()->className()) ==
            QLatin1String("KnobScriptButton") &&
        source.contains(QLatin1String("<i>")) &&
        source.contains(QLatin1String("</i>"));
    const bool richText = (richLabel && (richLabel->textFormat() == Qt::RichText ||
                          isReviewedRichTextWidget(richLabel))) ||
                          richButton;
    const QString display = g_enabled && source.size() >= 2 &&
        source.size() <= (richLabel ? 5000 : 128) &&
        (richText || !source.contains(QLatin1Char('<'))) &&
        !source.contains(QLatin1Char('\n')) ?
            (richText ? translatedRichLabel(source) :
             source.size() > 128 ? dictionaryExact(source) : translated(source)) : QString();
    const int originalMinimum = existing == g_controlWidths.end() ?
        widget->minimumWidth() : existing->originalMinimum;
    const int originalMaximum = existing == g_controlWidths.end() ?
        widget->maximumWidth() : existing->originalMaximum;
    int targetWidth = 0;
    if (!display.isEmpty()) {
        if (richText) {
            QTextDocument document;
            document.setDocumentMargin(0);
            document.setDefaultFont(widget->font());
            document.setHtml(display);
            targetWidth = static_cast<int>(std::ceil(document.idealWidth()));
        } else {
            targetWidth = QFontMetrics(widget->font()).horizontalAdvance(display);
        }
    }
    // Measure against the geometry that preceded our first reservation. A
    // constrained layout can keep reporting its old text field even after we
    // raise minimumWidth(); adding that same deficit to appliedMinimum on
    // every Resize would otherwise grow the control indefinitely.
    const int baseWidth = existing == g_controlWidths.end() ?
        widget->width() : existing->originalWidth;
    const int baseAvailable = existing == g_controlWidths.end() ?
        available : existing->originalAvailable;
    const int shortfall = targetWidth > 0 && baseAvailable > 0 ?
        qMax(0, targetWidth + 2 - baseAvailable) : 0;
    const int required = shortfall > 0 ? baseWidth + shortfall : originalMinimum;
    if (required <= originalMinimum) {
        if (existing != g_controlWidths.end()) {
            const ControlWidthState original = *existing;
            g_controlWidths.erase(existing);
            if (widget->minimumWidth() == original.appliedMinimum)
                widget->setMinimumWidth(original.originalMinimum);
            if (!lifetime) return;
            if (widget->maximumWidth() == original.appliedMaximum)
                widget->setMaximumWidth(original.originalMaximum);
            if (!lifetime) return;
            widget->updateGeometry();
        }
        return;
    }
    const int requiredMaximum = qMax(originalMaximum, required);
    if (existing == g_controlWidths.end()) {
        g_controlWidths.insert(widget, {originalMinimum, originalMaximum,
            required, requiredMaximum,
            baseWidth, baseAvailable, source});
        trackWidthLifetime(widget);
    } else {
        existing->appliedMinimum = required;
        existing->appliedMaximum = requiredMaximum;
    }
    // Qt keeps minimumWidth <= maximumWidth. Grow the maximum before the
    // minimum, or shrink the minimum before the maximum, so fixed-width host
    // controls can fit Chinese text without a transient clamp.
    bool changed = false;
    if (widget->maximumWidth() < requiredMaximum) {
        widget->setMaximumWidth(requiredMaximum);
        changed = true;
    }
    if (!lifetime) return;
    if (widget->minimumWidth() != required) {
        widget->setMinimumWidth(required);
        changed = true;
        if (!lifetime) return;
    }
    if (widget->maximumWidth() > requiredMaximum) {
        widget->setMaximumWidth(requiredMaximum);
        changed = true;
    }
    if (!lifetime) return;
    if (changed) widget->updateGeometry();
}

static void syncLabelDisplayWidth(QLabel* label) {
    if (!label) return;
    QPointer<QLabel> lifetime(label);
    syncControlDisplayWidth(label, label->text(), label->contentsRect().width());
    if (lifetime) syncRichTextWidgetHeight(lifetime.data());
}

static void syncButtonDisplayWidth(QAbstractButton* button) {
    if (!button) return;
    if (auto* tool = qobject_cast<QToolButton*>(button)) {
        if (tool->toolButtonStyle() == Qt::ToolButtonIconOnly) {
            syncControlDisplayWidth(button, {}, 0);
            return;
        }
    }
    const QString source = button->text();
    const QFontMetrics metrics(button->font());
    const QString display = translated(source);
    const int layoutTextWidth = metrics.horizontalAdvance(display.isEmpty() ? source : display);
    // Nuke custom icon buttons can expose a descriptive text() while painting
    // only their icon. Restrict this heuristic to unknown button classes:
    // stock text buttons may have intentionally narrow host size hints.
    const bool stockTextButton = qobject_cast<QPushButton*>(button) ||
        qobject_cast<QCheckBox*>(button) || qobject_cast<QRadioButton*>(button) ||
        qobject_cast<QToolButton*>(button);
    if (!stockTextButton && !button->icon().isNull() &&
        button->sizeHint().width() < layoutTextWidth + 4) {
        syncControlDisplayWidth(button, {}, 0);
        return;
    }
    const int textField = button->width() -
        qMax(0, button->sizeHint().width() - layoutTextWidth);
    syncControlDisplayWidth(button, source, textField);
}

static void syncComboDisplayWidth(QComboBox* combo) {
    if (!combo || combo->isEditable()) return;
    QStyleOptionComboBox option;
    option.initFrom(combo);
    option.currentText = combo->currentText();
    const QRect field = combo->style()->subControlRect(
        QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, combo);
    syncControlDisplayWidth(combo, option.currentText, field.width());
}

struct ComboPopupWidthState {
    int originalMinimum = 0;
    int originalMaximum = QWIDGETSIZE_MAX;
    int originalWidth = 0;
    int appliedMinimum = 0;
    int appliedMaximum = QWIDGETSIZE_MAX;
    QPointer<QAbstractItemView> view;
    int originalViewMinimum = 0;
    int originalViewMaximum = QWIDGETSIZE_MAX;
    int originalViewWidth = 0;
    int originalViewFrame = 0;
    int originalOuterOverhead = 0;
    int appliedViewMinimum = 0;
    int appliedViewMaximum = QWIDGETSIZE_MAX;
};
static QHash<QWidget*, ComboPopupWidthState> g_comboPopupWidths;

static void syncComboPopupWidth(QWidget* popup) {
    if (!popup || std::strcmp(popup->metaObject()->className(),
                              "QComboBoxPrivateContainer") != 0) return;
    static bool sizing = false;
    if (sizing) return;
    QScopedValueRollback<bool> sizingGuard(sizing, true);
    QPointer<QWidget> lifetime(popup);
    QComboBox* combo = nullptr;
    for (QWidget* parent = popup->parentWidget(); parent && !combo;
         parent = parent->parentWidget()) combo = qobject_cast<QComboBox*>(parent);
    if (!combo) return;
    QPointer<QAbstractItemView> view(combo->view());
    if (!view || !view->viewport()) return;
    auto state = g_comboPopupWidths.find(popup);
    if (state != g_comboPopupWidths.end()) {
        // The host can revise its own popup bounds while opening the list.
        // Treat that as a new native constraint, without losing the earlier
        // unexpanded viewport measurement.
        if (popup->minimumWidth() != state->appliedMinimum)
            state->originalMinimum = state->appliedMinimum = popup->minimumWidth();
        if (popup->maximumWidth() != state->appliedMaximum)
            state->originalMaximum = state->appliedMaximum = popup->maximumWidth();
        if (state->view != view) {
            const ComboPopupWidthState original = *state;
            g_comboPopupWidths.erase(state);
            state = g_comboPopupWidths.end();
            if (original.view) {
                original.view->setMinimumWidth(original.originalViewMinimum);
                if (!view || !lifetime) return;
                if (original.view)
                    original.view->setMaximumWidth(original.originalViewMaximum);
                if (!view || !lifetime) return;
            }
        } else {
            if (view->minimumWidth() != state->appliedViewMinimum)
                state->originalViewMinimum = state->appliedViewMinimum =
                    view->minimumWidth();
            if (view->maximumWidth() != state->appliedViewMaximum)
                state->originalViewMaximum = state->appliedViewMaximum =
                    view->maximumWidth();
        }
    }
    if (!g_enabled) {
        if (state != g_comboPopupWidths.end()) {
            const ComboPopupWidthState original = *state;
            g_comboPopupWidths.erase(state);
            if (original.view) {
                original.view->setMinimumWidth(original.originalViewMinimum);
                if (!view || !lifetime) return;
                if (original.view)
                    original.view->setMaximumWidth(original.originalViewMaximum);
                if (!view || !lifetime) return;
            }
            popup->setMinimumWidth(original.originalMinimum);
            if (!lifetime) return;
            popup->setMaximumWidth(original.originalMaximum);
            if (!lifetime) return;
            if (popup->isVisible() && popup->width() > original.originalWidth)
                popup->resize(qBound(original.originalMinimum,
                    original.originalWidth, original.originalMaximum), popup->height());
            if (!lifetime) return;
            if (QPointer<QLayout> layout = popup->layout()) {
                layout->invalidate();
                if (layout) layout->activate();
            }
        }
        return;
    }
    // Keep the host model and item data untouched. Only the popup's window
    // geometry is expanded to accommodate its longest visible Chinese item.
    QPointer<QComboBox> safeCombo(combo);
    const QFontMetrics metrics(combo->font());
    int widestDisplay = 0;
    for (int i = 0; safeCombo && lifetime; ++i) {
        const int count = safeCombo->count();
        if (!safeCombo || i >= count) break;
        const QString source = safeCombo->itemText(i);
        if (!safeCombo || !lifetime) return;
        const QString display = translated(source);
        widestDisplay = qMax(widestDisplay, metrics.horizontalAdvance(
            display.isEmpty() ? source : display));
    }
    if (!safeCombo || !lifetime) return;
    state = g_comboPopupWidths.find(popup);
    const int nativeMinimum = state == g_comboPopupWidths.end() ?
        popup->minimumWidth() : state->originalMinimum;
    const int nativeMaximum = state == g_comboPopupWidths.end() ?
        popup->maximumWidth() : state->originalMaximum;
    // Preserve the popup's real native room for its frame, scrollbar, icon and
    // check columns. The delegate's size hint also includes the item's own
    // spacing and decoration, so compare it with the actual viewport width.
    const int nativeWidth = state == g_comboPopupWidths.end() ?
        qMax(popup->width(), popup->sizeHint().width()) : state->originalWidth;
    const int viewFrame = state == g_comboPopupWidths.end() ?
        qMax(0, view->width() - view->viewport()->width()) : state->originalViewFrame;
    const int outerOverhead = state == g_comboPopupWidths.end() ?
        qMax(0, nativeWidth - view->viewport()->width()) : state->originalOuterOverhead;
    const int nativeViewWidth = state == g_comboPopupWidths.end() ?
        view->width() : state->originalViewWidth;
    int required = widestDisplay ? safeCombo->width() : 0;
    const int displayedItemWidth = view->sizeHintForColumn(0);
    if (!view || !lifetime) return;
    state = g_comboPopupWidths.find(popup);
    const int targetViewport = qMax(widestDisplay, displayedItemWidth);
    const int requiredView = targetViewport + viewFrame;
    required = qMax(required, targetViewport + outerOverhead);
    if (QScreen* screen = popup->screen())
        required = qMin(required, qMax(200, screen->availableGeometry().width() - 32));
    const int nativeCapacity = qBound(nativeMinimum, nativeWidth, nativeMaximum);
    const int nativeViewCapacity = state == g_comboPopupWidths.end() ?
        qMax(view->minimumWidth(), nativeViewWidth) :
        qMax(state->originalViewMinimum, nativeViewWidth);
    if (state != g_comboPopupWidths.end() && required <= nativeCapacity &&
        requiredView <= nativeViewCapacity) {
        const ComboPopupWidthState original = *state;
        state->appliedMinimum = nativeMinimum;
        state->appliedMaximum = nativeMaximum;
        state->appliedViewMinimum = original.originalViewMinimum;
        state->appliedViewMaximum = original.originalViewMaximum;
        view->setMinimumWidth(original.originalViewMinimum);
        if (!view || !lifetime) return;
        view->setMaximumWidth(original.originalViewMaximum);
        if (!view || !lifetime) return;
        popup->setMinimumWidth(nativeMinimum);
        if (!lifetime) return;
        popup->setMaximumWidth(nativeMaximum);
        if (!lifetime) return;
        if (popup->isVisible() && popup->width() > nativeCapacity)
            popup->resize(nativeCapacity, popup->height());
        if (!lifetime) return;
        if (QPointer<QLayout> layout = popup->layout()) {
            layout->invalidate();
            if (layout) layout->activate();
        }
        return;
    }
    // The current width may still be left over from our previous expansion
    // after the minimum was restored. Reserve against the host constraints,
    // which are what a later show/layout will use.
    if (!widestDisplay || (state == g_comboPopupWidths.end() &&
                    required <= nativeCapacity && requiredView <= nativeViewCapacity)) return;
    if (state == g_comboPopupWidths.end()) {
        ComboPopupWidthState original;
        original.originalMinimum = nativeMinimum;
        original.originalMaximum = nativeMaximum;
        original.originalWidth = nativeWidth;
        original.appliedMinimum = required;
        original.appliedMaximum = qMax(nativeMaximum, required);
        original.view = view;
        original.originalViewMinimum = view->minimumWidth();
        original.originalViewMaximum = view->maximumWidth();
        original.originalViewWidth = nativeViewWidth;
        original.originalViewFrame = viewFrame;
        original.originalOuterOverhead = outerOverhead;
        original.appliedViewMinimum = qMax(original.originalViewMinimum, requiredView);
        original.appliedViewMaximum = qMax(original.originalViewMaximum, requiredView);
        g_comboPopupWidths.insert(popup, original);
        trackWidthLifetime(popup);
    } else {
        state->appliedMinimum = required;
        state->appliedMaximum = qMax(nativeMaximum, required);
        state->appliedViewMinimum = qMax(state->originalViewMinimum, requiredView);
        state->appliedViewMaximum = qMax(state->originalViewMaximum, requiredView);
    }
    state = g_comboPopupWidths.find(popup);
    const int appliedViewMaximum = state->appliedViewMaximum;
    const int appliedViewMinimum = state->appliedViewMinimum;
    view->setMaximumWidth(appliedViewMaximum);
    if (!view || !lifetime) return;
    view->setMinimumWidth(appliedViewMinimum);
    if (!view || !lifetime) return;
    popup->setMaximumWidth(qMax(nativeMaximum, required));
    if (!lifetime) return;
    popup->setMinimumWidth(required);
    if (!lifetime) return;
    if (popup->isVisible() && popup->width() < required)
        popup->resize(required, popup->height());
    if (!lifetime) return;
    if (QPointer<QLayout> layout = popup->layout()) {
        layout->invalidate();
        if (layout) layout->activate();
    }
}

static void syncLineEditDisplayWidth(QLineEdit* edit) {
    if (!edit || edit->echoMode() != QLineEdit::Normal) return;
    QStyleOptionFrame option;
    option.initFrom(edit);
    const QRect field = edit->style()->subElementRect(QStyle::SE_LineEditContents,
        &option, edit);
    const QMargins margins = edit->textMargins();
    const int available = field.width() - margins.left() - margins.right();
    syncControlDisplayWidth(edit, edit->text().isEmpty() ? edit->placeholderText() :
        QString(), available);
}

static void syncGroupBoxDisplayWidth(QGroupBox* group) {
    if (!group) return;
    syncControlDisplayWidth(group, group->title(), group->width() - 16);
}

// Native menu layout now measures the displayed text itself. Only an explicit
// host maximum can still clip a popup; retain and restore that one constraint.
struct MenuWidthState {
    int maximum = QWIDGETSIZE_MAX;
    int appliedMaximum = QWIDGETSIZE_MAX;
};
static QHash<QMenu*, MenuWidthState> g_menuWidths;

static void syncMenuDisplayWidths(QWidget* widget) {
    auto* menu = qobject_cast<QMenu*>(widget);
    if (!menu) return;
    static bool sizing = false;
    if (sizing) return;
    QScopedValueRollback<bool> guard(sizing, true);
    QPointer<QMenu> lifetime(menu);
    auto state = g_menuWidths.find(menu);
    if (state != g_menuWidths.end() && menu->maximumWidth() != state->appliedMaximum) {
        g_menuWidths.erase(state);  // A later host constraint takes precedence.
        state = g_menuWidths.end();
    }
    bool hasTranslation = false;
    if (g_enabled) {
        for (QAction* action : menu->actions()) {
            if (action && action->isVisible() && !action->isSeparator() &&
                !translated(action->text()).isEmpty()) {
                hasTranslation = true;
                break;
            }
        }
    }
    const int nativeMaximum = state == g_menuWidths.end() ?
        menu->maximumWidth() : state->maximum;
    int required = hasTranslation ? menu->sizeHint().width() : 0;
    if (!lifetime) return;
    if (QScreen* screen = menu->screen())
        required = qMin(required, screen->availableGeometry().width());
    if (!lifetime) return;
    if (required <= nativeMaximum) {
        if (state != g_menuWidths.end()) {
            g_menuWidths.erase(state);
            menu->setMaximumWidth(qMax(nativeMaximum, menu->minimumWidth()));
        }
        return;
    }
    if (state == g_menuWidths.end()) {
        g_menuWidths.insert(menu, {nativeMaximum, required});
        trackWidthLifetime(menu);
    } else {
        state->appliedMaximum = required;
    }
    menu->setMaximumWidth(required);
    if (lifetime && menu->isVisible() && menu->width() < required)
        menu->resize(required, menu->height());
}

// QMessageBox::text() reads its internal QLabel. Translating that QLabel's
// property would therefore also change the value returned to the host.
// Render reviewed rich text with a temporary document instead.
static bool isMessageBoxLabel(const QLabel* label) {
    return label && qobject_cast<QMessageBox*>(label->window()) &&
        (label->objectName() == QLatin1String("qt_msgbox_label") ||
         label->objectName() == QLatin1String("qt_msgbox_informativelabel"));
}

#ifdef NUKE_LOCALIZER_PROBE_BUILD
static int g_richMessagePaintCount = 0;
static QHash<QString, int> g_labelPaintHits;
#endif

static QString richLabelTranslation(QLabel* label) {
    if (!g_enabled || !label ||
        (!isMessageBoxLabel(label) && label->textFormat() == Qt::PlainText)) return {};
    const QString source = label->text();
    const bool explicitRichText = label->textFormat() == Qt::RichText;
    const bool hasMarkup = source.contains(QLatin1Char('<')) &&
                           source.contains(QLatin1Char('>'));
    if ((!explicitRichText && !hasMarkup) ||
        (!explicitRichText && !isMessageBoxLabel(label) &&
         !source.startsWith(QLatin1Char('<'))) ||
        source.contains(QLatin1String("<a"), Qt::CaseInsensitive)) return {};
    return translatedRichLabel(source);
}

static void setupRichMessageDocument(QTextDocument& document, QLabel* label,
                                     const QString& display) {
    document.setDocumentMargin(0);
    document.setDefaultFont(label->font());
    document.setDefaultStyleSheet(QStringLiteral("body { color: %1; }")
        .arg(label->palette().color(QPalette::WindowText).name()));
    QTextOption textOption;
    textOption.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    textOption.setAlignment(label->alignment() & Qt::AlignHorizontal_Mask);
    document.setDefaultTextOption(textOption);
    document.setHtml(display);
}

static void reserveRichMessageBoxHeight(QLabel* label) {
    if (!isMessageBoxLabel(label)) return;
    const QString display = richLabelTranslation(label);
    if (display.isEmpty() || label->contentsRect().width() < 50) return;
    QTextDocument document;
    setupRichMessageDocument(document, label, display);
    document.setTextWidth(label->contentsRect().width());
    const int required = static_cast<int>(std::ceil(document.size().height()));
    if (required <= label->height() || required <= label->minimumHeight()) return;
    QPointer<QLabel> safe(label);
    label->setMinimumHeight(required);
    if (!safe) return;
    label->updateGeometry();
    QWidget* window = safe->window();
    if (window && window->layout()) window->layout()->activate();
    if (safe && window && window->isVisible() && safe->height() < required)
        window->resize(window->width(), window->height() + required - safe->height());
}

static bool paintRichLabel(QLabel* label) {
    const QString display = richLabelTranslation(label);
    if (display.isEmpty() || display == label->text()) return false;

    QTextDocument document;
    setupRichMessageDocument(document, label, display);

    const int margin = label->margin();
    QRect rect = label->contentsRect().adjusted(margin, margin, -margin, -margin);
    const int indent = label->indent();
    if (indent > 0) {
        if (label->alignment() & Qt::AlignRight) rect.adjust(0, 0, -indent, 0);
        else rect.adjust(indent, 0, 0, 0);
    }
    if (!rect.isValid()) return false;
    document.setTextWidth(rect.width());
    qreal y = rect.top();
    if (label->alignment() & Qt::AlignVCenter)
        y += qMax<qreal>(0, (rect.height() - document.size().height()) / 2);
    else if (label->alignment() & Qt::AlignBottom)
        y += qMax<qreal>(0, rect.height() - document.size().height());

    QPainter painter(label);
    QStyleOption option;
    option.initFrom(label);
    label->style()->drawPrimitive(QStyle::PE_Widget, &option, &painter, label);
    painter.setClipRect(rect);
    painter.translate(rect.left(), y);
    document.drawContents(&painter, QRectF(0, 0, rect.width(), rect.height()));
    recordPaintAudit(label->text(), display);
#ifdef NUKE_LOCALIZER_PROBE_BUILD
    ++g_richMessagePaintCount;
    ++g_labelPaintHits[label->text()];
#endif
    return true;
}

// A direct paint replaces QLabel::paintEvent. Restrict it to stock labels;
// a subclass may draw its own content even without Q_OBJECT. Ordinary
// selectable labels need QLabel's text control to paint.
static bool canPaintLabelDirectly(const QLabel* label) {
    if (!label || (typeid(*label) != typeid(QLabel) &&
                   !isReviewedRichTextWidget(label))) return false;
    if (!label->selectedText().isEmpty()) return false;
    // QMessageBox deliberately makes its stock text label selectable. Keep
    // reviewed message translation while idle, but let QLabel paint the
    // selection itself once the user starts selecting text.
    if (isMessageBoxLabel(label)) return true;
    const Qt::TextInteractionFlags interaction = label->textInteractionFlags();
    // LinksAccessibleByMouse is QLabel's default. Actual rich links are
    // rejected by richLabelTranslation and the plain-text branch below.
    return interaction == Qt::NoTextInteraction ||
        interaction == Qt::LinksAccessibleByMouse;
}

// Flip the 中/英 state. Native source properties and QML model bindings
// stay intact while the widget display layers refresh. One weak widget snapshot
// covers callbacks that may destroy controls. Newly created controls receive
// the current language through their Show/Polish events and initial layout.
static void toggleTranslation() {
    static bool switching = false;
    if (switching) return;
    QScopedValueRollback<bool> toggleGuard(switching, true);
    g_enabled = !g_enabled;
    clearViewerWarningMasks();
    syncOfficialQtTranslator(qobject_cast<QApplication*>(QCoreApplication::instance()));
    const auto widgets = guardedObjects(QApplication::allWidgets());
    if (g_enabled) applyTranslations(widgets);
    refreshLayouts(widgets, true);
    const auto tops = guardedObjects(QApplication::topLevelWidgets());
    for (const auto& w : tops) {
        if (w) syncNativeTitleDisplay(w.data());
        if (!w || !w->isVisible()) continue;
        // Force a synchronous re-layout so width follows the language width
        // immediately, instead of waiting for a deferred LayoutRequest.
        // QLayout::activate() re-runs doResize() so the dock/central content
        // sizes follow the display layer's width right now.
        if (QLayout* lay = w->layout()) {
            lay->invalidate();   // clear the "already activated" flag
            lay->activate();     // size children (and the menu bar) right now
        }
        // Keep the user's window geometry. Layout invalidation is sufficient.
    }
    repaintAll(widgets);
}

class ComboPaintProxyModel final : public QIdentityProxyModel {
public:
    ComboPaintProxyModel(QComboBox *combo, QObject *parent)
        : QIdentityProxyModel(parent), combo_(combo) {}

    bool setData(const QModelIndex &, const QVariant &, int) override { return false; }
    bool setItemData(const QModelIndex &, const QMap<int, QVariant> &) override { return false; }

    QVariant data(const QModelIndex &index,
                  int role = Qt::DisplayRole) const override {
        const QVariant sourceValue = QIdentityProxyModel::data(index, role);
        if (role != Qt::DisplayRole || !g_enabled || !combo_)
            return sourceValue;
        const QString source = sourceValue.toString();
        const QString result = translated(source);
        return result.isEmpty() ? sourceValue : QVariant(result);
    }

private:
    QPointer<QComboBox> combo_;
};

// The wrapper delegates painting to Qt's original combo delegate, supplying
// an identity-proxy index whose DisplayRole alone is translated. All other
// roles, the source model, and selection behavior remain unchanged.
class ComboPaintDelegate final : public QAbstractItemDelegate {
public:
    ComboPaintDelegate(QAbstractItemView *view, QComboBox *combo,
                       QAbstractItemDelegate *original)
        : QAbstractItemDelegate(view), original_(original),
          proxy_(combo, this), fallback_(this) {
        connect(original, &QAbstractItemDelegate::commitData,
                this, &QAbstractItemDelegate::commitData);
        connect(original, &QAbstractItemDelegate::closeEditor,
                this, &QAbstractItemDelegate::closeEditor);
        connect(original, &QAbstractItemDelegate::sizeHintChanged,
                this, &QAbstractItemDelegate::sizeHintChanged);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override {
        if (!index.isValid())
            return;
        ensureSourceModel(index.model());
        const QModelIndex displayIndex = proxy_.mapFromSource(index);
        activeDelegate()->paint(painter, option, displayIndex);
    }

    QSize sizeHint(const QStyleOptionViewItem &option,
                   const QModelIndex &index) const override {
        if (!index.isValid())
            return {};
        ensureSourceModel(index.model());
        return activeDelegate()->sizeHint(option, proxy_.mapFromSource(index));
    }

    // Only painting and measurement see the display proxy. All interactions
    // retain the host's real index/model and the original delegate's behavior.
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option,
                          const QModelIndex &index) const override {
        return activeDelegate()->createEditor(parent, option, index);
    }
    void destroyEditor(QWidget *editor, const QModelIndex &index) const override {
        activeDelegate()->destroyEditor(editor, index);
    }
    void setEditorData(QWidget *editor, const QModelIndex &index) const override {
        activeDelegate()->setEditorData(editor, index);
    }
    void setModelData(QWidget *editor, QAbstractItemModel *model,
                      const QModelIndex &index) const override {
        activeDelegate()->setModelData(editor, model, index);
    }
    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option,
                              const QModelIndex &index) const override {
        activeDelegate()->updateEditorGeometry(editor, option, index);
    }
    bool editorEvent(QEvent *event, QAbstractItemModel *model,
                     const QStyleOptionViewItem &option,
                     const QModelIndex &index) override {
        return activeDelegate()->editorEvent(event, model, option, index);
    }
    bool helpEvent(QHelpEvent *event, QAbstractItemView *view,
                   const QStyleOptionViewItem &option,
                   const QModelIndex &index) override {
        return activeDelegate()->helpEvent(event, view, option, index);
    }

private:
    QAbstractItemDelegate *activeDelegate() const {
        return original_ ? original_.data() : &fallback_;
    }

    void ensureSourceModel(const QAbstractItemModel *model) const {
        if (proxy_.sourceModel() != model)
            proxy_.setSourceModel(const_cast<QAbstractItemModel *>(model));
    }

    QPointer<QAbstractItemDelegate> original_;
    mutable ComboPaintProxyModel proxy_;
    mutable QStyledItemDelegate fallback_;
};

static void installComboDelegate(QComboBox* combo) {
    auto* view = combo ? combo->view() : nullptr;
    if (!view || dynamic_cast<ComboPaintDelegate*>(view->itemDelegate())) return;
    QPointer<QAbstractItemView> viewGuard(view);
    auto* original = view->itemDelegate();
    if (!original) return;
    // Known Qt delegates can consume an identity proxy without private-model casts.
    const char* type = typeid(*original).name();
    if (typeid(*original) != typeid(QItemDelegate) &&
        typeid(*original) != typeid(QStyledItemDelegate) &&
        std::strcmp(type, "class QComboBoxDelegate") != 0 &&
        std::strcmp(type, "class QComboMenuDelegate") != 0) return;
    view->setItemDelegate(new ComboPaintDelegate(view, combo, original));
    if (viewGuard && viewGuard->viewport()) viewGuard->viewport()->update();
}

// Wrap only the view's genuinely default delegate. Custom Nuke delegates own
// their paint/editor logic and must remain installed. The stock delegate stays
// alive behind the wrapper, retaining its configured editor factory, editing
// callbacks, host signal connections and host-held pointer. Its editor event
// filter remains active; the wrapper never decides whether to commit.
static bool isDefaultItemDelegate(QAbstractItemView* view) {
    QAbstractItemDelegate* d = view->itemDelegate();
    // A subclass without Q_OBJECT inherits the base metaobject name. RTTI
    // distinguishes it without discarding its paint/editor behavior.
    return d && typeid(*d) == typeid(QStyledItemDelegate);
}

// Install only the display-layer delegate. Standard controls are handled by
// drawText hooks, leaving their text properties and sizeHint inputs untouched.
// Called on Show / Polish as controls appear, and when translation is enabled.
static void applyWidget(QWidget* w) {
    if (!w || !g_enabled) return;
    QPointer<QWidget> guard(w);
    if (auto* label = qobject_cast<QLabel*>(w)) {
        reserveRichMessageBoxHeight(label);
    }
    if (!guard) return;
    if (auto* view = qobject_cast<QAbstractItemView*>(w)) {
        // Install when the popup view is created or shown. Calling combo->view()
        // on every combobox at startup would eagerly create hidden popups.
        for (QWidget* owner = view->parentWidget(); owner; owner = owner->parentWidget()) {
            if (auto* combo = qobject_cast<QComboBox*>(owner)) {
                installComboDelegate(combo);
                break;
            }
        }
        if (guard && isDefaultItemDelegate(view)) {
            auto* original = view->itemDelegate();
            view->setItemDelegate(new ItemViewPaintDelegate(view, original));
        }
    }
}

// ---------------------------------------------------------------------------
// translatable-string test (used by manual text capture)
// ---------------------------------------------------------------------------
static bool isTranslatableString(const QString& s) {
    QString t = s.trimmed();
    if (t.isEmpty() || containsCjk(t)) return false;
    if (t.size() < 2) return false;
    if (t[0] == '<') return false;                 // HTML
    if (t.startsWith(QLatin1String("http://")) ||
        t.startsWith(QLatin1String("https://"))) return false;
    // numeric detection
    bool numeric = true;
    for (QChar c : t) {
        if (!(c.isDigit() || c == '.' || c == ',' || c == '%' || c == '-' ||
              c == '+' || c == 'e' || c == 'E' || c == ' ')) { numeric = false; break; }
    }
    return !numeric;
}

// ---------------------------------------------------------------------------
// Manual untranslated-text sniffer (Shift + `): walk the live UI read-only and
// append every English string not yet in the dictionary to the user's Desktop
// as <Desktop>\Nuke_untranslated_zh.json (sp-translation-v1, empty values). Each
// press only ADDS entries that aren't already there, never overwrites existing
// ones (so manually filled values survive). It runs only on the capture hotkey.
// ---------------------------------------------------------------------------
static void collectMenuActions(QMenu* menu, const std::function<void(const QString&)>& add,
                               QSet<QMenu*>& visited, int& budget) {
    if (!menu || budget <= 0 || visited.contains(menu) || visited.size() >= 1024) return;
    visited.insert(menu);
    for (QAction* a : menu->actions()) {
        if (budget <= 0) break;
        --budget;
        if (!a->text().isEmpty()) add(a->text());
        if (a->menu()) collectMenuActions(a->menu(), add, visited, budget);
    }
}

// Walk each item's model recursively so collapsed branches are searched too.
// This reads DisplayRole only; it does not expand nodes or mutate the control.
// Depth and cell budgets keep pathological or cyclic custom models bounded.
static void collectModelDeep(QAbstractItemModel* model,
                              const QModelIndex& parent,
                              const std::function<void(const QString&)>& add,
                              int depth, int& budget, int maxDepth = 64) {
    if (!model || depth > maxDepth || budget <= 0) return;
    // A custom model can synchronously remove its panel while serving data.
    // Do not dereference it again after any virtual call or capture callback.
    QPointer<QAbstractItemModel> safe(model);

    const int rows = model->rowCount(parent);
    if (!safe) return;
    const int columns = model->columnCount(parent);
    if (!safe) return;
    if (rows <= 0 || columns <= 0) return;

    for (int row = 0; row < rows && budget > 0; ++row) {
        const QModelIndex childParent = model->index(row, 0, parent);
        if (!safe) return;
        for (int column = 0; column < columns && budget > 0; ++column) {
            const QModelIndex child = model->index(row, column, parent);
            if (!safe) return;
            const QVariant value = child.data(Qt::DisplayRole);
            if (!safe) return;
            if (value.isValid()) add(value.toString());
            --budget;
            if (!safe) return;
        }
        if (childParent.isValid())
            collectModelDeep(model, childParent, add, depth + 1, budget, maxDepth);
        if (!safe) return;
    }
}

static void captureUntranslated() {
    std::map<std::string, std::string> pending;
    auto add = [&](const QString& s) {
        if (!isTranslatableString(s)) return;
        const std::string k = s.trimmed().toUtf8().toStdString();
        // The display lookup also accepts mnemonic, spacing and case variants.
        // Do not report a string as missing when the UI already translates it.
        if (k.empty() || !cachedTranslation(s).isEmpty()) return;
        pending.emplace(k, "");
    };
    const auto widgets = guardedObjects(QApplication::allWidgets());
    // Shared across all controls so deeply nested or very large models cannot
    // stall the GUI thread for an unbounded amount of time.
    int cellBudget = 20000;
    QSet<QMenu*> menusSeen;
    QSet<QAbstractItemModel*> modelsSeen;
    for (const auto& w : widgets) {
        if (!w) continue;
        if (auto* lbl = qobject_cast<QLabel*>(w)) add(labelSource(lbl));
        if (auto* btn = qobject_cast<QAbstractButton*>(w)) add(btn->text());
        // Capture the UI hint, never user-entered names, paths, email or passwords.
        if (auto* le = qobject_cast<QLineEdit*>(w)) add(le->placeholderText());
        if (auto* cb = qobject_cast<QComboBox*>(w)) {
            QPointer<QComboBox> safeCombo(cb);
            add(cb->currentText());
            // A custom combo model may destroy its owning panel while serving
            // DisplayRole. Check the weak reference before the next model call.
            for (int i = 0; safeCombo && cellBudget > 0; ++i, --cellBudget) {
                const int count = safeCombo->count();
                if (!safeCombo || i >= count) break;
                const QString itemText = safeCombo->itemText(i);
                if (!safeCombo) break;
                add(itemText);
            }
        }
        if (!w) continue;
        if (auto* tb = qobject_cast<QTabBar*>(w))
            for (int i = 0; i < tb->count() && cellBudget > 0; ++i, --cellBudget)
                add(tb->tabText(i));
        if (!w->toolTip().isEmpty()) add(w->toolTip());
        if (auto* menu = qobject_cast<QMenu*>(w))
            collectMenuActions(menu, add, menusSeen, cellBudget);
        if (auto* mb = qobject_cast<QMenuBar*>(w))
            for (QAction* a : mb->actions()) {
                if (cellBudget <= 0) break;
                --cellBudget;
                add(a->text());
                if (a->menu()) collectMenuActions(a->menu(), add, menusSeen, cellBudget);
            }
        if (auto* tb2 = qobject_cast<QToolBar*>(w))
            for (QAction* a : tb2->actions()) {
                if (cellBudget <= 0) break;
                --cellBudget;
                add(a->text());
            }
        if (auto* view = qobject_cast<QAbstractItemView*>(w)) {
            if (view->model() && cellBudget > 0 && !modelsSeen.contains(view->model())) {
                modelsSeen.insert(view->model());
                collectModelDeep(view->model(), QModelIndex(), add,
                                 0, cellBudget);
            }
        }
    }


    // Qt Quick panels do not expose their labels as QWidget children. Capture
    // visible display text only, never TextInput/TextEdit user-entered content.
    std::vector<QPointer<QQuickItem>> quickItems;
    QSet<QQuickWindow*> quickWindows;
    for (const auto& widget : widgets) {
        if (auto* quick = qobject_cast<QQuickWidget*>(widget)) {
            quickItems.push_back(quick->rootObject());
            quickWindows.insert(quick->quickWindow());
        }
    }
    for (const auto& window : guardedObjects(QGuiApplication::allWindows())) {
        if (auto* quick = qobject_cast<QQuickWindow*>(window))
            if (!quickWindows.contains(quick)) quickItems.push_back(quick->contentItem());
    }
    while (!quickItems.empty() && cellBudget > 0) {
        QPointer<QQuickItem> item = quickItems.back();
        quickItems.pop_back();
        if (!item || !item->isVisible()) continue;
        --cellBudget;
        if (item->inherits("QQuickText")) {
            add(item->property("text").toString());
        }
        for (QQuickItem* child : item->childItems()) quickItems.push_back(child);
    }

    // Save to the user's Desktop so it is easy to find.
    wchar_t desktop[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, 0, desktop)) ||
        !desktop[0])
        return;
    const std::wstring path =
        std::wstring(desktop) + L"\\Nuke_untranslated_zh.json";

    // Load whatever was captured on a previous press so we only ADD new keys
    // and never clobber existing ones (including any values already filled in).
    std::map<std::string, std::string> merged;
    QString saveError;
    bool fileExists = false;
    {
        QFile f(QString::fromStdWString(path));
        fileExists = f.exists();
        if (fileExists && !f.open(QIODevice::ReadOnly)) {
            saveError = f.errorString();
        } else if (f.isOpen() && f.size() > 32 * 1024 * 1024) {
            saveError = QStringLiteral("已有采集文件超过 32 MiB，已保留原文件，请先分拆。");
        } else if (f.isOpen()) {
            QJsonParseError err{};
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
            if (err.error == QJsonParseError::NoError && doc.isObject() &&
                doc.object().value(QLatin1String("translations")).isObject()) {
                const QJsonObject tr = doc.object()
                                           .value(QLatin1String("translations"))
                                           .toObject();
                for (auto it = tr.constBegin(); it != tr.constEnd(); ++it) {
                    if (!it.value().isString()) {
                        saveError = QStringLiteral("已有采集文件包含非文本译文，已保留原文件。");
                        break;
                    }
                    merged[it.key().toStdString()] = it.value().toString().toStdString();
                }
            } else saveError = QStringLiteral("已有采集文件格式无效，已保留原文件，请先备份并修复。");
        }
    }
    int added = 0;
    for (const auto& kv : pending) {
        if (merged.emplace(kv.first, "").second) ++added;
    }
    // Write only when there are new entries; an empty first capture does not
    // claim to have saved a file that does not exist.
    if (added > 0 && saveError.isEmpty()) {
        std::string json = "{\n  \"schema\": \"sp-translation-v1\",\n"
                           "  \"id\": \"nuke-untranslated\",\n"
                           "  \"language\": \"zh-CN\",\n"
                           "  \"description\": \"Shift+` 增量采集的未翻译词条（待填写）\",\n"
                           "  \"translations\": {\n";
        bool first = true;
        for (const auto& kv : merged) {
            if (!first) json += ",\n";
            json += "    \"" + jsonEscape(kv.first) + "\": \"" + jsonEscape(kv.second) + "\"";
            first = false;
        }
        json += "\n  }\n}\n";
        QSaveFile output(QString::fromStdWString(path));
        if (!output.open(QIODevice::WriteOnly) ||
            output.write(json.data(), static_cast<qint64>(json.size())) != static_cast<qint64>(json.size()) ||
            !output.commit()) saveError = output.errorString();
    }
    // Defer the pop-up until after this shortcut event is fully processed, so
    // a modal dialog is never shown from inside the event filter.
    const int         addedCount = added;
    const int         totalCount = static_cast<int>(merged.size());
    const std::wstring savedPath = path;
    QTimer::singleShot(0, QApplication::instance(), [addedCount, totalCount, savedPath, saveError, fileExists]() {
        if (!saveError.isEmpty()) {
            QMessageBox::warning(nullptr, QStringLiteral("采集保存失败"), saveError);
            return;
        }
        const QString summary = QStringLiteral("已捕获 ") + QString::number(addedCount) +
            QStringLiteral(" 条（共 ") + QString::number(totalCount) + QStringLiteral(" 条）。");
        QMessageBox::information(nullptr, QStringLiteral("未翻译词条"),
            (addedCount > 0 || fileExists)
                ? summary + QStringLiteral("\n词典位置：\n") + QString::fromStdWString(savedPath)
                : summary + QStringLiteral("\n当前界面没有可采集的新词条，未生成文件。"));
    });
}

// Form labels can be left-aligned by Qt while their English caption nearly
// fills the slot. A shorter Chinese caption would then drift away from the
// adjacent value field. Keep only the painted glyph run's right edge at the
// source caption's right edge; the QLabel alignment and source stay intact.
static QRect fieldLabelPaintRect(const QLabel* label, QRect rect, int& flags,
                                 const QString& source, const QString& display) {
    if (!label || label->wordWrap() || source.contains(QLatin1Char('\n')) ||
        display.contains(QLatin1Char('\n')) ||
        !source.trimmed().endsWith(QLatin1Char(':')) ||
        (label->alignment() & Qt::AlignHorizontal_Mask) != Qt::AlignLeft)
        return rect;
    NukeFontMetricsHooks::RawMeasurementScope rawMetrics;
    const QFontMetrics metrics(label->font());
    const int sourceWidth = metrics.horizontalAdvance(source);
    const int displayWidth = metrics.horizontalAdvance(display);
    if (sourceWidth > rect.width() || displayWidth >= sourceWidth) return rect;
    // Align ink, not only advances: a CJK fallback font can reserve several
    // pixels after its last visible glyph. Preserve the English ink edge even
    // when that bearing differs from the label's Latin font.
    const int sourceTrailing = sourceWidth - metrics.boundingRect(source).right();
    const int displayTrailing = displayWidth - metrics.boundingRect(display).right();
    const int bearingCorrection = qBound(-metrics.height(),
        displayTrailing - sourceTrailing, metrics.height());
    rect.setWidth(qMax(1, sourceWidth + bearingCorrection));
    flags &= ~static_cast<int>(Qt::AlignHorizontal_Mask);
    flags |= Qt::AlignRight;
    return rect;
}

// An action-by-action menu rebuild can send hundreds of events before Qt gets
// back to the event loop. A full width scan for each event is quadratic.
// Show still measures synchronously, before Qt lays out the visible popup.
static QSet<QWidget*> g_pendingMenuWidthRefreshes;
static QSet<QWidget*> g_pendingComboPopupWidthRefreshes;
static QSet<QWidget*> g_widthRefreshLifetimes;
static QSet<QWidget*> g_activeComboPopupWidthRefreshes;
// A native FontChange must clear the control's size cache before a fallback
// records its available text area. refreshLayouts measures once after dispatch.
static bool g_refreshingTextSizeCaches = false;

static void trackWidthLifetime(QWidget* widget) {
    if (g_widthRefreshLifetimes.contains(widget)) return;
    g_widthRefreshLifetimes.insert(widget);
    QMenu* menu = qobject_cast<QMenu*>(widget);
    QObject::connect(widget, &QObject::destroyed, QApplication::instance(),
        [widget, menu] {
            g_widthRefreshLifetimes.remove(widget);
            g_controlWidths.remove(widget);
            g_richTextHeights.remove(widget);
            g_comboPopupWidths.remove(widget);
            if (menu) g_menuWidths.remove(menu);
            g_pendingMenuWidthRefreshes.remove(widget);
            g_pendingComboPopupWidthRefreshes.remove(widget);
            g_activeComboPopupWidthRefreshes.remove(widget);
        });
}

static bool isComboPopup(const QWidget* widget) {
    return widget && std::strcmp(widget->metaObject()->className(),
                                 "QComboBoxPrivateContainer") == 0;
}

static void refreshComboPopupWidthNow(QWidget* popup);

static void queueMenuWidthRefresh(QWidget* widget) {
    if (!widget || g_pendingMenuWidthRefreshes.contains(widget)) return;
    trackWidthLifetime(widget);
    g_pendingMenuWidthRefreshes.insert(widget);
    QPointer<QWidget> safe(widget);
    QTimer::singleShot(0, QApplication::instance(), [safe] {
        if (!safe || !g_pendingMenuWidthRefreshes.remove(safe.data())) return;
        syncMenuDisplayWidths(safe.data());
    });
}

static void queueComboPopupWidthRefresh(QWidget* popup) {
    if (!popup || g_activeComboPopupWidthRefreshes.contains(popup) ||
        g_pendingComboPopupWidthRefreshes.contains(popup)) return;
    trackWidthLifetime(popup);
    g_pendingComboPopupWidthRefreshes.insert(popup);
    QPointer<QWidget> safe(popup);
    QTimer::singleShot(0, QApplication::instance(), [safe] {
        if (!safe || !g_pendingComboPopupWidthRefreshes.remove(safe.data())) return;
        refreshComboPopupWidthNow(safe.data());
    });
}

struct ComboPopupObserver {
    QPointer<QComboBox> combo;
    QPointer<QAbstractItemModel> model;
    QMetaObject::Connection indexConnection;
    QVector<QMetaObject::Connection> modelConnections;
};
static QHash<QWidget*, ComboPopupObserver> g_comboPopupObservers;

static void observeComboPopupModel(QWidget* popup) {
    if (!isComboPopup(popup)) return;
    QComboBox* combo = nullptr;
    for (QWidget* parent = popup->parentWidget(); parent && !combo;
         parent = parent->parentWidget()) combo = qobject_cast<QComboBox*>(parent);
    if (!combo) return;
    QAbstractItemModel* model = combo->model();
    auto found = g_comboPopupObservers.find(popup);
    if (found == g_comboPopupObservers.end()) {
        found = g_comboPopupObservers.insert(popup, {});
        QObject::connect(popup, &QObject::destroyed, QApplication::instance(),
            [popup] { g_comboPopupObservers.remove(popup); });
    }
    ComboPopupObserver& observer = found.value();
    if (observer.combo != combo) {
        QObject::disconnect(observer.indexConnection);
        observer.combo = combo;
        QPointer<QWidget> safe(popup);
        observer.indexConnection = QObject::connect(combo,
            QOverload<int>::of(&QComboBox::currentIndexChanged), popup,
            [safe](int) {
                if (safe && (safe->isVisible() ||
                             g_comboPopupWidths.contains(safe.data())))
                    queueComboPopupWidthRefresh(safe.data());
            });
    }
    if (observer.model == model) return;
    for (const auto& connection : observer.modelConnections)
        QObject::disconnect(connection);
    observer.modelConnections.clear();
    observer.model = model;
    if (!model) return;
    QPointer<QWidget> safe(popup);
    auto changed = [safe] {
        // A dismissed popup may retain the width reserved for its previous
        // items. Refresh that state too, while untouched hidden popups wait
        // for Show so bulk model construction remains cheap.
        if (safe && (safe->isVisible() ||
                     g_comboPopupWidths.contains(safe.data())))
            queueComboPopupWidthRefresh(safe.data());
    };
    observer.modelConnections.append(QObject::connect(model,
        &QAbstractItemModel::dataChanged, popup, changed));
    observer.modelConnections.append(QObject::connect(model,
        &QAbstractItemModel::rowsInserted, popup, changed));
    observer.modelConnections.append(QObject::connect(model,
        &QAbstractItemModel::rowsRemoved, popup, changed));
    observer.modelConnections.append(QObject::connect(model,
        &QAbstractItemModel::rowsMoved, popup, changed));
    observer.modelConnections.append(QObject::connect(model,
        &QAbstractItemModel::modelReset, popup, changed));
    observer.modelConnections.append(QObject::connect(model,
        &QAbstractItemModel::layoutChanged, popup, changed));
}

static void refreshComboPopupWidthNow(QWidget* popup) {
    if (!isComboPopup(popup) || g_activeComboPopupWidthRefreshes.contains(popup)) return;
    trackWidthLifetime(popup);
    g_pendingComboPopupWidthRefreshes.remove(popup);
    g_activeComboPopupWidthRefreshes.insert(popup);
    QPointer<QWidget> safe(popup);
    observeComboPopupModel(popup);
    if (safe) syncComboPopupWidth(safe.data());
    g_activeComboPopupWidthRefreshes.remove(popup);
}

// QLabel, QAbstractButton and QGroupBox have no text-changed signal. A host
// may update their source without causing a Resize or Polish, leaving our old
// minimum width in place. Paint is the next reliable event for those controls;
// only controls with an active reservation need a source comparison.
static void refreshReservedControlWidthOnSourceChange(QWidget* widget) {
    if (g_controlWidths.isEmpty() && g_richTextHeights.isEmpty()) return;
    const auto height = g_richTextHeights.constFind(widget);
    if (height != g_richTextHeights.constEnd()) {
        if (auto* label = qobject_cast<QLabel*>(widget);
            label && label->text() != height->source)
            syncRichTextWidgetHeight(label);
    }
    const auto state = g_controlWidths.constFind(widget);
    if (state == g_controlWidths.constEnd()) return;
    if (auto* label = qobject_cast<QLabel*>(widget)) {
        if (label->text() != state->source) syncLabelDisplayWidth(label);
    } else if (auto* button = qobject_cast<QAbstractButton*>(widget)) {
        if (button->text() != state->source) {
            if (auto* tool = qobject_cast<QToolButton*>(button)) {
                if (tool->toolButtonStyle() == Qt::ToolButtonIconOnly) {
                    syncControlDisplayWidth(button, {}, 0);
                    return;
                }
            }
            syncButtonDisplayWidth(button);
        }
    } else if (auto* combo = qobject_cast<QComboBox*>(widget)) {
        if (combo->currentText() != state->source || combo->isEditable()) {
            if (combo->isEditable()) syncControlDisplayWidth(combo, {}, 0);
            else syncComboDisplayWidth(combo);
        }
    } else if (auto* edit = qobject_cast<QLineEdit*>(widget)) {
        const QString source = edit->text().isEmpty() ? edit->placeholderText() : QString();
        if (source != state->source || edit->echoMode() != QLineEdit::Normal) {
            if (edit->echoMode() != QLineEdit::Normal)
                syncControlDisplayWidth(edit, {}, 0);
            else syncLineEditDisplayWidth(edit);
        }
    } else if (auto* group = qobject_cast<QGroupBox*>(widget)) {
        if (group->title() != state->source) syncGroupBoxDisplayWidth(group);
    }
}

class TranslatorFilter : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject* object, QEvent* event) override {
        // Native cache refresh may synchronously polish or resize children;
        // measure only after that entire event dispatch has completed.
        const bool nativeSizeRefresh = g_refreshingTextSizeCaches;
        if (event->type() == QEvent::Show ||
            event->type() == QEvent::WindowTitleChange ||
            event->type() == QEvent::WinIdChange) {
            if (auto* widget = qobject_cast<QWidget*>(object))
                queueNativeTitleRefresh(widget);
        }
        if (event->type() == QEvent::Show || event->type() == QEvent::Polish ||
            event->type() == QEvent::Resize || event->type() == QEvent::WinIdChange) {
            if (auto* widget = qobject_cast<QWidget*>(object)) registerDagPaintDevice(widget);
        }
        if (!nativeSizeRefresh && (event->type() == QEvent::Show ||
            event->type() == QEvent::Polish || event->type() == QEvent::Resize ||
            event->type() == QEvent::FontChange)) {
            QPointer<QObject> lifetime(object);
            if (auto* widget = qobject_cast<QWidget*>(object)) {
                if (isComboPopup(widget)) {
                    if (event->type() == QEvent::Show || event->type() == QEvent::FontChange)
                        refreshComboPopupWidthNow(widget);
                    else queueComboPopupWidthRefresh(widget);
                }
            }
            if (!lifetime) return true;
            if (auto* label = qobject_cast<QLabel*>(object)) syncLabelDisplayWidth(label);
            if (!lifetime) return true;
            if (auto* button = qobject_cast<QAbstractButton*>(object)) syncButtonDisplayWidth(button);
            if (!lifetime) return true;
            if (auto* combo = qobject_cast<QComboBox*>(object)) syncComboDisplayWidth(combo);
            if (!lifetime) return true;
            if (auto* edit = qobject_cast<QLineEdit*>(object)) syncLineEditDisplayWidth(edit);
            if (!lifetime) return true;
            if (auto* group = qobject_cast<QGroupBox*>(object)) syncGroupBoxDisplayWidth(group);
            if (!lifetime) return true;
        }
        if (!nativeSizeRefresh && (event->type() == QEvent::Show || event->type() == QEvent::Polish ||
            event->type() == QEvent::ActionAdded || event->type() == QEvent::ActionChanged ||
            event->type() == QEvent::ActionRemoved || event->type() == QEvent::FontChange)) {
            if (auto* menu = qobject_cast<QMenu*>(object)) {
                QPointer<QMenu> lifetime(menu);
                if (event->type() == QEvent::Show || event->type() == QEvent::FontChange) {
                    g_pendingMenuWidthRefreshes.remove(menu);
                    syncMenuDisplayWidths(menu);
                } else {
                    queueMenuWidthRefresh(menu);
                }
                if (!lifetime) return true;
            }
        }
        if (g_enabled && event->type() == QEvent::ToolTip) {
            auto* widget = qobject_cast<QWidget*>(object);
            if (widget) {
                // The host may choose a tooltip in its event handler instead
                // of using QWidget::toolTip(). Observe the displayed text only
                // after that handler runs, without changing its source property.
                const QPoint globalPos = static_cast<QHelpEvent*>(event)->globalPos();
                const QString before = QToolTip::text();
                QPointer<QWidget> safe(widget);
                const quint64 request = ++tooltipRequest_;
                QTimer::singleShot(0, this, [this, safe, globalPos, before, request] {
                    if (!g_enabled || !safe || request != tooltipRequest_) return;
                    const QString shown = QToolTip::text();
                    if (shown.isEmpty() ||
                        (shown == before && safe->toolTip().isEmpty())) return;
                    const QString display = translated(shown);
                    if (!display.isEmpty() && display != shown)
                        QToolTip::showText(globalPos, display, safe,
                            safe->rect(), safe->toolTipDuration());
                });
            }
        }
        // Lifecycle handling stays active in English mode. Late/recreated
        // panels and menu bars must retain their observer and toggle controls.
        if (event->type() == QEvent::Show) {
            QPointer<QObject> eventTarget(object);
            if (qobject_cast<QWidget*>(object)) queueModuleHookRefresh();
            if (qobject_cast<QMenuBar*>(object)) installAuthorLink();
            if (!eventTarget) return true;
        }
        if ((event->type() == QEvent::ActionAdded || event->type() == QEvent::ActionRemoved) &&
            qobject_cast<QMenuBar*>(object)) {
            static bool queued = false;
            if (!queued) {
                queued = true;
                QTimer::singleShot(0, QApplication::instance(), [] {
                    queued = false;
                    installAuthorLink();
                });
            }
        }
        if (event->type() == QEvent::Paint) {
            if (auto* widget = qobject_cast<QWidget*>(object)) {
                QPointer<QWidget> eventTarget(widget);
                refreshReservedControlWidthOnSourceChange(widget);
                if (!eventTarget) return true;
            }
        }
        // QLabel may use QTextLayout or a cached display path that bypasses
        // exported QPainter::drawText. Paint reviewed source labels directly,
        // leaving QLabel::text() and host-owned knob data untouched.
        if (g_enabled && event->type() == QEvent::Paint) {
            auto* label = qobject_cast<QLabel*>(object);
            const bool directLabelPaint = canPaintLabelDirectly(label);
            if (directLabelPaint && paintRichLabel(label)) return true;
            if (directLabelPaint &&
                label->text().trimmed().size() >= 2 &&
                !isElidingLabel(label) &&
                label->textFormat() != Qt::RichText &&
                !label->text().contains(QLatin1Char('<'))) {
                const QString text = translated(label->text());
                if (!text.isEmpty()) {
                    QPainter painter(label);
                    QStyleOption option;
                    option.initFrom(label);
                    label->style()->drawPrimitive(QStyle::PE_Widget, &option, &painter, label);
                    const int margin = label->margin();
                    QRect rect = label->contentsRect().adjusted(margin, margin, -margin, -margin);
                    int flags = static_cast<int>(label->alignment());
                    const int indent = label->indent();
                    if (indent > 0) {
                        if (flags & Qt::AlignLeft) rect.adjust(indent, 0, 0, 0);
                        else if (flags & Qt::AlignRight) rect.adjust(0, 0, -indent, 0);
                        if (flags & Qt::AlignTop) rect.adjust(0, indent, 0, 0);
                        else if (flags & Qt::AlignBottom) rect.adjust(0, 0, 0, -indent);
                    }
                    if (label->wordWrap()) flags |= Qt::TextWordWrap;
                    rect = fieldLabelPaintRect(label, rect, flags, label->text(), text);
                    label->style()->drawItemText(&painter, rect, flags,
                        label->palette(), label->isEnabled(), text, label->foregroundRole());
                    recordPaintAudit(label->text(), text);
#ifdef NUKE_LOCALIZER_PROBE_BUILD
                    ++g_labelPaintHits[label->text()];
#endif
                    return true;
                }
            }
        }
        // Reserve the configured key before Qt dispatches a host QAction
        // shortcut. Applies to every configured key, including F1-F24.
        // KeyPress alone runs too late in that case.
        if (!g_hotkeyDlgOpen && event->type() == QEvent::ShortcutOverride) {
            auto* key = static_cast<QKeyEvent*>(event);
            const bool captureKey = (key->key() == Qt::Key_AsciiTilde ||
                key->key() == Qt::Key_QuoteLeft) && key->modifiers() == Qt::ShiftModifier;
            if (captureKey || (key->key() == g_toggleKey && key->modifiers() == Qt::NoModifier)) {
                key->accept();
                return true;
            }
        }
        if (event->type() == QEvent::KeyPress) {
            auto* ke = static_cast<QKeyEvent*>(event);
            // While the rebind dialog is open, it owns the keyboard to capture a
            // new hotkey. Never toggle / sniff in that window.
            if (g_hotkeyDlgOpen) return false;
            // Shift + ` (the key that also yields ~) dumps untranslated text.
            // The reported key is Key_AsciiTilde (~) on most layouts, or
            // Key_QuoteLeft (`) where the shift doesn't remap it: accept both.
            const bool isTildeKey = ke->key() == Qt::Key_AsciiTilde ||
                                    ke->key() == Qt::Key_QuoteLeft;
            if (isTildeKey && ke->modifiers() == Qt::ShiftModifier) {
                if (!ke->isAutoRepeat()) captureUntranslated();
                return true;
            }
            if (ke->key() == g_toggleKey && ke->modifiers() == Qt::NoModifier) {
                if (!ke->isAutoRepeat()) toggleTranslation();
                return true;
            }
            return false;
        }
        if (!g_enabled) return false;
        if (event->type() == QEvent::Show || event->type() == QEvent::Polish) {
            if (auto* w = qobject_cast<QWidget*>(object)) {
                // These two widgets were already handled above. In particular,
                // a Polish must not turn a queued width refresh into a second
                // full scan during incremental menu or popup construction.
                if (qobject_cast<QMenu*>(w) || isComboPopup(w)) return false;
                QPointer<QWidget> eventTarget(w);
                applyWidget(w);
                // Do not dispatch the host event after a translation callback
                // deletes its receiver. Only lifecycle events need this guard.
                return !eventTarget;
            }
        }
        return false;
    }
private:
    quint64 tooltipRequest_ = 0;
};

// ---------------------------------------------------------------------------
// QPainter::drawText IAT hook (custom-painted text) -- mirrors Substance.
// ---------------------------------------------------------------------------
typedef void(__fastcall* DrawPoint)(QPainter*, const QPoint&, const QString&);
typedef void(__fastcall* DrawPointF)(QPainter*, const QPointF&, const QString&);
typedef void(__fastcall* DrawRect)(QPainter*, const QRect&, int, const QString&, QRect*);
typedef void(__fastcall* DrawRectFOption)(QPainter*, const QRectF&, const QString&, const QTextOption&);
typedef void(__fastcall* DrawRectFAlign)(QPainter*, const QRectF&, int, const QString&, QRectF*);
typedef void(__fastcall* DrawXY)(QPainter*, int, int, const QString&);
typedef void(__fastcall* DrawXYWH)(QPainter*, int, int, int, int, int, const QString&, QRect*);
typedef void(__fastcall* DrawPointF2)(QPainter*, const QPointF&, const QString&, int, int);

static DrawPoint     g_drawPoint     = nullptr;
static DrawPointF    g_drawPointF    = nullptr;
static DrawRect      g_drawRect      = nullptr;
static DrawRectFOption g_drawRectFOption = nullptr;
static DrawRectFAlign g_drawRectFAlign = nullptr;
static DrawXY        g_drawXY        = nullptr;
static DrawXYWH      g_drawXYWH      = nullptr;
static DrawPointF2   g_drawPointF2   = nullptr;

static QString translateElidedUncached(const QString& text) {
    if (!g_enabled || text.size() > 5000) return {};
    QString base = text;
    base.chop(text.endsWith(QChar(0x2026)) ? 1 : 3);
    base = base.trimmed();
    if (base.size() < 2) return {};
    const std::string low = base.toCaseFolded().toUtf8().toStdString();
    auto it = std::lower_bound(
        g_sortedKeys.begin(), g_sortedKeys.end(), low,
        [](const auto& entry, const std::string& value) { return entry.first < value; });
    const std::string* result = nullptr;
    for (; it != g_sortedKeys.end(); ++it) {
        if (it->first.compare(0, low.size(), low) != 0) break;
        const auto candidate = g_translations.find(it->second);
        if (candidate == g_translations.end()) continue;
        if (result && *result != candidate->second) return {};
        result = &candidate->second;
    }
    return result ? QString::fromUtf8(result->c_str()) : QString();
}

static bool isPaintTextCandidate(const QString& text) {
    if (text.size() <= 1) return false;
    bool allValue = true;
    bool hasCjk = false;
    bool hasLatin = false;
    for (QChar c : text) {
        const ushort u = c.unicode();
        if ((u >= 0x3400 && u <= 0x9FFF) || (u >= 0xF900 && u <= 0xFAFF))
            hasCjk = true;
        if ((u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z')) hasLatin = true;
        if (c.isDigit() || c == QLatin1Char('.') || c == QLatin1Char(',') ||
            c == QLatin1Char('%') || c == QLatin1Char('-') ||
            c == QLatin1Char('+') || c == QLatin1Char('e') ||
            c == QLatin1Char('E') || c == QLatin1Char(' ')) continue;
        allValue = false;
    }
    // Reviewed English messages can contain a Chinese filename. The lookup
    // rejects unrelated mixed text after exact/template matching, so translated
    // output still cannot be translated twice.
    return !allValue && (!hasCjk || hasLatin);
}

// QPainter can also draw into QImage/QPixmap buffers that the host may later
// export. Only a QWidget paint device is guaranteed to be UI display output.
static bool isUiPainter(const QPainter* painter) {
    return painter && painter->isActive() &&
        (dynamic_cast<QWidget*>(painter->device()) != nullptr || isDagPainter(painter));
}

// The Viewer creates Furnace analysis warnings as text-only QImages while
// painting its visible GL surface. Admit reviewed messages only when
// the current GL window lies inside a visible Viewer panel. General QImages
// remain untouched, including rendered frames and exported pixels.
static bool isViewerWarningImagePainter(const QPainter* painter) {
    if (!onGuiThread() || !painter || !painter->isActive() ||
        !dynamic_cast<const QImage*>(painter->device())) return false;
    const QOpenGLContext* context = QOpenGLContext::currentContext();
    const QWindow* surface = context ? dynamic_cast<const QWindow*>(context->surface()) : nullptr;
    if (!surface || !surface->isVisible() ||
        qstrcmp(surface->metaObject()->className(), "Foundry::UI::GLWindow") != 0) return false;
    const QRect surfaceRect(surface->mapToGlobal(QPoint(0, 0)), surface->size());
    for (QWidget* widget : QApplication::allWidgets()) {
        if (!widget || !widget->isVisible() || !widget->inherits("Viewer_Window")) continue;
        const QRect viewerRect(widget->mapToGlobal(QPoint(0, 0)), widget->size());
        if (viewerRect.contains(surfaceRect)) return true;
    }
    return false;
}

static bool isViewerWarningPainter(const QPainter* painter, const QString& source) {
    return g_viewerOverlaySources.contains(source) && isViewerWarningImagePainter(painter);
}

static bool isDisplayPainter(const QPainter* painter, const QString& source) {
    return isUiPainter(painter) || isViewerWarningPainter(painter, source);
}

// Furnace Viewer warnings can be painted either into a temporary QImage or
// directly onto a visible UI paint device. Both paths need a CJK-capable font:
// the host's Latin UI font falls back to a tiny bitmap face with missing-looking
// strokes. QFontMetrics::elidedText can hand an already translated warning to
// QPainter, so recognize that exact reviewed output on a visible Viewer image
// too. Save/restore leaves subsequent drawing and data untouched.
class ViewerWarningFont final {
public:
    ViewerWarningFont(QPainter* painter, const QString& source, const QString& translation)
        : painter_(painter &&
                   ((!translation.isEmpty() && g_viewerOverlaySources.contains(source)) ||
                    (g_viewerOverlayTranslations.contains(source) &&
                     isViewerWarningImagePainter(painter))) ? painter : nullptr) {
        if (!painter_) return;
        painter_->save();
        QFont font = painter_->font();
        font.setFamily(QStringLiteral("Microsoft YaHei UI"));
        font.setStyleStrategy(static_cast<QFont::StyleStrategy>(
            QFont::PreferOutline | QFont::PreferAntialias));
        painter_->setFont(font);
        painter_->setRenderHint(QPainter::TextAntialiasing, true);
    }
    ~ViewerWarningFont() { if (painter_) painter_->restore(); }

    QPoint fitPoint(QPoint anchor, const QString& text) const {
        if (!painter_) return anchor;
        const auto* image = dynamic_cast<const QImage*>(painter_->device());
        return image ? NukeViewerWarningLayout::fit(*painter_, *image, anchor, text) : anchor;
    }

private:
    QPainter* painter_;
};

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
static thread_local NukeViewerWarningUpload::GlMasks g_viewerWarningMasks;
static NukeViewerWarningUpload::GlMasks::Upload g_viewerTexImage = nullptr;
static NukeViewerWarningUpload::GlMasks::Draw g_viewerDrawArrays = nullptr;
#ifdef NUKE_LOCALIZER_PROBE_BUILD
static int g_viewerUploadPatchCount = 0;
static int g_viewerGuardDrawCount = 0;
static int g_viewerMasksRemembered = 0;
#endif

static QWindow* currentViewerWarningSurface() {
    if (!onGuiThread() || !g_enabled) return nullptr;
    auto* context = QOpenGLContext::currentContext();
    auto* surface = context ? dynamic_cast<QWindow*>(context->surface()) : nullptr;
    if (!surface || !surface->isVisible() ||
        qstrcmp(surface->metaObject()->className(), "Foundry::UI::GLWindow") != 0) return nullptr;
    const QRect bounds(surface->mapToGlobal(QPoint()), surface->size());
    for (QWidget* widget : QApplication::allWidgets())
        if (widget->isVisible() && widget->inherits("Viewer_Window") &&
            QRect(widget->mapToGlobal(QPoint()), widget->size()).contains(bounds)) return surface;
    return nullptr;
}

static void APIENTRY hookedViewerTexImage(GLenum target, GLint level, GLint internal,
    GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void* bytes) {
    try {
        if (onGuiThread() && g_viewerWarningMasks.hasWork(GetTickCount64())) {
            if (QWindow* surface = currentViewerWarningSurface())
                g_viewerWarningMasks.uploaded(QOpenGLContext::currentContext(), surface, target, level,
                    internal, width, height, border, format, type, bytes, GetTickCount64());
            else g_viewerWarningMasks.clear();
        }
    } catch (...) { g_viewerWarningMasks.clear(); }
    if (g_viewerTexImage) g_viewerTexImage(target, level, internal, width, height, border, format, type, bytes);
}

static void APIENTRY hookedViewerDrawArrays(GLenum mode, GLint first, GLsizei count) {
    bool drawIssued = false;
    try {
        if (onGuiThread() && g_viewerWarningMasks.hasWork(GetTickCount64()) && g_viewerWarningMasks.hasTextures()) {
            if (QWindow* surface = currentViewerWarningSurface()) {
                if (g_viewerWarningMasks.draw(QOpenGLContext::currentContext(), surface, mode, first, count,
                    GetTickCount64(), g_viewerTexImage, g_viewerDrawArrays, drawIssued)) {
#ifdef NUKE_LOCALIZER_PROBE_BUILD
                    ++g_viewerGuardDrawCount;
#endif
                    return;
                }
            } else g_viewerWarningMasks.clear();
        }
    } catch (...) { g_viewerWarningMasks.clear(); }
    if (!drawIssued && g_viewerDrawArrays) g_viewerDrawArrays(mode, first, count);
}
#endif

static void clearViewerWarningMasks() {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    g_viewerWarningMasks.clear();
#endif
}

#ifdef NUKE_LOCALIZER_PROBE_BUILD
struct PaintDeviceProbeEntry {
    QString source;
    QString candidate;
    QString device;
    QString widgetClass;
    QString deviceRtti;
    QString api;
    QString surface;
    QString surfaceWidget;
    QString surfaceWindowClasses;
    QString surfaceObjectClasses;
    quintptr surfaceId = 0;
    quintptr deviceAddress = 0;
    int deviceType = 0;
    bool allowed = false;
    int drawRectWidth = -1;
    int translatedPixelWidth = 0;
    int sourcePixelWidth = 0;
    int imageWidth = 0;
    int imageHeight = 0;
    qreal imageDevicePixelRatio = 0;
    QString fontFamily;
    int fontPixelSize = 0;
    qreal fontPointSize = 0;
    bool textAntialiasing = false;
    int count = 0;
};
static QHash<QString, PaintDeviceProbeEntry> g_paintDeviceProbe;
static void observePaintDevice(const QPainter* painter, const QString& source,
                               const char* api, int rectWidth) {
    if (qEnvironmentVariable("NUKE_CHINESE_NODE_PROBE") != QLatin1String("1") ||
        !painter || !painter->isActive() || source.size() < 3 || source.size() > 128 ||
        containsCjk(source) || g_paintDeviceProbe.size() >= 5000) return;
    const QString candidate = translatedUncached(source);
    if (candidate.isEmpty()) return;
    const QPaintDevice* device = painter->device();
    const QWidget* widget = dynamic_cast<const QWidget*>(device);
    const QString deviceName = widget ? QStringLiteral("QWidget") :
        dynamic_cast<const QImage*>(device) ? QStringLiteral("QImage") :
        dynamic_cast<const QPixmap*>(device) ? QStringLiteral("QPixmap") :
        QStringLiteral("other");
    const QOpenGLContext* context = QOpenGLContext::currentContext();
    const QSurface* surface = context ? context->surface() : nullptr;
    QString surfaceName;
    QString surfaceWidgetName;
    QString surfaceClasses;
    QString objectClasses;
    quintptr surfaceId = 0;
    if (auto* window = dynamic_cast<const QWindow*>(surface)) {
        surfaceName = QStringLiteral("QWindow:") + window->title();
        surfaceId = window->winId();
        if (QWidget* associated = QWidget::find(window->winId()))
            surfaceWidgetName = QString::fromLatin1(associated->metaObject()->className());
        for (const QWindow* ancestor = window; ancestor; ancestor = ancestor->parent()) {
            if (!surfaceClasses.isEmpty()) surfaceClasses += QLatin1Char('/');
            surfaceClasses += QString::fromLatin1(ancestor->metaObject()->className());
            if (QWidget* associated = QWidget::find(ancestor->winId())) {
                if (!surfaceWidgetName.isEmpty()) surfaceWidgetName += QLatin1Char('/');
                surfaceWidgetName += QString::fromLatin1(associated->metaObject()->className());
            }
        }
        for (const QObject* ancestor = window; ancestor; ancestor = ancestor->QObject::parent()) {
            if (!objectClasses.isEmpty()) objectClasses += QLatin1Char('/');
            objectClasses += QString::fromLatin1(ancestor->metaObject()->className());
        }
    } else if (surface)
        surfaceName = QStringLiteral("offscreen/other");
    const QString key = source + QChar(0x1f) + deviceName + QChar(0x1f) +
        (widget ? QString::fromLatin1(widget->metaObject()->className()) : QString()) +
        QChar(0x1f) + QString::fromLatin1(api);
    auto& row = g_paintDeviceProbe[key];
    if (row.count++ == 0) {
        row.source = source;
        row.candidate = candidate;
        row.device = deviceName;
        row.widgetClass = widget ? QString::fromLatin1(widget->metaObject()->className()) : QString();
        row.deviceRtti = QString::fromLatin1(typeid(*device).name());
        row.deviceType = device->devType();
        row.api = QString::fromLatin1(api);
        row.surface = surfaceName;
        row.surfaceWidget = surfaceWidgetName;
        row.surfaceWindowClasses = surfaceClasses;
        row.surfaceObjectClasses = objectClasses;
        row.surfaceId = surfaceId;
        row.deviceAddress = reinterpret_cast<quintptr>(device);
        row.translatedPixelWidth = QFontMetrics(painter->font()).horizontalAdvance(candidate);
        row.sourcePixelWidth = QFontMetrics(painter->font()).horizontalAdvance(source);
        if (const auto* image = dynamic_cast<const QImage*>(device)) {
            row.imageWidth = image->width();
            row.imageHeight = image->height();
            row.imageDevicePixelRatio = image->devicePixelRatio();
            row.fontFamily = painter->font().family();
            row.fontPixelSize = painter->font().pixelSize();
            row.fontPointSize = painter->font().pointSizeF();
            row.textAntialiasing = painter->testRenderHint(QPainter::TextAntialiasing);
        }
    }
    row.allowed = row.allowed || isDisplayPainter(painter, source);
    if (rectWidth >= 0 && (row.drawRectWidth < 0 || rectWidth < row.drawRectWidth))
        row.drawRectWidth = rectWidth;
}
static void savePaintDeviceProbe() {
    if (qEnvironmentVariable("NUKE_CHINESE_NODE_PROBE") != QLatin1String("1")) return;
    QJsonArray rows;
    for (auto it = g_paintDeviceProbe.cbegin(); it != g_paintDeviceProbe.cend(); ++it)
        rows.append(QJsonObject{{"source", it->source}, {"candidate", it->candidate},
            {"device", it->device}, {"widget_class", it->widgetClass},
            {"device_rtti", it->deviceRtti}, {"device_type", it->deviceType},
            {"api", it->api}, {"surface", it->surface},
            {"surface_widget", it->surfaceWidget},
            {"surface_classes", it->surfaceWindowClasses},
            {"surface_object_classes", it->surfaceObjectClasses},
            {"surface_id", QString::number(it->surfaceId)},
            {"device_address", QString::number(it->deviceAddress)},
            {"allowed", it->allowed},
            {"applied_count", g_paintTranslationHits.value(it->source)},
            {"draw_rect_width", it->drawRectWidth},
            {"translated_pixel_width", it->translatedPixelWidth},
            {"source_pixel_width", it->sourcePixelWidth},
            {"image_width", it->imageWidth},
            {"image_height", it->imageHeight},
            {"image_device_pixel_ratio", it->imageDevicePixelRatio},
            {"font_family", it->fontFamily},
            {"font_pixel_size", it->fontPixelSize},
            {"font_point_size", it->fontPointSize},
            {"text_antialiasing", it->textAntialiasing},
            {"count", it->count}});
    QSaveFile output(g_plugInDir + QStringLiteral("/../extraction/node_devices.json"));
    if (output.open(QIODevice::WriteOnly)) {
        QJsonArray dagPoints;
        for (auto it = g_dagPointSamples.cbegin(); it != g_dagPointSamples.cend(); ++it)
            dagPoints.append(it.value());
        QJsonArray metricCalls;
        for (auto it = g_metricProbeCalls.cbegin(); it != g_metricProbeCalls.cend(); ++it) {
            const int separator = it.key().indexOf(QChar(0x1f));
            metricCalls.append(QJsonObject{{"operation", it.key().left(separator)},
                {"source", it.key().mid(separator + 1)}, {"count", it.value()}});
        }
        QJsonObject report{{"rows", rows}, {"dag_points", dagPoints}, {"metrics_calls", metricCalls}};
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        report.insert("viewer_upload_iat_slots", g_viewerUploadPatchCount);
        report.insert("viewer_guard_draws", g_viewerGuardDrawCount);
        report.insert("viewer_masks_remembered", g_viewerMasksRemembered);
        report.insert("viewer_upload_stage", g_viewerWarningMasks.uploadStage);
        report.insert("viewer_draw_stage", g_viewerWarningMasks.drawStage);
#endif
        output.write(QJsonDocument(report).toJson());
        output.commit();
    }
}
#endif

static QString translatePaint(QPainter* painter, const QString& text,
                              const char* api = "drawText", int rectWidth = -1) {
    if (!onGuiThread()) return {};
#ifdef NUKE_LOCALIZER_PROBE_BUILD
    observePaintDevice(painter, text, api, rectWidth);
#else
    (void)api;
    (void)rectWidth;
#endif
    if (painter && !isDisplayPainter(painter, text)) return {};
    if (!g_enabled || !isPaintTextCandidate(text)) return {};
    // Cheap reject for values that can never be UI text (numbers, tiny tokens),
    // so the expensive QLabel recovery + fuzzy-normalization path is not hit on
    // every draw (the paint hook runs for every drawText in the whole app).
    // Recover the FULL source from the painted control (Substance approach):
    // an elided QLabel draws "Mater…" but keeps "Material" in its tooltip /
    // property, so translating the elided fragment misses. Read the complete
    // source from the widget being painted and translate that instead. This is
    // what the delegate does for item views (full DisplayRole) and what the
    // graph/elided-label paths do via the owning property / tooltip.
    if (QWidget* dev = (painter ? dynamic_cast<QWidget*>(painter->device()) : nullptr)) {
        if (auto* lbl = qobject_cast<QLabel*>(dev)) {
            const QString full = labelSource(lbl);
            if (!full.isEmpty() && full != text) {
                const QString fullTr = translated(full);
                if (!fullTr.isEmpty()) return fullTr;
            }
        }
    }
    const bool asciiEllipsis = text.endsWith(QLatin1String("..."));
    const bool elided = text.endsWith(QChar(0x2026)) || asciiEllipsis;
    // A clipped label is not a misspelling. Exact ellipsis entries remain
    // valid. ASCII ellipsis can also belong to a complete reviewed template
    // such as Studio's Save Project As (%1)...; use only anchored template
    // matching here, never the fuzzy label path for an elided fragment.
    QString tr;
    if (elided) {
        QString key = text.trimmed();
        tr = dictionaryExact(key);
        if (tr.isEmpty() && asciiEllipsis) {
            key.remove(QLatin1Char('&'));
            tr = g_templates.translate(key);
        }
    } else {
        tr = translated(text);
    }
    if (!tr.isEmpty()) return tr;
    // Elided-text recovery: Qt elides by keeping the head and appending "…", so
    // a collapsed label passes "Mater…" to drawText, which never matches the
    // full key "Material". Find the dictionary key that begins with the elided
    // head only if all matches agree, so an ambiguous fragment never picks an
    // unrelated term. Uses the sorted key table for O(log N + matches) instead of a
    // full scan, so it stays cheap on every paint.
    if (elided) {
        // Do not cache the QLabel recovery above: identical fragments can
        // belong to different controls whose complete source text differs.
        auto& cache = translationCache().elided;
        if (const QString* result = cache.object(text)) return *result;
        const QString result = translateElidedUncached(text);
        cacheResult(cache, text, result);
        return result;
    }
    return {};
}

struct MenuLinkHover {
    QPointer<QMenuBar> bar;
    QPointer<QAction> action;
    bool backgroundPending = false;
};
static MenuLinkHover g_menuLinkHover;

static QColor menuLinkHoverColor(const QPalette& palette) {
    // A subdued blue on the host's own menu background, including light themes.
    const QColor base = palette.color(QPalette::Window);
    return QColor((base.red() * 3 + 102) / 4,
                  (base.green() * 3 + 170) / 4,
                  (base.blue() * 3 + 255) / 4);
}

static void paintMenuLinkHover(QPainter* painter, const QString& text) {
    if (!g_menuLinkHover.backgroundPending || !g_menuLinkHover.bar ||
        !g_menuLinkHover.action || painter->device() != g_menuLinkHover.bar.data() ||
        text != g_menuLinkHover.action->text()) return;
    g_menuLinkHover.backgroundPending = false;
    // Fill once, before the first text pass. Filling again before the foreground
    // would erase Foundry's shadow; filling on every pass also causes flicker.
    painter->save();
    // A host style can draw each item's text in locally translated coordinates.
    // actionGeometry remains in widget coordinates; retain device/DPI mapping.
    painter->setWorldTransform(QTransform());
    painter->fillRect(g_menuLinkHover.bar->actionGeometry(g_menuLinkHover.action),
                     menuLinkHoverColor(g_menuLinkHover.bar->palette()));
    painter->restore();
}

// Host style sheets may bypass drawItemText. Add our hover background and tint
// only native foreground pens, restoring the original pen after every draw.
class PluginLabelPen final {
    QPainter* painter_ = nullptr;
    QPen previous_;
public:
    PluginLabelPen(QPainter* painter, const QString& text) {
#ifdef NUKE_LOCALIZER_PROBE_BUILD
        if (onGuiThread() && painter && (text == QStringLiteral("中/英") ||
            text == QStringLiteral("Bilibili 神说要凑数汉化") ||
            text == QStringLiteral("中英切换快捷键"))) {
            static QJsonArray passes;
            if (passes.size() < 80) {
                auto* widget = dynamic_cast<QWidget*>(painter->device());
                const QColor pen = painter->pen().color();
                passes.append(QJsonObject{{"text", text}, {"color", pen.name()},
                    {"alpha", pen.alpha()}, {"widget", widget ? widget->metaObject()->className() : ""},
                    {"object", widget ? widget->objectName() : QString()},
                    {"enabled", widget ? widget->isEnabled() : true}});
                QFile output(g_plugInDir + QStringLiteral("/../extraction/paint_passes.json"));
                if (output.open(QIODevice::WriteOnly)) output.write(QJsonDocument(passes).toJson());
            }
        }
#endif
        if (!onGuiThread() || !isUiPainter(painter) || (text != QStringLiteral("中/英") &&
            text != QStringLiteral("Bilibili 神说要凑数汉化"))) return;
        paintMenuLinkHover(painter, text);
        previous_ = painter->pen();
        if (previous_.brush().style() != Qt::SolidPattern) return;
        auto* widget = dynamic_cast<QWidget*>(painter->device());
        const QPalette palette = widget ? widget->palette() : QApplication::palette();
        const QRgb ink = previous_.color().rgb();
        bool foreground = false;
        for (auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
            // Foundry paints a dark, offset shadow before its foreground.
            // Recoloring both passes produces two solid blue glyphs. Preserve
            // decoration pens and tint only a native text-role color.
            if (ink == palette.color(group, QPalette::Shadow).rgb() ||
                ink == palette.color(group, QPalette::Dark).rgb()) return;
            for (auto role : {QPalette::WindowText, QPalette::Text,
                              QPalette::ButtonText, QPalette::HighlightedText})
                foreground |= ink == palette.color(group, role).rgb();
        }
        if (!foreground) return;
        painter_ = painter;
        QPen blue = previous_;
        blue.setColor(QColor(0x66, 0xAA, 0xFF, previous_.color().alpha()));
        painter->setPen(blue);
    }
    ~PluginLabelPen() { if (painter_) painter_->setPen(previous_); }
};

// A final paint fallback for host-constrained text controls. Menus and tabs
// use native translated metrics and never shrink their font here.
class TranslatedControlFont final {
    QPainter* painter_ = nullptr;
    QFont original_;
public:
    TranslatedControlFont(QPainter* painter, const QString& source,
                      const QString& display, int availableWidth) {
        if (!painter || availableWidth <= 0 || !isUiPainter(painter)) return;
        QWidget* control = dynamic_cast<QWidget*>(painter->device());
        if (!control || (!qobject_cast<QComboBox*>(control) &&
            !qobject_cast<QAbstractButton*>(control) &&
            !qobject_cast<QLabel*>(control))) return;
        original_ = painter->font();
        if (display.isEmpty() || display == source) return;
        const int displayWidth = QFontMetrics(painter->font()).horizontalAdvance(display);
        if (displayWidth <= availableWidth) return;
        QFont fitted = painter->font();
        const int originalPixels = QFontInfo(fitted).pixelSize();
        if (originalPixels <= 0) return;
        const int minimumPixels = qMax(8, originalPixels * 3 / 4);
        for (int pixels = originalPixels - 1; pixels >= minimumPixels; --pixels) {
            fitted.setPixelSize(pixels);
            if (QFontMetrics(fitted).horizontalAdvance(display) <= availableWidth) {
                painter_ = painter;
                painter_->setFont(fitted);
                return;
            }
        }
    }
    ~TranslatedControlFont() { if (painter_) painter_->setFont(original_); }
};

#ifdef NUKE_LOCALIZER_PROBE_BUILD
static void observeDagPoint(const QPainter* painter, const QString& source,
                            const QString& translatedText, const QPointF& input,
                            qreal offset, const char* api) {
    if (qEnvironmentVariable("NUKE_CHINESE_NODE_PROBE") != QLatin1String("1") ||
        !isDagPainter(painter) || source.size() > 128 || g_dagPointSamples.size() >= 5000)
        return;
    NukeFontMetricsHooks::RawMeasurementScope raw;
    const QString display = translatedText.isEmpty() ? source : translatedText;
    const QFontMetricsF metrics(painter->font());
    const QPointF final = input + QPointF(offset, 0);
    const QRectF glyphs(final.x(), final.y() - metrics.ascent(),
        metrics.horizontalAdvance(display), metrics.height());
    const QRectF deviceGlyphs = painter->worldTransform().mapRect(glyphs);
    const QString key = source + QChar(0x1f) + QString::fromLatin1(api) +
        (g_enabled ? QStringLiteral("/zh") : QStringLiteral("/en"));
    g_dagPointSamples.insert(key, QJsonObject{
        {"source", source}, {"display", display}, {"enabled", g_enabled.load()},
        {"api", QString::fromLatin1(api)}, {"input_x", input.x()}, {"input_y", input.y()},
        {"offset", offset}, {"final_x", final.x()}, {"final_y", final.y()},
        {"source_width", metrics.horizontalAdvance(source)},
        {"display_width", metrics.horizontalAdvance(display)},
        {"font_pixels", QFontInfo(painter->font()).pixelSize()},
        {"device_left", deviceGlyphs.left()}, {"device_top", deviceGlyphs.top()},
        {"device_width", deviceGlyphs.width()}, {"device_height", deviceGlyphs.height()},
        {"scale_x", painter->worldTransform().m11()},
        {"scale_y", painter->worldTransform().m22()}});
}
#endif

static void hookedDrawPoint(QPainter* p, const QPoint& pt, const QString& t) {
    PluginLabelPen color(p, t);
    QString tr = translatePaint(p, t, "drawPoint");
    ViewerWarningFont warningFont(p, t, tr);
#ifdef NUKE_LOCALIZER_PROBE_BUILD
    observeDagPoint(p, t, tr, pt, 0, "drawPoint");
#endif
    if (isUiPainter(p)) recordPaintAudit(t, tr);
    if (g_drawPoint) g_drawPoint(p, pt, tr.isEmpty() ? t : tr);
}
static void hookedDrawPointF(QPainter* p, const QPointF& pt, const QString& t) {
    PluginLabelPen color(p, t);
    QString tr = translatePaint(p, t, "drawPointF");
    ViewerWarningFont warningFont(p, t, tr);
#ifdef NUKE_LOCALIZER_PROBE_BUILD
    observeDagPoint(p, t, tr, pt, 0, "drawPointF");
#endif
    if (isUiPainter(p)) recordPaintAudit(t, tr);
    if (g_drawPointF) g_drawPointF(p, pt, tr.isEmpty() ? t : tr);
}
static void hookedDrawRect(QPainter* p, const QRect& r, int f, const QString& t, QRect* br) {
    PluginLabelPen color(p, t);
    QString tr = translatePaint(p, t, "drawText", r.width());
    ViewerWarningFont warningFont(p, t, tr);
    TranslatedControlFont fitted(p, t, tr, r.width());
    if (isUiPainter(p)) recordPaintAudit(t, tr);
    if (g_drawRect) g_drawRect(p, r, f, tr.isEmpty() ? t : tr, br);
}
static void hookedDrawRectFOption(QPainter* p, const QRectF& r, const QString& t, const QTextOption& o) {
    PluginLabelPen color(p, t);
    QString tr = translatePaint(p, t, "drawText", static_cast<int>(r.width()));
    ViewerWarningFont warningFont(p, t, tr);
    TranslatedControlFont fitted(p, t, tr, static_cast<int>(r.width()));
    if (isUiPainter(p)) recordPaintAudit(t, tr);
    if (g_drawRectFOption) g_drawRectFOption(p, r, tr.isEmpty() ? t : tr, o);
}
static void hookedDrawRectFAlign(QPainter* p, const QRectF& r, int f, const QString& t, QRectF* br) {
    PluginLabelPen color(p, t);
    QString tr = translatePaint(p, t, "drawText", static_cast<int>(r.width()));
    ViewerWarningFont warningFont(p, t, tr);
    TranslatedControlFont fitted(p, t, tr, static_cast<int>(r.width()));
    if (isUiPainter(p)) recordPaintAudit(t, tr);
    if (g_drawRectFAlign) g_drawRectFAlign(p, r, f, tr.isEmpty() ? t : tr, br);
}
static void hookedDrawXY(QPainter* p, int x, int y, const QString& t) {
    PluginLabelPen color(p, t);
    QString tr = translatePaint(p, t, "drawXY");
    ViewerWarningFont warningFont(p, t, tr);
    const QPoint position = warningFont.fitPoint(QPoint(x, y), tr.isEmpty() ? t : tr);
    if (isDisplayPainter(p, t)) recordPaintAudit(t, tr);
    if (g_drawXY) g_drawXY(p, position.x(), position.y(), tr.isEmpty() ? t : tr);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    if (g_enabled && (g_viewerOverlaySources.contains(t) || g_viewerOverlayTranslations.contains(t)) &&
        isViewerWarningImagePainter(p)) {
        auto* context = QOpenGLContext::currentContext();
        auto* surface = dynamic_cast<QWindow*>(context->surface());
        try {
            if (surface && std::abs(surface->devicePixelRatio() - 1.5) < 0.001) {
                const bool remembered = g_viewerWarningMasks.pending.remember(context, surface,
                    *static_cast<const QImage*>(p->device()), GetTickCount64());
#ifdef NUKE_LOCALIZER_PROBE_BUILD
                if (remembered) ++g_viewerMasksRemembered;
#else
                (void)remembered;
#endif
            }
        } catch (...) { g_viewerWarningMasks.clear(); }
    }
#endif
}
static void hookedDrawXYWH(QPainter* p, int x, int y, int w, int h, int f, const QString& t, QRect* br) {
    PluginLabelPen color(p, t);
    QString tr = translatePaint(p, t, "drawText", w);
    ViewerWarningFont warningFont(p, t, tr);
    TranslatedControlFont fitted(p, t, tr, w);
    if (isUiPainter(p)) recordPaintAudit(t, tr);
    if (g_drawXYWH) g_drawXYWH(p, x, y, w, h, f, tr.isEmpty() ? t : tr, br);
}
static void hookedDrawPointF2(QPainter* p, const QPointF& pt, const QString& t, int f, int d) {
    PluginLabelPen color(p, t);
    QString tr = translatePaint(p, t, "drawPointF2");
    ViewerWarningFont warningFont(p, t, tr);
    if (isUiPainter(p)) recordPaintAudit(t, tr);
    if (g_drawPointF2) g_drawPointF2(p, pt, tr.isEmpty() ? t : tr, f, d);
}

// Patch every import slot in `module` that points at `original`.
class LoadedModuleReference final {
public:
    explicit LoadedModuleReference(const void* address) {
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            reinterpret_cast<LPCWSTR>(address), &module_);
    }
    ~LoadedModuleReference() { if (module_) FreeLibrary(module_); }
    LoadedModuleReference(const LoadedModuleReference&) = delete;
    LoadedModuleReference& operator=(const LoadedModuleReference&) = delete;
    HMODULE get() const { return module_; }
private:
    HMODULE module_ = nullptr;
};

// Inspect each IAT once, looking up drawing and UI measurement targets.
// The original address comparison remains atomic, so another patcher cannot
// make us overwrite an import that changed during inspection.
static void patchModuleImports(HMODULE module, size_t imageSize,
                               const std::unordered_map<void*, void*>& replacements,
                               bool viewerImports = false) {
    if (!module || imageSize < sizeof(IMAGE_DOS_HEADER)) return;
    auto* base = reinterpret_cast<unsigned char*>(module);
    const auto inImage = [imageSize](size_t rva, size_t size) {
        return rva <= imageSize && size <= imageSize - rva;
    };
    const auto imageString = [&](size_t rva) -> const char* {
        if (!inImage(rva, 1)) return nullptr;
        const char* value = reinterpret_cast<const char*>(base + rva);
        return std::memchr(value, 0, imageSize - rva) ? value : nullptr;
    };
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 ||
        !inImage(static_cast<size_t>(dos->e_lfanew), sizeof(IMAGE_NT_HEADERS))) return;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return;
    const auto directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!directory.VirtualAddress || directory.Size < sizeof(IMAGE_IMPORT_DESCRIPTOR) ||
        !inImage(directory.VirtualAddress, directory.Size)) return;
    for (size_t offset = 0; offset <= directory.Size - sizeof(IMAGE_IMPORT_DESCRIPTOR);
         offset += sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
        auto* desc = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + directory.VirtualAddress + offset);
        if (!desc->Name) break;
        const char* moduleName = imageString(desc->Name);
        // Every target in this layer belongs to QtGui. Skip unrelated import
        // tables before walking thousands of OS/plugin functions on each Show
        // batch.
        const bool qtImports = moduleName && _stricmp(moduleName, kGuiImportModule) == 0;
        const bool glImports = viewerImports && moduleName && _stricmp(moduleName, "OPENGL32.dll") == 0;
        if (!qtImports && !glImports)
            continue;
        if (!desc->FirstThunk || !inImage(desc->FirstThunk, sizeof(IMAGE_THUNK_DATA))) continue;
        auto* thunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + desc->FirstThunk);
        const size_t count = (imageSize - desc->FirstThunk) / sizeof(IMAGE_THUNK_DATA);
        for (size_t i = 0; i < count && thunk[i].u1.Function; ++i) {
            void** slot = reinterpret_cast<void**>(&thunk[i].u1.Function);
            void* original = *slot;
            void* replacement = nullptr;
            if (qtImports) {
                const auto found = replacements.find(original);
                if (found != replacements.end()) replacement = found->second;
            }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            if (glImports && original == reinterpret_cast<void*>(g_viewerTexImage))
                replacement = reinterpret_cast<void*>(&hookedViewerTexImage);
            if (glImports && original == reinterpret_cast<void*>(g_viewerDrawArrays))
                replacement = reinterpret_cast<void*>(&hookedViewerDrawArrays);
#endif
            if (!replacement) continue;
            DWORD old = 0;
            if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) continue;
            void* replaced = InterlockedCompareExchangePointer(reinterpret_cast<PVOID volatile*>(slot), replacement, original);
#if defined(NUKE_LOCALIZER_PROBE_BUILD) && QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            if (glImports && replaced == original) ++g_viewerUploadPatchCount;
#else
            (void)replaced;
#endif
            DWORD ignored = 0;
            VirtualProtect(slot, sizeof(void*), old, &ignored);
        }
    }
}

struct ModuleImportIdentity {
    size_t imageSize = 0;
    std::wstring path;
};
static std::unordered_map<HMODULE, ModuleImportIdentity> g_inspectedModuleImports;
static ULONGLONG g_lastFullModuleImportScan = 0;
static constexpr ULONGLONG kModuleImportRecheckMs = 60000;
#ifdef NUKE_LOCALIZER_MODULE_CACHE_TEST
static size_t g_moduleImportScanCount = 0;
#endif

static bool sameModuleIdentity(const ModuleImportIdentity& left,
                               const ModuleImportIdentity& right) {
    return left.imageSize == right.imageSize &&
        _wcsicmp(left.path.c_str(), right.path.c_str()) == 0;
}

// Widths used by Qt widgets and Nuke's UI are display geometry. Keep rendering,
// file exporters and the general PySide QtGui API outside this import layer;
// they may measure text for an output image rather than a widget.
static bool isFontMetricsDisplayModule(const MODULEENTRY32W& module) {
    if (_wcsicmp(module.szModule, kWidgetsModule) == 0 ||
        _wcsicmp(module.szModule, L"UI.dll") == 0 ||
        _wcsicmp(module.szModule, L"NukeStudio.dll") == 0 ||
        ((_wcsnicmp(module.szModule, L"nuke-", 5) == 0 ||
          _wcsnicmp(module.szModule, L"studio-", 7) == 0) &&
         std::wcslen(module.szModule) > 4 &&
         _wcsicmp(module.szModule + std::wcslen(module.szModule) - 4, L".dll") == 0) ||
        module.hModule == GetModuleHandleW(nullptr)) return true;
#ifdef NUKE_LOCALIZER_MODULE_CACHE_TEST
    if (_wcsicmp(module.szModule, L"metrics_client.dll") == 0) return true;
#endif
    return false;
}

// A Show batch still enumerates modules to discover late-loaded plug-ins, but
// only new/replaced modules need the much larger IAT walk. Forget unloaded
// modules after each snapshot. A periodic full pass also catches a DLL that
// unloads and reloads at the same base/path between two snapshots.
static void patchLoadedModuleImports(bool forceFullScan) {
    struct Symbol { void* original; void* replacement; };
    std::unordered_map<void*, void*> replacements;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    if (!g_viewerTexImage) {
        if (HMODULE gl = GetModuleHandleW(L"opengl32.dll")) {
            g_viewerTexImage = reinterpret_cast<NukeViewerWarningUpload::GlMasks::Upload>(GetProcAddress(gl, "glTexImage2D"));
            g_viewerDrawArrays = reinterpret_cast<NukeViewerWarningUpload::GlMasks::Draw>(GetProcAddress(gl, "glDrawArrays"));
        }
    }
#endif
    replacements.reserve(8);
    if (g_hooksInstalled) {
        const Symbol symbols[] = {
            {(void*)g_drawPoint, (void*)&hookedDrawPoint},
            {(void*)g_drawPointF, (void*)&hookedDrawPointF},
            {(void*)g_drawRect, (void*)&hookedDrawRect},
            {(void*)g_drawRectFOption, (void*)&hookedDrawRectFOption},
            {(void*)g_drawRectFAlign, (void*)&hookedDrawRectFAlign},
            {(void*)g_drawXY, (void*)&hookedDrawXY},
            {(void*)g_drawXYWH, (void*)&hookedDrawXYWH},
            {(void*)g_drawPointF2, (void*)&hookedDrawPointF2},
        };
        for (const auto& symbol : symbols)
            if (symbol.original) replacements.emplace(symbol.original, symbol.replacement);
    }
    auto uiReplacements = replacements;
    uiReplacements.insert(g_fontMetricReplacements.begin(), g_fontMetricReplacements.end());
    if (uiReplacements.empty()) return;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, GetCurrentProcessId());
    if (snapshot == INVALID_HANDLE_VALUE) return;
    const ULONGLONG now = GetTickCount64();
    const bool recheck = forceFullScan || !g_lastFullModuleImportScan ||
        now - g_lastFullModuleImportScan >= kModuleImportRecheckMs;
    MODULEENTRY32W module{};
    module.dwSize = sizeof(module);
    if (Module32FirstW(snapshot, &module)) {
        std::unordered_map<HMODULE, ModuleImportIdentity> inspected;
        inspected.reserve(g_inspectedModuleImports.size() + 8);
        do {
            // Drawing can originate in host/plugins. Measurement replacements
            // are separately selected for modules responsible for UI layout.
            if (_wcsnicmp(module.szModule, kHookDllPrefix, wcslen(kHookDllPrefix)) == 0 ||
                _wcsicmp(module.szModule, kCoreModule) == 0) continue;
            HMODULE base = reinterpret_cast<HMODULE>(module.modBaseAddr);
            if (base == g_selfModule) continue;
            ModuleImportIdentity identity{module.modBaseSize, module.szExePath};
            const auto previous = g_inspectedModuleImports.find(base);
            if (!recheck && previous != g_inspectedModuleImports.end() &&
                sameModuleIdentity(previous->second, identity)) {
                inspected.emplace(base, std::move(identity));
                continue;
            }
            LoadedModuleReference reference(module.modBaseAddr);
            if (auto handle = reference.get()) {
                patchModuleImports(handle, module.modBaseSize,
                    isFontMetricsDisplayModule(module) ? uiReplacements : replacements,
                    _wcsicmp(module.szModule, L"UI.dll") == 0);
#ifdef NUKE_LOCALIZER_MODULE_CACHE_TEST
                ++g_moduleImportScanCount;
#endif
                inspected.emplace(base, std::move(identity));
            }
        } while (Module32NextW(snapshot, &module));
        g_inspectedModuleImports.swap(inspected);
        if (recheck) g_lastFullModuleImportScan = now;
    }
    CloseHandle(snapshot);
}

static void installDrawTextHooks() {
    if (g_hooksInstalled) return;
    HMODULE qtGui = GetModuleHandleW(kGuiModule);
    if (!qtGui) return;
    g_drawPoint = (DrawPoint)GetProcAddress(qtGui,
        "?drawText@QPainter@@QEAAXAEBVQPoint@@AEBVQString@@@Z");
    g_drawPointF = (DrawPointF)GetProcAddress(qtGui,
        "?drawText@QPainter@@QEAAXAEBVQPointF@@AEBVQString@@@Z");
    g_drawRect = (DrawRect)GetProcAddress(qtGui,
        "?drawText@QPainter@@QEAAXAEBVQRect@@HAEBVQString@@PEAV2@@Z");
    g_drawRectFOption = (DrawRectFOption)GetProcAddress(qtGui,
        "?drawText@QPainter@@QEAAXAEBVQRectF@@AEBVQString@@AEBVQTextOption@@@Z");
    g_drawRectFAlign = (DrawRectFAlign)GetProcAddress(qtGui,
        "?drawText@QPainter@@QEAAXAEBVQRectF@@HAEBVQString@@PEAV2@@Z");
    g_drawXY = (DrawXY)GetProcAddress(qtGui,
        "?drawText@QPainter@@QEAAXHHAEBVQString@@@Z");
    g_drawXYWH = (DrawXYWH)GetProcAddress(qtGui,
        "?drawText@QPainter@@QEAAXHHHHHAEBVQString@@PEAVQRect@@@Z");
    g_drawPointF2 = (DrawPointF2)GetProcAddress(qtGui,
        "?drawText@QPainter@@QEAAXAEBVQPointF@@AEBVQString@@HH@Z");
    NukeFontMetricsHooks::configure(&translated, &onGuiThread, &cachedNoteSizeTranslation);
#ifdef NUKE_LOCALIZER_PROBE_BUILD
    NukeFontMetricsHooks::setObserver(&observeMetricText);
#endif
    const size_t metricExports = NukeFontMetricsHooks::appendReplacements(
        qtGui, g_fontMetricReplacements, true);
    const size_t expectedMetrics = NukeFontMetricsHooks::expectedExportCount(true);
    if (metricExports != expectedMetrics) {
        const QString diagnostic = QStringLiteral("NukeChinese: font metrics exports %1/%2\n")
            .arg(static_cast<qulonglong>(metricExports)).arg(static_cast<qulonglong>(expectedMetrics));
        OutputDebugStringW(reinterpret_cast<LPCWSTR>(diagnostic.utf16()));
    }
    g_hooksInstalled = true;
    patchLoadedModuleImports();
}

// ---------------------------------------------------------------------------
// GUI-thread worker: waits for QApplication, then installs the engine.
// ---------------------------------------------------------------------------
static const QString kAuthorUrl = QStringLiteral("https://space.bilibili.com/281243426?spm_id_from=333.1007.0.0");


static void repaintAll(const WidgetSnapshot& widgets) {
    for (const auto& w : widgets) {
        if (w && w->isVisible()) w->update();
    }
    // The dock / central content can finish re-laying-out on a deferred
    // LayoutRequest *after* this toggle returns, which would leave the panels
    // showing the previous frame.  Repaint again on the next loop iteration so
    // the custom / docked controls redraw at the settled Chinese/English width.
    static bool queued = false;
    if (queued || QCoreApplication::closingDown()) return;
    queued = true;
    QTimer::singleShot(0, QApplication::instance(), [] {
        queued = false;
        for (const auto& w : guardedObjects(QApplication::allWidgets()))
            if (w && w->isVisible()) w->update();
    });
}

static void refreshLayouts(const WidgetSnapshot& widgets, bool visibleOnly) {
    for (const auto& w : widgets) {
        if (!w) continue;
        // These Qt controls cache text sizes. Refresh their native layout after
        // a language change without replacing styles, text, actions or QFont.
        if (qobject_cast<QMenuBar*>(w) || qobject_cast<QTabBar*>(w) ||
            qobject_cast<QMenu*>(w) || qobject_cast<QLabel*>(w) ||
            qobject_cast<QAbstractButton*>(w) || qobject_cast<QComboBox*>(w) ||
            qobject_cast<QLineEdit*>(w) || qobject_cast<QGroupBox*>(w) ||
            qobject_cast<QAbstractItemView*>(w)) {
            QEvent changed(QEvent::FontChange);
            {
                QScopedValueRollback<bool> refreshing(g_refreshingTextSizeCaches, true);
                QCoreApplication::sendEvent(w.data(), &changed);
            }
            if (!w) continue;
        }
        if (auto* menu = qobject_cast<QMenu*>(w.data())) syncMenuDisplayWidths(menu);
        syncComboPopupWidth(w.data());
        if (auto* label = qobject_cast<QLabel*>(w.data())) syncLabelDisplayWidth(label);
        if (auto* button = qobject_cast<QAbstractButton*>(w.data())) syncButtonDisplayWidth(button);
        if (auto* combo = qobject_cast<QComboBox*>(w.data())) syncComboDisplayWidth(combo);
        if (auto* edit = qobject_cast<QLineEdit*>(w.data())) syncLineEditDisplayWidth(edit);
        if (auto* group = qobject_cast<QGroupBox*>(w.data())) syncGroupBoxDisplayWidth(group);
        if (!w) continue;
        if (visibleOnly && !w->isVisible()) continue;
        // Menus have already refreshed their own action geometry above.
        if (qobject_cast<QMenuBar*>(w) || qobject_cast<QMenu*>(w))
            continue;
        if (w) w->updateGeometry();
        if (w && w->layout()) w->layout()->invalidate();
    }
}


static QPointer<QAction> g_langAction;
static QPointer<QAction> g_authorAction;
static QPointer<QMenuBar> g_authorLinkBar;   // kept for the hotkey-dialog parent

static void openHotkeyDialog() {
    static QPointer<ToggleHotkeyDialog> g_hotkeyDlg;
    if (g_hotkeyDlg) {
        // A hidden dialog may still have a deferred delete pending. Do not
        // create a second one whose shared state the old destructor can clear.
        if (g_hotkeyDlg->isVisible()) {
            g_hotkeyDlg->raise();
            g_hotkeyDlg->activateWindow();
        }
        return;
    }
    QWidget* parent = g_authorLinkBar ? g_authorLinkBar->window() : nullptr;
    auto* dlg = new ToggleHotkeyDialog(parent, g_toggleKey, g_hotkeyDlgOpen,
        ChineseHotkeyConfig::path(QStringLiteral("NukeChinese")));
    // Keep the shared dialog's compact layout and scoped styling.
    g_hotkeyDlg = dlg;
    g_hotkeyDlgOpen = true;
    QObject::connect(dlg, &QObject::destroyed, [] {
        g_hotkeyDlg = nullptr;
        g_hotkeyDlgOpen = false;
    });
    dlg->show(); dlg->raise();
}

class LangMouseFilter : public QObject {
    static QAction* linkAt(QMenuBar* bar, const QPoint& position) {
        QAction* action = bar->actionAt(position);
        return action && action->isEnabled() && action->isVisible() &&
            (action == g_langAction || action == g_authorAction) ? action : nullptr;
    }
    static void updateHover(QMenuBar* bar, QAction* action) {
        if (g_menuLinkHover.bar == bar && g_menuLinkHover.action == action) return;
        QPointer<QMenuBar> barGuard(bar);
        QPointer<QAction> actionGuard(action);
        const auto oldBar = g_menuLinkHover.bar;
        if (oldBar && g_menuLinkHover.action)
            oldBar->update(oldBar->actionGeometry(g_menuLinkHover.action));
        if (oldBar && oldBar != bar) oldBar->unsetCursor();
        if (!barGuard) return;
        g_menuLinkHover.bar = barGuard;
        g_menuLinkHover.action = actionGuard;
        g_menuLinkHover.backgroundPending = false;
        if (actionGuard) {
            bar->setCursor(Qt::PointingHandCursor);
            // CursorChange is synchronous; host filters can destroy the bar
            // or the hovered action before setCursor returns.
            if (barGuard && actionGuard) bar->update(bar->actionGeometry(actionGuard));
            else if (barGuard) bar->unsetCursor();
        } else {
            bar->unsetCursor();
        }
    }
public:
    explicit LangMouseFilter(QObject* p) : QObject(p) {}
    bool eventFilter(QObject* obj, QEvent* ev) override {
        auto* mb = qobject_cast<QMenuBar*>(obj);
        if (!mb) return false;
        if (ev->type() == QEvent::MouseMove) {
            QPointer<QMenuBar> guard(mb);
            auto* me = static_cast<QMouseEvent*>(ev);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            updateHover(mb, linkAt(mb, me->position().toPoint()));
#else
            updateHover(mb, linkAt(mb, me->pos()));
#endif
            return !guard;
        }
        if (ev->type() == QEvent::Paint && g_menuLinkHover.bar == mb) {
            const auto action = g_menuLinkHover.action;
            g_menuLinkHover.backgroundPending = action && action->isEnabled() &&
                action->isVisible() && mb->actions().contains(action);
        }
        if (ev->type() == QEvent::Leave || ev->type() == QEvent::Hide ||
            ev->type() == QEvent::WindowDeactivate ||
            (ev->type() == QEvent::ActionRemoved &&
             static_cast<QActionEvent*>(ev)->action() == g_menuLinkHover.action)) {
            QPointer<QMenuBar> guard(mb);
            if (g_menuLinkHover.bar == mb) updateHover(mb, nullptr);
            return !guard;
        }
        if (ev->type() == QEvent::ToolTip) {
            auto* help = static_cast<QHelpEvent*>(ev);
            if (QAction* action = linkAt(mb, help->pos())) {
                QToolTip::showText(help->globalPos(), action->toolTip(), mb,
                                  mb->actionGeometry(action));
                return true;
            }
        }
        // Let QAction handle left-click and keyboard activation. Only the
        // language action's right-click opens our shortcut configuration.
        if (ev->type() == QEvent::MouseButtonPress && g_langAction && ev->spontaneous()) {
            auto* me = static_cast<QMouseEvent*>(ev);
            if (me->button() == Qt::RightButton &&
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
                linkAt(mb, me->position().toPoint()) == g_langAction) {
#else
                linkAt(mb, me->pos()) == g_langAction) {
#endif
                openHotkeyDialog();
                return true;
            }
        }
        return false;
    }
};

static void installAuthorLink() {
    static bool installing = false;
    if (installing) return;
    QScopedValueRollback<bool> installGuard(installing, true);
    if (g_authorLinkBar && g_authorLinkBar->isVisible() && g_langAction && g_authorAction) {
        const auto actions = g_authorLinkBar->actions();
        if (actions.size() >= 2 && actions[actions.size() - 2] == g_langAction &&
            actions.last() == g_authorAction) return;
    }
    QMenuBar* mb = nullptr;
    QAction* helpAction = nullptr;
    for (const auto& w : guardedObjects(QApplication::allWidgets())) {
        auto* menu = qobject_cast<QMenuBar*>(w);
        auto* host = menu ? qobject_cast<QMainWindow*>(menu->window()) : nullptr;
        if (!host) continue;
        // Nuke can wrap its menu bar in a workspace container. Only accept
        // the visible main-window bar, excluding floating-panel menus.
        if (!menu->isVisible() || menu->window() != host) continue;
        const bool nukeMainMenu = host->objectName() == QLatin1String("NukeMainWindow");
        for (QAction* action : menu->actions()) {
            QString label = action->text();
            label.remove(QLatin1Char('&'));
            const bool isHelpMenu = action->menu() &&
                action->menu()->objectName() == QLatin1String("qtHelpMenu");
            if (isHelpMenu || label == QStringLiteral("帮助") ||
                label.compare(QLatin1String("Help"), Qt::CaseInsensitive) == 0) {
                const bool isMain = nukeMainMenu || (menu->objectName() == QLatin1String("menubar") &&
                    host->objectName() == QLatin1String("MainWindow"));
                if (!mb || isMain) {
                    mb = menu;
                    helpAction = action;
                }
                break;
            }
        }
        // Prefer a conventionally named main window when auxiliary windows
        // expose their own Help menu; otherwise keep the first host match.
        if (mb == menu && (nukeMainMenu || (menu->objectName() == QLatin1String("menubar") &&
            host->objectName() == QLatin1String("MainWindow")))) break;
    }
    if (!mb || !helpAction) return;
    QPointer<QMenuBar> barGuard(mb);
    QPointer<QAction> helpGuard(helpAction);

    // "中/英" as a real menu-bar action -> inherits the exact Help item style.
    QPointer<QAction> langAct = mb->findChild<QAction*>(
        QStringLiteral("nuke_lang"), Qt::FindDirectChildrenOnly);
    g_langAction = langAct;
    if (!langAct) {
        langAct = new QAction(QStringLiteral("中/英"), mb);
        g_langAction = langAct;
        langAct->setObjectName(QStringLiteral("nuke_lang"));
        if (!barGuard || !langAct || !helpGuard) return;
        langAct->setToolTip(QStringLiteral("切换中英文显示；右键设置快捷键"));
        if (!barGuard || !langAct || !helpGuard) return;
        // QMenuBar::actionEvent disconnects action-to-bar connections on
        // removal. Keep our connection on the action across workspace rebuilds.
        QObject::connect(langAct, &QAction::triggered, langAct.data(), [] { toggleTranslation(); });
    }
    QPointer<QAction> authorAct = mb->findChild<QAction*>(
        QStringLiteral("nuke_author"), Qt::FindDirectChildrenOnly);
    g_authorAction = authorAct;
    LangMouseFilter* mouseFilter = nullptr;
    for (QObject* child : mb->children()) {
        if (auto* filter = dynamic_cast<LangMouseFilter*>(child)) {
            mouseFilter = filter;
            break;
        }
    }
    if (!mouseFilter) {
        mouseFilter = new LangMouseFilter(mb);
        mb->installEventFilter(mouseFilter);
    }
    mb->setMouseTracking(true);
    if (!barGuard || !langAct || !helpGuard) return;
    // Author link as a real menu-bar action (same style as 中/英), each
    // opening its link on click.  Their labels are tinted blue in
    // ChineseProxyStyle::drawItemText.
    if (!authorAct) {
        authorAct = new QAction(QStringLiteral("Bilibili 神说要凑数汉化"), mb);
        g_authorAction = authorAct;
        authorAct->setObjectName(QStringLiteral("nuke_author"));
        if (!barGuard || !authorAct || !langAct || !helpGuard) return;
        authorAct->setToolTip(QStringLiteral("打开汉化作者的 Bilibili 主页"));
        if (!barGuard || !authorAct || !langAct || !helpGuard) return;
        authorAct->setData(kAuthorUrl);
        if (!barGuard || !authorAct || !langAct || !helpGuard) return;
        QAction* watched = authorAct.data();
        QObject::connect(watched, &QAction::triggered, watched, [watched] {
            const QString url = watched->data().toString();
            if (!url.isEmpty()) QDesktopServices::openUrl(QUrl(url));
        });
    }
    if (!barGuard || !authorAct || !langAct || !helpGuard) return;
    // Studio populates its native menus after this bar first becomes visible.
    // Help may be the only native action when we install, so "after Help" can
    // become the far left once File/Project/Timeline are appended. Keep the
    // custom pair at the current tail; the global ActionAdded observer calls
    // us again after later native additions. Do not churn a correctly ordered
    // bar, which would reset cached menu geometry and hover state.
    const auto actions = mb->actions();
    if (actions.size() < 2 || actions[actions.size() - 2] != langAct ||
        actions.last() != authorAct) {
        if (actions.contains(langAct)) mb->removeAction(langAct);
        if (!barGuard || !langAct || !authorAct || !helpGuard) return;
        if (mb->actions().contains(authorAct)) mb->removeAction(authorAct);
        if (!barGuard || !langAct || !authorAct || !helpGuard) return;
        mb->addAction(langAct);
        if (!barGuard || !langAct || !authorAct || !helpGuard) return;
        mb->addAction(authorAct);
    }
    if (!barGuard || !authorAct || !langAct || !helpGuard) return;
    g_authorLinkBar = mb;
}

#ifdef NUKE_LOCALIZER_PROBE_BUILD
#include "tests/startup_probe.h"
#endif

static void RunOnGuiThread(QApplication* app) {
    g_guiThreadId.store(GetCurrentThreadId(), std::memory_order_relaxed);
    QObject::connect(app, &QCoreApplication::aboutToQuit, app, [] {
        savePaintAudit();
        g_guiThreadId.store(0, std::memory_order_relaxed);
    });
    if (paintAuditEnabled()) {
        auto* auditTimer = new QTimer(app);
        QObject::connect(auditTimer, &QTimer::timeout, app, [] { savePaintAudit(); });
        auditTimer->start(30000);
    }
    g_plugInDir = QString::fromStdWString(SelfDirW());
    QString hotkeyError;
    g_toggleKey = ChineseHotkeyConfig::load(
        ChineseHotkeyConfig::path(QStringLiteral("NukeChinese")), &hotkeyError);
    if (!hotkeyError.isEmpty()) OutputDebugStringW(
        reinterpret_cast<LPCWSTR>(hotkeyError.utf16()));
    // Phase 1: QApplication exists and execution is on its GUI thread.
    // Install every hook that can be resolved immediately.
    loadDictionaries();
    if (loadOfficialQtTranslator(app)) syncOfficialQtTranslator(app);
    installProxyStyle();
    const auto widgets = guardedObjects(QApplication::allWidgets());
    for (const auto& widget : widgets) if (widget) registerDagPaintDevice(widget);
    installDrawTextHooks();
    applyTranslations(widgets);
    refreshLayouts(widgets);
    app->installEventFilter(new TranslatorFilter(app));
    installAuthorLink();
#ifdef NUKE_LOCALIZER_PROBE_BUILD
    scheduleStartupProbe(app);
#endif
}

static DWORD WINAPI Worker(LPVOID) {
    constexpr unsigned requiredQtMajor = QT_VERSION_MAJOR;
    if (!NukeQtCompatibility::supportedRuntime(qVersion(), requiredQtMajor,
            QT_VERSION_MINOR, QT_VERSION_PATCH)) {
        return 2;
    }
    QApplication* app = nullptr;
    // Wait up to ~300s for QApplication. Nuke can block on licensing /
    // update checks before the GUI is created, so allow a generous window and
    // report a clear diagnostic if we ever give up.
    for (int i = 0;
         i < NukeHookLifecycle::kApplicationWaitAttempts; ++i) {
        if (QCoreApplication::instance()) {
            app = qobject_cast<QApplication*>(QCoreApplication::instance());
            if (app) break;
        }
        Sleep(NukeHookLifecycle::kApplicationWaitIntervalMs);
    }
    if (!app) {
        return 1;
    }
    QTimer::singleShot(0, app, [app](){
        try { RunOnGuiThread(app); }
        catch (...) { OutputDebugStringW(L"NukeChinese initialization failed"); }
    });
    return 0;
}

// ---------------------------------------------------------------------------
BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinst);
        g_selfModule = hinst;

        HANDLE h = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
        if (h) CloseHandle(h);
    }
    return TRUE;
}
