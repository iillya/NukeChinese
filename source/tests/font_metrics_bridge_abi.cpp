#include "../font_metrics_hooks.h"
#include <QtGui/QGuiApplication>
#include <thread>
#include <cstdio>

static DWORD guiThread = 0;
static bool enabled = true;
static const QFontMetrics* recursionMetrics = nullptr;
static int recursionCalls = 0;
static int nestedAdvance = 0;
static bool active() { return GetCurrentThreadId() == guiThread; }
static QString reserveSize(const QString& source) {
    return source == QStringLiteral("A reviewed note whose background is cached")
        ? QStringLiteral("已审校注释") : QString();
}
static QString display(const QString& source) {
    if (!enabled) return {};
    if (recursionMetrics && source == QStringLiteral("WidthLabel")) {
        ++recursionCalls;
        nestedAdvance = recursionMetrics->horizontalAdvance(source);
    }
    return source == QStringLiteral("WidthLabel") ? QStringLiteral("中文宽度测试说明")
        : reserveSize(source);
}
static size_t patchOwnImports(const std::unordered_map<void*, void*>& replacements) {
    auto* base = reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    auto* desc = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base +
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    size_t count = 0;
    for (; desc->Name; ++desc) {
        auto* thunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + desc->FirstThunk);
        for (; thunk->u1.Function; ++thunk) {
            auto** slot = reinterpret_cast<void**>(&thunk->u1.Function);
            const auto found = replacements.find(*slot);
            if (found == replacements.end()) continue;
            DWORD old = 0, ignored = 0;
            if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) continue;
            *slot = found->second;
            VirtualProtect(slot, sizeof(void*), old, &ignored);
            ++count;
        }
    }
    return count;
}

struct Measurements {
    int advance;
    qreal advanceF;
    QRect rect, rectIn, tight;
    QRectF rectF, rectInF, tightF;
    QSize size;
    QSizeF sizeF;
    QString elided, elidedF;
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
    int advanceOption;
    qreal advanceOptionF;
    QRect rectOption, tightOption;
    QRectF rectOptionF, tightOptionF;
#else
    int width, widthFlags;
    qreal widthF;
#endif
    bool operator==(const Measurements& o) const {
        return advance == o.advance && advanceF == o.advanceF &&
            rect == o.rect && rectIn == o.rectIn && tight == o.tight &&
            rectF == o.rectF && rectInF == o.rectInF && tightF == o.tightF &&
            size == o.size && sizeF == o.sizeF && elided == o.elided && elidedF == o.elidedF
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
            && advanceOption == o.advanceOption && advanceOptionF == o.advanceOptionF &&
            rectOption == o.rectOption && tightOption == o.tightOption &&
            rectOptionF == o.rectOptionF && tightOptionF == o.tightOptionF
#else
            && width == o.width && widthFlags == o.widthFlags && widthF == o.widthF
#endif
            ;
    }
};

__declspec(noinline) static Measurements measure(const QFontMetrics& i,
                                                const QFontMetricsF& f, const QString& text) {
    Measurements v{};
    v.advance = i.horizontalAdvance(text);
    v.advanceF = f.horizontalAdvance(text);
    v.rect = i.boundingRect(text);
    v.rectIn = i.boundingRect(QRect(0,0,300,200), Qt::TextWordWrap, text);
    v.tight = i.tightBoundingRect(text);
    v.rectF = f.boundingRect(text);
    v.rectInF = f.boundingRect(QRectF(0,0,300,200), Qt::TextWordWrap, text);
    v.tightF = f.tightBoundingRect(text);
    v.size = i.size(0, text);
    v.sizeF = f.size(0, text);
    v.elided = i.elidedText(text, Qt::ElideRight, 72);
    v.elidedF = f.elidedText(text, Qt::ElideRight, 72.0);
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
    QTextOption option;
    v.advanceOption = i.horizontalAdvance(text, option);
    v.advanceOptionF = f.horizontalAdvance(text, option);
    v.rectOption = i.boundingRect(text, option);
    v.tightOption = i.tightBoundingRect(text, option);
    v.rectOptionF = f.boundingRect(text, option);
    v.tightOptionF = f.tightBoundingRect(text, option);
#else
#pragma warning(push)
#pragma warning(disable: 4996)
    v.width = i.width(text);
    v.widthFlags = i.width(text, -1, 0);
    v.widthF = f.width(text);
#pragma warning(pop)
#endif
    return v;
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    guiThread = GetCurrentThreadId();
    QFont font(QStringLiteral("Arial"), 12);
    QFontMetrics i(font);
    QFontMetricsF f(font);
    const QString source = QStringLiteral("WidthLabel");
    const QString target = display(source);
    const auto english = measure(i, f, source);
    const auto chinese = measure(i, f, target);
    const int prefix = i.horizontalAdvance(source, 3);
    std::unordered_map<void*,void*> map;
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
    HMODULE gui = GetModuleHandleW(L"Qt6Gui.dll");
#else
    HMODULE gui = GetModuleHandleW(L"Qt5Gui.dll");
#endif
    NukeFontMetricsHooks::configure(display, active);
    const auto resolved = NukeFontMetricsHooks::appendReplacements(gui, map, true);
    const auto patched = patchOwnImports(map);
    bool okay = resolved == NukeFontMetricsHooks::expectedExportCount(true) && patched >= 15;
    okay = okay && measure(i, f, source) == chinese;
    okay = okay && i.horizontalAdvance(source, 3) == prefix;
    okay = okay && i.horizontalAdvance(source, source.size()) == chinese.advance;
    recursionMetrics = &i;
    const int reentrantAdvance = i.horizontalAdvance(source);
    recursionMetrics = nullptr;
    const bool recursiveBypass = recursionCalls == 1 && nestedAdvance == english.advance &&
                                 reentrantAdvance == chinese.advance;
    okay = okay && recursiveBypass;
    {
        NukeFontMetricsHooks::RawMeasurementScope scope;
        okay = okay && measure(i, f, source) == english;
    }
    enabled = false;
    okay = okay && measure(i, f, source) == english;
    enabled = true;
    bool workerOkay = false;
    std::thread worker([&] { workerOkay = measure(i, f, source) == english; });
    worker.join();
    okay = okay && workerOkay;

    // The size cache must fit either language even when first populated in
    // English. Text positioning still follows the CURRENT language's advance.
    const QString note = QStringLiteral("A reviewed note whose background is cached");
    const QString noteDisplay = reserveSize(note);
    Measurements rawNote{}, chineseNote{};
    {
        NukeFontMetricsHooks::RawMeasurementScope scope;
        rawNote = measure(i, f, note);
        chineseNote = measure(i, f, noteDisplay);
    }
    NukeFontMetricsHooks::configure(display, active, reserveSize);
    const QSize reserved = rawNote.size.expandedTo(chineseNote.size);
    const QSizeF reservedF = rawNote.sizeF.expandedTo(chineseNote.sizeF);
    enabled = false;
    const Measurements englishNote = measure(i, f, note);
    enabled = true;
    const Measurements shownNote = measure(i, f, note);
    bool bilingualSize = rawNote.size.width() > chineseNote.size.width() &&
        shownNote.size == reserved && shownNote.sizeF == reservedF &&
        shownNote.advance == chineseNote.advance && shownNote.advanceF == chineseNote.advanceF &&
        shownNote.rect == chineseNote.rect && shownNote.rectF == chineseNote.rectF;
    bilingualSize = bilingualSize && englishNote.size == reserved && englishNote.sizeF == reservedF &&
        englishNote.advance == rawNote.advance && englishNote.advanceF == rawNote.advanceF;
    {
        NukeFontMetricsHooks::RawMeasurementScope scope;
        bilingualSize = bilingualSize && measure(i, f, note) == rawNote;
    }
    bool workerNoteRaw = false;
    std::thread noteWorker([&] { workerNoteRaw = measure(i, f, note) == rawNote; });
    noteWorker.join();
    bilingualSize = bilingualSize && workerNoteRaw && measure(i, f, source) == chinese;
    okay = okay && bilingualSize;
    std::printf("Qt %s resolved=%zu missing=%zu patchedImports=%zu recursiveBypass=%s bilingualSize=%s result=%s\n",
        QT_VERSION_STR, resolved, NukeFontMetricsHooks::expectedExportCount(true) - resolved,
        patched, recursiveBypass ? "PASS" : "FAIL", bilingualSize ? "PASS" : "FAIL",
        okay ? "PASS" : "FAIL");
    return okay ? 0 : 1;
}
