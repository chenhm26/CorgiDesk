#include "window.hpp"
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QTabWidget>
#include <QWheelEvent>

namespace fit {
namespace {
const QList<int> defaults{Qt::Key_F6, Qt::Key_F7, Qt::Key_F8, Qt::Key_F9, Qt::Key_F10, Qt::Key_F11,
                          0, 0, 0, 0, 0, 0, 0, 0, 0, 0, Qt::Key_Escape,
                          Screen::wheelKey(1, Qt::ControlModifier), Screen::wheelKey(-1, Qt::ControlModifier),
                          Screen::pointerKey(Qt::MiddleButton, {}), Qt::Key_F12,
                          (Qt::CTRL | Qt::Key_Tab).toCombined(), (Qt::CTRL | Qt::SHIFT | Qt::Key_Tab).toCombined(),
                          (Qt::CTRL | Qt::Key_F4).toCombined(), (Qt::CTRL | Qt::Key_C).toCombined(), (Qt::CTRL | Qt::Key_V).toCombined()};

bool available(int value, int index) {
    if (!value) return true;
    auto combo = QKeyCombination::fromCombined(value);
    if (combo.key() == Qt::Key_unknown) return false;
    if (combo.key() == Qt::Key_Escape && index != Screen::ExitFull) return false;
    if (index == Screen::Pan && int(combo.key()) >= Screen::mouseBase + 5 &&
        int(combo.key()) <= Screen::mouseBase + 6) return false;
    if (value == defaults[Screen::Copy] || value == defaults[Screen::Paste]) return value == defaults[index];
    return true;
}

QList<int> globalKeys(const QSettings& settings) {
    QList<int> keys;
    for (int i = 0; i < defaults.size(); ++i)
        keys << settings.value("keys/action" + QString::number(i), defaults[i]).toInt();
    return keys;
}

bool valid(const QList<int>& keys) {
    if (keys.size() != defaults.size()) return false;
    for (int i = 0; i < keys.size(); ++i)
        if (!available(keys[i], i) || (keys[i] && keys.indexOf(keys[i]) != i)) return false;
    return true;
}

class Binding : public QLineEdit {
public:
    Binding() {
        setReadOnly(true);
        setContextMenuPolicy(Qt::NoContextMenu);
        setMinimumWidth(115);
    }
    void record(int value) {
        if (preview) return preview(value);
        key = value;
        setText(Screen::keyName(key));
    }
    int key{};
    std::function<void(int)> preview;
protected:
    bool focusNextPrevChild(bool) override { return false; }
    void keyPressEvent(QKeyEvent* event) override {
        switch (event->key()) {
        case Qt::Key_Control: case Qt::Key_Shift: case Qt::Key_Alt: case Qt::Key_Meta: return;
        case Qt::Key_Escape: clearFocus(); return;
        case Qt::Key_Backspace: record(0); return;
        case Qt::Key_Backtab: record((event->modifiers() | Qt::ShiftModifier).toInt() | Qt::Key_Tab); return;
        default: record(event->keyCombination().toCombined());
        }
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (auto key = Screen::pointerKey(event->button(), event->modifiers())) record(key);
        else setFocus();
    }
    void wheelEvent(QWheelEvent* event) override {
        if (hasFocus() && event->angleDelta().y()) record(Screen::wheelKey(event->angleDelta().y(), event->modifiers()));
    }
};
} // namespace

int Screen::mouseCode(Qt::MouseButton button) {
    static const QList<Qt::MouseButton> buttons{Qt::LeftButton, Qt::RightButton, Qt::MiddleButton, Qt::BackButton, Qt::ForwardButton};
    int index = buttons.indexOf(button);
    return index < 0 ? 0 : mouseBase + index;
}

int Screen::pointerKey(Qt::MouseButton button, Qt::KeyboardModifiers mods) {
    if (!mods && (button == Qt::LeftButton || button == Qt::RightButton)) return 0;
    int code = mouseCode(button);
    return code ? code | mods.toInt() : 0;
}

int Screen::wheelKey(int delta, Qt::KeyboardModifiers mods) {
    return (mouseBase + (delta > 0 ? 5 : 6)) | mods.toInt();
}

QString Screen::keyName(int key) {
    if (!key) return {};
    auto combo = QKeyCombination::fromCombined(key);
    int index = int(combo.key()) - mouseBase;
    static const QStringList names{"Left click", "Right click", "Middle", "Back", "Forward", "Wheel ↑", "Wheel ↓"};
    if (index < 0 || index >= names.size()) return QKeySequence(key).toString(QKeySequence::NativeText);
    auto prefix = QKeySequence(QKeyCombination(combo.keyboardModifiers(), Qt::Key_X)).toString();
    return prefix.chopped(1) + names[index];
}

void Window::keyDevice(const Recent& entry) {
    pinnedKeys = entry.pinned;
    deviceAlias = entry.alias;
    deviceKeys = entry.pinned && valid(entry.keys) ? entry.keys : QList<int>{};
    if (screen) loadKeys();
}

void Window::loadKeys() {
    auto keys = deviceKeys.isEmpty() ? globalKeys(settings) : deviceKeys;
    screen->keys = valid(keys) ? keys : defaults;
    screen->reverseScroll = settings.value("reverseScroll", false).toBool();
    screen->reverseTouch = settings.value("reverseTouch", false).toBool();
    screen->scrollSpeed = std::clamp(settings.value("scrollSpeed", 100).toInt(), 25, 300);
    screen->touchSpeed = std::clamp(settings.value("touchSpeed", 100).toInt(), 25, 300);
}

void Window::configureKeys() {
    QDialog dialog(this);
    dialog.setWindowTitle(text("自定义快捷键", "Customize shortcuts"));
    auto layout = new QVBoxLayout(&dialog);
    auto own = new QCheckBox(text("为此 Mac 单独保存快捷键", "Save shortcuts for this Mac"));
    own->setObjectName("deviceKeys");
    own->setEnabled(pinnedKeys && !keyring);
    own->setChecked(!deviceKeys.isEmpty());
    layout->addWidget(own);
    auto sections = new QTabWidget;
    layout->addWidget(sections);
    auto section = [sections](const QString& title) {
        auto page = new QWidget;
        sections->addTab(page, title);
        return new QGridLayout(page);
    };
    auto local = section(text("画面与控制", "Display and control"));
    auto macKeys = section(text("发送到 Mac", "Send to Mac"));
    auto other = section(text("标签与剪贴板", "Tabs and clipboard"));
    const QStringList names{text("取回文字", "Get text"), text("发送文字", "Send text"), text("自适应", "Fit"),
        "1:1", text("只读", "View only"), text("全屏", "Full screen"), text("切换应用", "Switch apps"),
        "Spotlight", text("强制退出窗口", "Force Quit window"), "Mac F8", "Mac F9", "Mac F10", "Mac F11",
        text("聚焦菜单栏", "Focus menu bar"), text("上一个空间", "Previous Space"), text("下一个空间", "Next Space"),
        text("退出全屏", "Exit full screen"), text("放大", "Zoom in"), text("缩小", "Zoom out"), text("平移", "Pan"),
        text("新建标签", "New tab"), text("下一标签", "Next tab"), text("上一标签", "Previous tab"), text("关闭标签", "Close tab"),
        text("跨设备复制", "Copy across devices"), text("跨设备粘贴", "Paste across devices")};
    QList<Binding*> editors;
    for (int i = 0; i < names.size(); ++i) {
        auto field = new Binding;
        field->setObjectName("shortcut" + QString::number(i));
        field->record(screen->keys.value(i));
        editors.append(field);
        auto grid = i < Screen::Fit || i >= Screen::NewTab ? other :
                    i >= Screen::SwitchApps && i < Screen::ExitFull ? macKeys : local;
        int row = grid->count() / 3;
        grid->addWidget(new QLabel(names[i]), row, 0);
        grid->addWidget(field, row, 1);
        auto reset = new QPushButton(text("默认", "Default"));
        connect(reset, &QPushButton::clicked, field, [field, i] { field->record(defaults[i]); });
        grid->addWidget(reset, row, 2);
    }
    auto preview = new Binding;
    preview->setPlaceholderText(text("试按预览，不发送到 Mac", "Preview only. No input sent to the Mac."));
    preview->preview = [&](int value) {
        for (int i = 0; i < editors.size(); ++i)
            if (value && editors[i]->key == value) return preview->setText(names[i]);
        preview->setText(text("未绑定", "Unassigned"));
    };
    layout->addWidget(preview);
    auto note = new QLabel(text("点入按键框，可录入键盘、鼠标或滚轮。按退格键清除。", "Focus a field to bind a key, click or wheel. Backspace clears it."));
    note->setWordWrap(true);
    layout->addWidget(note);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults);
    buttons->button(QDialogButtonBox::Save)->setObjectName("saveShortcuts");
    layout->addWidget(buttons);
    auto update = [&] {
        const bool remove = !own->isChecked() && !deviceKeys.isEmpty();
        buttons->button(QDialogButtonBox::Save)->setText(remove ? text("改用通用", "Use general") :
            own->isChecked() ? text("保存此设备", "Save for Mac") : text("保存通用", "Save for all"));
        sections->setEnabled(!remove);
        buttons->button(QDialogButtonBox::RestoreDefaults)->setEnabled(!remove);
        preview->setEnabled(!remove);
        if (remove) note->setText(text("保存后移除此 Mac 的单独设置。", "Saving removes this Mac’s custom shortcuts."));
    };
    const auto hint = note->text();
    connect(own, &QCheckBox::toggled, &dialog, [&] { note->setText(hint); update(); });
    update();
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, &dialog, [&] {
        for (int i = 0; i < names.size(); ++i) editors[i]->record(defaults[i]);
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        QList<int> keys;
        for (auto field : editors) {
            auto key = field->key;
            if (!available(key, keys.size()) || (key && keys.contains(key))) {
                sections->setCurrentWidget(field->parentWidget());
                field->setFocus();
                return note->setText(text("此操作不支持该按键或按键重复。", "Duplicate or unsupported shortcut."));
            }
            keys << key;
        }
        if (own->isChecked() || !deviceKeys.isEmpty()) {
            if (keyring || !pinnedKeys) return note->setText(text("请稍后选择已保存的设备。", "Select a saved Mac and try again."));
            Recent entry;
            entry.address = host->text().trimmed();
            if (own->isChecked()) entry.keys = keys;
            recent(HistoryAction::Shortcuts, entry);
        } else {
            for (int i = 0; i < keys.size(); ++i)
                settings.setValue("keys/action" + QString::number(i), keys[i]);
            loadKeys();
        }
        dialog.accept();
    });
    dialog.exec();
}

} // namespace fit
