#pragma once
#include "hotkey_config.h"
#include <QtCore/QSet>
#include <QtGui/QKeyEvent>
#include <QtGui/QKeySequence>
#include <QtGui/QFont>
#include <QtGui/QFontMetrics>
#include <QtGui/QMouseEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QDialog>
#include <QtWidgets/QFrame>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QVBoxLayout>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QSizePolicy>
#include <QtWidgets/QStyle>
#include <QtWidgets/QStyleFactory>

// Plugin-owned UI; never changes host shortcut settings or scene data.
class ToggleHotkeyDialog final : public QDialog {
    int& currentKey_;
    bool& dialogOpen_;
    const QString configPath_;
    int pendingKey_;
    bool listening_ = false;
    QSet<int> heldKeys_;
    QPushButton* capture_;
    QPushButton* ok_;
    QLabel* error_;
    QFrame* titleBar_ = nullptr;
    QLabel* titleLabel_ = nullptr;
    QLabel* titleIcon_ = nullptr;
    QPoint dragOrigin_;
    bool dragging_ = false;
    bool saveKey(int key) {
        QString error;
        if (!ChineseHotkeyConfig::save(configPath_, key, &error)) {
            error_->setText(QStringLiteral("保存失败：") + error);
            error_->show();
            return false;
        }
        currentKey_ = key;
        return true;
    }
    void stopListen() {
        listening_ = false;
        ok_->setEnabled(true);
        capture_->setText(QStringLiteral("当前：") + QKeySequence(pendingKey_).toString(QKeySequence::NativeText));
    }
public:
    ToggleHotkeyDialog(QWidget* parent, int& currentKey, bool& dialogOpen,
                       const QString& configPath)
        : QDialog(parent), currentKey_(currentKey), dialogOpen_(dialogOpen),
          configPath_(configPath), pendingKey_(currentKey) {
        setWindowTitle(QStringLiteral("中英切换快捷键"));
        setWindowFlags((windowFlags() & ~Qt::WindowContextHelpButtonHint) |
                       Qt::FramelessWindowHint);
        setAttribute(Qt::WA_TranslucentBackground);
        setObjectName(QStringLiteral("qt_chinese_hotkey_settings"));
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowModality(Qt::WindowModal);
        // Match host dialogs rather than the enlarged main-menu font.
        setFont(QApplication::font("QDialog"));
        if (parent) setPalette(parent->palette());
        setStyleSheet(QStringLiteral(
            "QDialog#qt_chinese_hotkey_settings { background: transparent; }"
            "QFrame#hotkeyPanel { background: #303030; border: 1px solid #555; border-radius: 6px; }"
            "QFrame#hotkeyTitleBar { background: #eaf4f8; border: 0;"
            " border-top-left-radius: 5px; border-top-right-radius: 5px; }"
            "QWidget#hotkeyBody { background: transparent; }"
            "QDialog#qt_chinese_hotkey_settings QLabel { color: #cbd0d4; }"
            "QDialog#qt_chinese_hotkey_settings QLabel#hotkeyTitle { color: #111; }"
            "QPushButton#hotkeyClose { color: #111; background: transparent; border: 0;"
            " border-top-right-radius: 4px; }"
            "QPushButton#hotkeyClose:hover { background: #dbe7ee; }"
            "QPushButton#hotkeyCapture, QPushButton#hotkeyReset,"
            " QPushButton#hotkeyCancel, QPushButton#hotkeyAccept {"
            " color: #f4f4f4; background: #303030; border: 1px solid #626262;"
            " border-radius: 4px; padding: 2px 8px; }"
            "QPushButton#hotkeyCapture:hover, QPushButton#hotkeyReset:hover,"
            " QPushButton#hotkeyCancel:hover, QPushButton#hotkeyAccept:hover {"
            " background: #414141; border-color: #8a8a8a; }"
            "QPushButton#hotkeyCapture:pressed, QPushButton#hotkeyReset:pressed,"
            " QPushButton#hotkeyCancel:pressed, QPushButton#hotkeyAccept:pressed {"
            " background: #252525; }"
            "QPushButton#hotkeyCapture:disabled, QPushButton#hotkeyReset:disabled,"
            " QPushButton#hotkeyCancel:disabled, QPushButton#hotkeyAccept:disabled {"
            " color: #888; border-color: #505050; }"
            "QDialog#qt_chinese_hotkey_settings QLabel#hotkeyError { color: #ffb4a8; }"
            "QPushButton#hotkeyAccept { border-color: #66aaff; }"
            "QPushButton#hotkeyAccept:hover { border-color: #8bc0ff; }"));
        const QFontMetrics metrics(font());
        const int margin = qMax(8, metrics.height());
        const int spacing = qMax(4, metrics.height() / 2);
        const int titleHeight = qMax(34, metrics.height() * 2);
        const int contentWidth = qMax(
#if QT_VERSION >= QT_VERSION_CHECK(5, 11, 0)
            metrics.horizontalAdvance(QStringLiteral("按 Esc 取消录入，点击“确定”保存。")),
            metrics.horizontalAdvance(QStringLiteral("点击下方按钮，按下新的快捷键。")))
#else
            metrics.width(QStringLiteral("按 Esc 取消录入，点击“确定”保存。")),
            metrics.width(QStringLiteral("点击下方按钮，按下新的快捷键。")))
#endif
            + 4 * metrics.height();
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        layout->setSizeConstraint(QLayout::SetMinimumSize);
        auto* panel = new QFrame(this);
        panel->setObjectName(QStringLiteral("hotkeyPanel"));
        layout->addWidget(panel);
        auto* panelLayout = new QVBoxLayout(panel);
        panelLayout->setContentsMargins(1, 1, 1, 1);
        panelLayout->setSpacing(0);
        titleBar_ = new QFrame(panel);
        titleBar_->setObjectName(QStringLiteral("hotkeyTitleBar"));
        titleBar_->setFixedHeight(titleHeight);
        auto* titleRow = new QHBoxLayout(titleBar_);
        titleRow->setContentsMargins(qMax(8, metrics.height() / 2), 0, 0, 0);
        titleRow->setSpacing(qMax(4, metrics.height() / 3));
        titleIcon_ = new QLabel(titleBar_);
        titleIcon_->setPixmap(windowIcon().pixmap(metrics.height(), metrics.height()));
        titleRow->addWidget(titleIcon_);
        titleLabel_ = new QLabel(windowTitle(), titleBar_);
        titleLabel_->setObjectName(QStringLiteral("hotkeyTitle"));
        titleLabel_->setFont(font());
        titleRow->addWidget(titleLabel_);
        titleRow->addStretch();
        auto* closeButton = new QPushButton(QStringLiteral("×"), titleBar_);
        closeButton->setObjectName(QStringLiteral("hotkeyClose"));
        closeButton->setFixedSize(titleHeight, titleHeight);
        QFont closeFont = font();
        closeFont.setPixelSize(qMax(18, metrics.height()));
        closeButton->setFont(closeFont);
        closeButton->setAutoDefault(false);
        titleRow->addWidget(closeButton);
        QObject::connect(closeButton, &QPushButton::clicked, this, [this] { reject(); });
        for (QWidget* widget : {static_cast<QWidget*>(titleBar_),
                                static_cast<QWidget*>(titleIcon_),
                                static_cast<QWidget*>(titleLabel_)})
            widget->installEventFilter(this);
        panelLayout->addWidget(titleBar_);
        auto* body = new QWidget(panel);
        body->setObjectName(QStringLiteral("hotkeyBody"));
        auto* content = new QVBoxLayout(body);
        content->setContentsMargins(margin, margin, margin, margin);
        content->setSpacing(spacing);
        panelLayout->addWidget(body);
        auto* instruction = new QLabel(QStringLiteral("点击下方按钮，按下新的快捷键。"), this);
        instruction->setObjectName(QStringLiteral("hotkeyInstruction"));
        instruction->setWordWrap(true);
        instruction->setMinimumWidth(contentWidth);
        content->addWidget(instruction);
        capture_ = new QPushButton(this);
        capture_->setObjectName(QStringLiteral("hotkeyCapture"));
        content->addWidget(capture_);
        auto addHint = [this, content, contentWidth](const QString& text) {
            auto* label = new QLabel(text, this);
            label->setWordWrap(true);
            label->setMinimumWidth(contentWidth);
            content->addWidget(label);
        };
        addHint(QStringLiteral("按 Esc 取消录入，点击“确定”保存。"));
        // Keep the key symbol; Arial places ASCII tilde near the Latin midline.
        // Only this glyph uses a fallback face; the host font size is inherited.
        addHint(QStringLiteral("采集未翻译文本：Shift + <span style=\"font-family: Arial;\">~</span>"));
        error_ = new QLabel(this);
        error_->setObjectName(QStringLiteral("hotkeyError"));
        error_->setWordWrap(true);
        error_->setMinimumWidth(contentWidth);
        content->addWidget(error_);
        error_->hide();
        auto* row = new QHBoxLayout;
        content->addLayout(row);
        ok_ = new QPushButton(QStringLiteral("确定"), this);
        auto* reset = new QPushButton(QStringLiteral("重置"), this);
        auto* cancel = new QPushButton(QStringLiteral("取消"), this);
        ok_->setObjectName(QStringLiteral("hotkeyAccept"));
        reset->setObjectName(QStringLiteral("hotkeyReset"));
        cancel->setObjectName(QStringLiteral("hotkeyCancel"));
#if QT_VERSION >= QT_VERSION_CHECK(5, 11, 0)
        const int actionTextWidth = metrics.horizontalAdvance(QStringLiteral("重置"));
#else
        const int actionTextWidth = metrics.width(QStringLiteral("重置"));
#endif
        const int actionWidth = qMax(actionTextWidth +
                                     2 * metrics.height(), 4 * metrics.height());
        const int actionHeight = 2 * metrics.height();
        for (QPushButton* button : {reset, cancel, ok_}) {
            button->setMinimumSize(actionWidth, actionHeight);
            button->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
        }
        capture_->setMinimumHeight(actionHeight);
        row->addWidget(reset);
        row->addStretch();
        row->addWidget(cancel);
        row->addWidget(ok_);
        ok_->setDefault(true);
        reset->setAutoDefault(false);
        cancel->setAutoDefault(false);
        capture_->setAutoDefault(false);
        row->setSpacing(spacing);
        setFocusProxy(ok_);
        QObject::connect(capture_, &QPushButton::clicked, this, [this] {
            listening_ = true;
            error_->clear();
            error_->hide();
            ok_->setEnabled(false);
            capture_->setText(QStringLiteral("等待按键…"));
            capture_->setFocus();
        });
        QObject::connect(ok_, &QPushButton::clicked, this, [this] { accept(); });
        QObject::connect(cancel, &QPushButton::clicked, this, [this] { reject(); });
        QObject::connect(reset, &QPushButton::clicked, this, [this] {
            const int defaultKey = ChineseHotkeyConfig::defaultKey;
            pendingKey_ = defaultKey;
            error_->clear();
            error_->hide();
            stopListen();
        });
        stopListen();
        // Foundry's application style embosses text. Use a private factory
        // style for our own dialog and its controls, retaining the host font
        // and the scoped stylesheet. QWidget styles do not propagate to child
        // widgets, and setStyle() does not take ownership of the style.
        if (QStyle* ownStyle = QStyleFactory::create(QStringLiteral("Fusion"))) {
            ownStyle->setParent(this);
            setStyle(ownStyle);
            for (QWidget* widget : findChildren<QWidget*>()) widget->setStyle(ownStyle);
        }
        dialogOpen_ = true;
        QApplication::instance()->installEventFilter(this);
    }
    ~ToggleHotkeyDialog() override {
        if (auto* application = QApplication::instance())
            application->removeEventFilter(this);
        dialogOpen_ = false;
    }
protected:
    void accept() override {
        if (listening_) return;
        if (!saveKey(pendingKey_)) return;
        dialogOpen_ = false;
        QDialog::accept();
    }
    void reject() override { stopListen(); dialogOpen_ = false; QDialog::reject(); }
    bool eventFilter(QObject* object, QEvent* event) override {
        if (object == titleBar_ || object == titleIcon_ || object == titleLabel_) {
            if (event->type() == QEvent::MouseButtonPress) {
                auto* mouse = static_cast<QMouseEvent*>(event);
                if (mouse->button() == Qt::LeftButton) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
                    dragOrigin_ = mouse->globalPosition().toPoint() - frameGeometry().topLeft();
#else
                    dragOrigin_ = mouse->globalPos() - frameGeometry().topLeft();
#endif
                    dragging_ = true;
                    return true;
                }
            } else if (event->type() == QEvent::MouseMove && dragging_) {
                auto* mouse = static_cast<QMouseEvent*>(event);
                // Releases outside the window need not reach this filter.
                if (!(mouse->buttons() & Qt::LeftButton)) dragging_ = false;
                else {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
                    move(mouse->globalPosition().toPoint() - dragOrigin_);
#else
                    move(mouse->globalPos() - dragOrigin_);
#endif
                    return true;
                }
            } else if (event->type() == QEvent::MouseButtonRelease && dragging_) {
                dragging_ = false;
                return true;
            }
        }
        if (object == this && event->type() == QEvent::WindowDeactivate) {
            dragging_ = false;
            heldKeys_.clear();
            stopListen();
        }
        auto* widget = qobject_cast<QWidget*>(object);
        if (!isVisible() || !widget || widget->window() != this) return false;
        if (event->type() != QEvent::KeyPress && event->type() != QEvent::KeyRelease &&
            event->type() != QEvent::ShortcutOverride) return false;
        auto* key = static_cast<QKeyEvent*>(event);
        if (!listening_ && !heldKeys_.contains(key->key())) return false;
        if (event->type() == QEvent::ShortcutOverride) { event->accept(); return true; }
        if (event->type() == QEvent::KeyRelease) {
            if (!key->isAutoRepeat()) heldKeys_.remove(key->key());
            return true;
        }
        if (key->isAutoRepeat()) return true;
        heldKeys_.insert(key->key());
        if (!listening_) return true;
        if (key->key() == Qt::Key_Escape) { stopListen(); return true; }
        if (key->modifiers() != Qt::NoModifier || !ChineseHotkeyConfig::valid(key->key())) {
            error_->setText(QStringLiteral("请按单个字母、数字、功能键或导航键，不使用组合键。"));
            error_->show();
            return true;
        }
        pendingKey_ = key->key();
        error_->clear();
        error_->hide();
        stopListen();
        return true;
    }
};
