#pragma once

#include "theme.hpp"
#include "session.hpp"
#include "codec_status.hpp"
#include "history.hpp"
#include "discovery.hpp"
#include "local_files.hpp"
#include "motion.hpp"
#include "transfer_tasks.hpp"
#include "keyboard.hpp"
#include "pointer_settings.hpp"
#include "shortcut_profiles.hpp"
#include "update_center.hpp"
#include "web_audio.hpp"

#include <deque>
#include <memory>
#include <optional>
#include <shellapi.h>
#include <string>

namespace fit {

constexpr UINT refreshPalette = WM_APP + 51;

struct ClipSettings {
    bool enabled{}, shortcuts = true;
    bool macKeys{}, available{};
};

class Window;
struct Workspace {
    HINSTANCE app{};
    NetworkWatch network;
    WakeAddresses wakeAddresses;
    int lastDevicePage{};
    size_t lastOffset{};
    std::wstring lastSearch;
    update::Center updates;
    apple::media::AudioStandby audioStandby;
    bool normalExit{}, exitChinese{};
    std::vector<std::unique_ptr<Window>> windows;
    std::vector<std::shared_ptr<TransferBatch>> transfers;
    ShortcutProfiles profiles{localFile(L"shortcuts.dat", true)};
    bool shortcutReadError{};
    PointerSettings pointerSettings;
    bool touchpadAvailable{};
    bool touchpadInput() const;
    unsigned nextGroup = 1;
    UINT languageMode{};
};

class Window {
public:
    explicit Window(Workspace& owner) : workspace(owner) {}
    static int run(HINSTANCE app, int show);
    const Palette& colors() const { return ui; }
    bool motionEnabled() const { return motion; }

private:
    enum Id : int {
        Empty, Connect = IDOK, Address = 101, Username, Password,
        Reveal, RememberAddress, RememberAccount, Balanced, Bandwidth, Local, MacKeys, ViewOnly, Smaller, Bigger, Fit,
        Original, Full, Disconnect, Refresh, Sidebar, TransferMenu, HighPerformance, Clipboard,
        Guide, Recent, CloseRecent, ClearRecent,
        RecentRow, RemoveRow = RecentRow + History::limit, RecentEnd = RemoveRow + History::limit,
        FilePanel, CancelFiles, BackToReview, UseFolder, ReviewTarget, Details, Standard,
        Brand, Status, MinimizeIcon, MaximizeIcon, CloseIcon, Tasks, DisconnectOptions,
        Settings, Help, Language, StandardMode, CtrlInfo, CopyKeys, TestConnection,
        Search = 200, DevicesHome, SaveDevice, Favorites, MyDevices, DeviceHistory, Nearby,
        NewConnection, CheckDevices, PreviousPage, NextPage, DeviceBack, ClearHistory,
        DeviceRow, StarRow = DeviceRow + 4, EditRow = StarRow + 4, MoreRow = EditRow + 4,
        WakeRow = MoreRow + 4, DeviceEnd = WakeRow + 4, AddTab, CloseTab, MoveTab, TabList, TabRow, TabEnd = TabRow + 8,
        SideClose, SideSharing, SideZoom, SideQuality, SideResolution, SideDisplays, SideAudio,
        SidePointer, SideIme, SideShortcuts, SideText, SideRemote, SideApp, SideHelp, IconCount
    };
    struct Hit { Id id; Rect rect; bool inBody{}; };
    static constexpr int homeWidth = 840, homeHeight = 554, headerHeight = 72, barHeight = 54;
    static constexpr int mediumBar = 940, wideBar = 1180;
    static constexpr int fieldTop = 170, fieldHeight = 38, fieldStep = 78, valueLeft = 74, formRight = 402;
    static constexpr UINT sessionEvent = WM_APP + 50, scanEvent = WM_APP + 52, reviewEvent = WM_APP + 53;
    static constexpr UINT clipDelay = 2, clipExpiry = 3, motionTimer = 4, lookupTimer = 5, updateTimer = 6, displayTimer = 7;
    static LRESULT CALLBACK procedure(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT dispatch(UINT msg, WPARAM wp, LPARAM lp);
    const wchar_t* tr(const wchar_t* zh, const wchar_t* en) const { return chinese ? zh : en; }
    int px(int design) const { return int(std::lround(design * scale)); }
    int strip() const { return tabbed || (viewing && width < px(mediumBar)) ? 44 : 0; }
    int top() const { return fullscreen ? 0 : px(barHeight + strip()); }
    int toolsBottom() const { return fullscreen && !revealBar ? 0 : px(barHeight + strip()); }
    Workspace& workspace;
    unsigned group{};
    bool selected{}, tabbed{}, revealBar{}, pendingReview{};
    bool create(int show, bool first);
    void newTab(bool devicesHome = false);
    void openDevices();
    std::vector<Window*> tabs() const;
    bool current() const;
    void leaveDesktop();
    void activateTab();
    void updateTabs();
    void drawTabs();
    void tabAction(Id id);
    bool confirmClose(bool all);
    void disconnectMenu();
    void toggleLockOnLeave();
    void requestDisconnect(bool lock);
    bool remoteAction(bool restart);
    bool lockBeforeLeaving();
    bool lockOnLeave{}, lockRequested{};
    void closeTab(bool all);
    void closeWindow();
    bool checkDuplicate(const Endpoint& target);
    bool sharesEndpoint(bool sameAccount = false) const;
    std::wstring tabTitle() const;
    std::wstring tabDescription() const;
    std::wstring tabPermission() const;
    std::wstring tabStatus() const;
    std::vector<Window*> drawnTabs;
    std::wstring sessionUser;
    int captionWidth() const;
    int frameHit(POINT p) const;
    std::optional<LRESULT> frameMessage(UINT msg, WPARAM wp, LPARAM lp);
    void drawCaption();
    void hoverCaption(int part);
    int captionHot{}, captionDown{};
    bool showDetails{};
    void updateAppearance();
    void appMenu(Id anchor);
    void applySetting(int choice);
    void setTheme(UINT mode);
    void savePreference(const wchar_t* key, int value);
    void tickMotion();
    void animateUntil(uint64_t end);
    void playIcon(Id id);
    float iconAmount(Id id, bool active = false, bool down = false);
    void drawBrand(Rect bounds);
    void toggleChimes();
    void playChime(bool connected) const;
    const std::wstring preferences = localFile(L"preferences.ini", false);
    bool chimes = !preferences.empty() && GetPrivateProfileIntW(L"Interface", L"Chimes", 0, preferences.c_str());
    UINT themeMode = preferences.empty() ? 0 : GetPrivateProfileIntW(L"Interface", L"Theme", 0, preferences.c_str());
    Palette ui = lightTheme;
    bool systemDark{};
    bool motion{};
    Slide readOnlySwitch;
    IconMotion icons[IconCount]{};
    uint64_t frameTime{};
    uint64_t movingUntil{}, hoverEnd{}, noticeEnd{};
    void createFields();
    void layoutFields();
    float textScale = 1;
    int homeOverflow{}, homeScroll{};
    void scrollHome(int offset);
    void revealHome(Id id);
    size_t beginHomeBody();
    void endHomeBody(size_t first);
    void positionHome();
    void setSize(int w, int h);
    void setFullscreen(bool enter);
    void toggleReadOnly();
    void paint(HDC print = nullptr);
    void drawHome();
    void homeButton(Id id, Rect r, float radius = 7, std::wstring_view name = {});
    struct FocusInfo {
        std::wstring name;
        long role{}, state{};
        bool operator==(const FocusInfo&) const = default;
    };
    std::wstring focusLabel;
    FocusInfo spoken;
    FocusInfo focusInfo() const;
    void announceFocus(FocusInfo next);
    void nameFields(bool clear = false);
    std::wstring toolName(Id id) const;
    void drawLogin();
    void drawConnectionModes();
    void drawPicturePresets();
    void drawPreferences();
    void drawHistory();
    static std::wstring getText(HWND edit);
    void drawDevices();
    void showDevices(Id page, bool restore = false);
    void leaveDevices();
    void cancelLookup();
    Window* deviceSession(std::wstring_view endpoint) const;
    void filterDevices();
    void deviceAction(Id id);
    Device formDevice() const;
    void restoreDevice();
    Window* reusableSession(const Device& item, bool sharing) const;
    void selectDevice(const Device& item);
    void editDevice(Device item, bool existing);
    void forgetDevice(const Device& item);
    void removeRecent(std::wstring target);
    void checkDevices();
    void wakeDevice(const Device& item);
    std::wstring chooseHardware(HWND dialog, int button, const std::vector<WakeAddress>& candidates) const;
    const wchar_t* hardwareSource(const std::vector<WakeAddress>& candidates) const;
    void pollDevices();
    bool confirmDelete(const std::wstring& title, const std::wstring& text, const wchar_t* accept);
    bool clearHistory();
    void rememberCheck(bool reachable);
    uint64_t loginNetwork = workspace.network.current(), checkNetwork{};
    std::optional<Endpoint> previousTarget;
    Devices devices{localFile(L"devices.dat", true)};
    std::unique_ptr<Lookup> lookup;
    std::vector<Device> nearby, rows;
    std::vector<Reachability> checks;
    std::vector<std::wstring> checking;
    Id devicePage = Empty;
    size_t rowOffset{};
    HWND search{};
    bool deviceError{};
    std::wstring displayName, sessionAlias, endpointLabel;
    // A saved address with no saved account is distinct from a new opt-in.
    std::optional<std::wstring> historyAccount;
    void syncHistoryChoices();
    bool reloadHistory();
    void loadHistory();
    void setHistory(bool open);
    void historyAction(Id id);
    void toggleRemember(Id id);
    void showNotice(bool about);
    void showUpdates();
    void watchUpdates();
    bool canUpdateNow() const;
    bool confirmCleanup(bool all);
    void showGuide();
    void restoreAccount();
    void showPassword(bool visible);
    void clearPassword();
    void drawBar();
    static constexpr UINT focusTools = 0x2100;
    void updateSystemMenu();
    void focusToolbar();
    bool toolbarKey(UINT key, bool down, bool repeat);
    void drawToolbarFocus();
    void drawTip(Id id);
    void changeFocus(bool backwards);
    void redraw() { if (hwnd) InvalidateRect(hwnd, nullptr, FALSE); }
    void refreshSavedData(std::wstring_view removed = {}, bool cleared = false);
    void setHover(Point location);
    Id hit(Point location) const;
    void action(Id id);
    Id activeMenu{};
    std::vector<std::pair<HMENU, UINT>> menuRows;
    bool measureMenu(MEASUREITEMSTRUCT& item);
    bool drawMenu(const DRAWITEMSTRUCT& item) const;
    int trackMenu(HMENU menu, Id anchor);
    struct SideItem {
        Id id;
        std::wstring label, value, note;
        int y, height;
        bool enabled;
    };
    bool sideOpen{};
    enum class VirtualFit { Preset, Automatic, Retina, Hold };
    VirtualFit virtualFit{};
    unsigned displayReplies{};
    bool displayScheduled{};
    void scheduleDisplay();
    void applyDisplay();
    void checkDisplay();
    Id sideFocus = Empty;
    int sideScroll{}, sideLimit{}, sideWheel{};
    std::vector<SideItem> sideItems;
    int panelWidth() const;
    int visibleWidth() const { return width - panelWidth(); }
    int viewportWidth() const { return width >= px(mediumBar) ? visibleWidth() : width; }
    bool inSidebar(Point p) const { return sideOpen && p.x >= visibleWidth() && p.y >= toolsBottom(); }
    void setSidebar(bool open);
    void layoutSidebar();
    void drawSidebar();
    void scrollSidebar(int offset);
    bool sidebarKey(UINT key, bool down, bool repeat);
    void sideAction(Id id);
    void sessionMenu(Id id);
    void drawDeviceButton(float height);
    void drawSingleTitle(float end, bool separate);
    std::optional<ShortcutKeys> deviceKeys;
    const ShortcutKeys& activeShortcuts() const;
    void refreshShortcutProfile();
    std::wstring shortcutName(ShortcutKey key) const;
    std::wstring shortcutHint(const wchar_t* label, shortcut::Action id) const;
    UINT shortcutModifiers{}, panKey{};
    struct HeldModifier { int id; uint32_t symbol; bool forwarded{}, used{}; };
    std::vector<HeldModifier> heldKeys;
    void forwardModifiers();
    bool runShortcut(shortcut::Action id, bool repeat, Point point);
    void sendMacShortcut(size_t id, bool viaAppleMenu);
    void showShortcuts();
    void composeText();
    int chooseTransfer(bool busy);
    void transferMenu();
    const wchar_t* transferRestriction() const;
    void beginSession();
    bool reviewTarget(bool connecting);
    void testConnection();
    void showCheck(HWND dialog, const std::wstring& target, ScreenCheck result) const;
    void departureCheck();
    void troubleshoot();
    struct Departure {
        std::wstring target;
        uint64_t network{};
        bool confirmed[4]{};
    } departure;
    struct Report {
        ConnectionProgress progress;
        Failure failure{};
        Profile profile{};
        bool highPerformance{}, interrupted{};
        Point dimensions{};
        int zoom{};
        std::wstring rate;
        CodecStatus codec;
    };
    struct Resume {
        Profile profile, activeProfile;
        bool highPerformance, lossless;
        uint32_t screen;
        int limit;
        double zoom;
    };
    std::optional<Report> lastReport;
    std::optional<Resume> resume;
    double restoreZoom{};
    bool unfinishedTransfer{};
    Report report(Failure failure);
    void showDiagnostics();
    void restorePicture();
    void checkSession();
    bool inputPaused() const;
    void dismissViewerDialogs();
    void pauseInput();
    void showViewer();
    void disconnect(Failure reason = Failure::None);
    const wchar_t* phaseName(Phase phase) const;
    const wchar_t* explain(Failure reason, Phase phase) const;
    CodecStatus currentCodec() const;
    void statistics();
    void pointer(UINT msg, Point p, WPARAM flags);
    void wheel(UINT msg, Point p, WPARAM flags);
    void resetInput();
    void cancelComposition();
    void trackImePointer(Point p);
    void positionIme();
    void imeCharacter(wchar_t unit);
    void endComposition();
    void sendImeText(std::wstring_view text);
    void cancelImePaste();
    void finishImePaste();
    struct ImeEvent {
        std::wstring text;
        int key{};
        uint32_t symbol{};
        bool repeat{};
    };
    void deferIme(ImeEvent event);
    std::optional<Point> inputClick;
    std::optional<Point> toolbarPointer;
    bool windowsIme{}, composing{}, pasteSpecial{}, imePasting{};
    std::wstring imeResult;
    std::deque<ImeEvent> afterPaste;
    wchar_t highSurrogate{};
    void changeCursor(std::unique_ptr<CursorImage> image);
    void updateCursor();
    void adjustPointer(int choice);
    void previewScroll();
    bool keyboard(MSG& msg);
    void startClipboard();
    void configureClipboard();
    bool clipboardShortcut(shortcut::Action id);
    void transferText(bool upload, bool paste = false);
    void offerMacText(std::string text);
    void pasteIntoMac();
    bool clipboardReadCurrent(uint64_t revision, DWORD sequence);
    void sendClipboardImage(DWORD sequence, bool paste);
    void finishTransfer(ClipResult result);
    enum class FinderRequest { None, Match, Copy, Destination, Pick, Manager, Retry };
    FinderRequest finderRequest = FinderRequest::None;
    void requestFinderPath(FinderRequest request, std::vector<std::string> names = {});
    void finishFinderRequest(ClipResult result);
    void cancelClipboardRequest();
    void cancelTransfer();
    void applyClipboard();
    bool canTransferFiles() const;
    void nativeTransfer(int choice, HDROP drop = nullptr);
    enum class UploadSource { Picker, Clipboard, Drop };
    void sendFiles(std::vector<std::wstring> paths, UploadSource source = UploadSource::Picker,
                   std::string destination = {});
    void dropFiles(HDROP drop);
    void finishDrop(ClipResult result);
    void scanFiles();
    void showTasks();
    void cancelItems(const TransferItems& selectedItems);
    void retryFiles(std::shared_ptr<TransferBatch> batch, TransferItems items);
    void showFileManager(std::vector<std::string> paths = {});
    struct FileSelection {
        std::vector<std::wstring> windows;
        std::wstring folder;
    };
    FileSelection selection;
    void reviewDownloads(TransferItems items);
    std::optional<std::wstring> resolveName(const std::wstring& source, const std::wstring& parent,
                                            const std::wstring& name, std::set<std::wstring>& reserved);
    void advanceQueue();
    void uploadScanned(WPARAM generation);
    void reviewUpload();
    void chooseFolder(bool useSelection);
    void drawFolderPicker();
    bool choosingFolder{};
    struct UploadScan;
    std::shared_ptr<UploadScan> scan;
    std::jthread scanWorker;
    WPARAM scanGeneration{};
    std::string uploadDirectory;
    UploadSource uploadSource{};
    std::vector<std::wstring> pendingDropPaths;
    std::wstring savedNames;
    void receiveFiles(std::vector<std::string> paths, bool toClipboard);
    std::shared_ptr<ClipboardFiles> pendingFiles, publishedFiles;
    TransferTarget transferTarget() const;
    void beginFileQueue();
    void clearFileQueue(ClipCode reason = ClipCode::Changed);
    void nextFile();
    void updateFileMeter(uint64_t now);
    void drawFileMeter();
    FileMeter fileMeter;
    std::wstring fileTitle, fileDetails;
    std::shared_ptr<TransferBatch> activeBatch;
    TransferItems fileQueue;
    size_t fileIndex{};
    std::stop_source stopDownloadOnInput{std::nostopstate};
    void nativeResult(ClipResult result, bool toClipboard = false);
    bool richTransfer{};
    enum class NoticeKind { General, Display, Drop };
    void clipNotice(const wchar_t* text, NoticeKind kind = NoticeKind::General);
    void clipStatus(ClipCode code);

    HWND hwnd{}, address{}, username{}, password{};
    HFONT font{};
    HCURSOR remoteCursor{};
    std::unique_ptr<CursorImage> cursorImage;
    float scale = 1;
    int width{}, height{};
    Canvas canvas;
    Viewport view;
    std::unique_ptr<Session> session;
    unsigned interruptions{};
    bool awaitingRefresh{};
    History history{localFile(L"history.txt", true)};
    bool historyOpen{}, historyError{};
    ClipSettings clip;
    std::wstring notice;
    NoticeKind noticeKind{};
    float noticeWidth{};
    DWORD clipSequence{};
    uint64_t inputRevision{};
    uint64_t noticeUntil{}, transferDeadline{};
    bool leftCtrlDown{}, pasteOnSuccess{}, pendingCopy{};
    enum class TextCopy { None, First, Recheck } textCopy{};
    std::optional<size_t> lastMacText, offeredText;
    bool allowFinderKey{};
    std::vector<std::string> finderNames;
    std::wstring host, error, stats, rate, codec;
    uint16_t targetPort{};
    std::wstring presetTarget;
    float hostWidth{}, endpointWidth{}, suffixWidth{}, rateWidth{}, codecWidth{}, titleEnd{};
    std::wstring hostSuffix;
    std::vector<Hit> buttons;
    Id hover = Empty, pressed = Empty, focus = Empty, invalidField = Empty;
    Profile profile = Profile::Balanced;
    bool highPerformance{};
    bool chinese = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE;
    bool rememberAddress{}, rememberAccount{}, hasAccount{}, reveal{}, readOnly{}, macKeys = true, shareClipboard{};
    bool explainCtrl{}, copyKeys = true;
    bool forceQuitViaMenu{};
    bool viewing{}, fullscreen{}, panning{}, showTip{};
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT), 0, 0, {}, {}, {}};
    RECT previousHome{};
    Point last;
    int mask{};
    ScrollAccumulator scrollDeltas;
    Point clickPoint;
    DWORD lastClick{};
    int lastButton{};
    unsigned clickCount{};
    uint64_t presented{}, lastBytes{}, lastTime{};
    uint64_t renderedFrames{};
};

} // namespace fit
