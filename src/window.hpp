#pragma once

#include "theme.hpp"
#include "session.hpp"
#include "history.hpp"
#include "local_files.hpp"
#include "motion.hpp"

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

class Window {
public:
    int run(HINSTANCE app, int show);
    const Palette& colors() const { return ui; }
    bool motionEnabled() const { return motion; }

private:
    enum Id : int {
        Empty, Connect = IDOK, Address = 101, Username, Password, Language,
        Reveal, RememberAddress, RememberAccount, About, Privacy, Balanced, Bandwidth, Local, MacKeys, ViewOnly, Smaller, Bigger, Fit,
        Original, Full, Disconnect, Refresh, PictureMenu, TransferMenu, HighPerformance, Clipboard,
        Guide, Recent, CloseRecent, ClearRecent,
        RecentRow, RemoveRow = RecentRow + History::limit, RecentEnd = RemoveRow + History::limit,
        FilePanel, CancelFiles, BackToReview, UseFolder, Chimes, Motion, Theme, ReviewTarget, Details, Standard,
        Brand, Status, MinimizeIcon, MaximizeIcon, CloseIcon, IconCount
    };
    struct Hit { Id id; Rect rect; };
    static constexpr int homeWidth = 840, homeHeight = 554, headerHeight = 72, barHeight = 54;
    static constexpr int mediumBar = 940, wideBar = 1180;
    static constexpr int fieldTop = 168, fieldHeight = 42, fieldStep = 78, valueLeft = 74, formRight = 402;
    static constexpr UINT sessionEvent = WM_APP + 50, scanEvent = WM_APP + 52;
    static constexpr UINT clipDelay = 2, clipExpiry = 3, motionTimer = 4;
    static LRESULT CALLBACK procedure(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT dispatch(UINT msg, WPARAM wp, LPARAM lp);
    const wchar_t* tr(const wchar_t* zh, const wchar_t* en) const { return chinese ? zh : en; }
    int px(int design) const { return int(std::lround(design * scale)); }
    int top() const { return fullscreen ? 0 : px(barHeight); }
    int captionWidth() const;
    int frameHit(POINT p) const;
    std::optional<LRESULT> frameMessage(UINT msg, WPARAM wp, LPARAM lp);
    void drawCaption();
    void hoverCaption(int part);
    int captionHot{}, captionDown{};
    bool showDetails{};
    void updateAppearance();
    void appearanceMenu(Id id);
    void setAppearance(Id id, UINT mode);
    void savePreference(const wchar_t* key, int value);
    void tickMotion();
    void animateUntil(uint64_t end);
    void playIcon(Id id);
    float iconAmount(Id id, bool active = false, bool down = false);
    void drawBrand(Rect bounds);
    void slideSwitch(int row, bool before);
    void toggleChimes();
    void playChime(bool connected) const;
    const std::wstring preferences = localFile(L"preferences.ini", false);
    bool chimes = preferences.empty() || GetPrivateProfileIntW(L"Interface", L"Chimes", 1, preferences.c_str());
    UINT motionMode = preferences.empty() ? 0 : GetPrivateProfileIntW(L"Interface", L"Motion", 0, preferences.c_str());
    UINT themeMode = preferences.empty() ? 0 : GetPrivateProfileIntW(L"Interface", L"Theme", 0, preferences.c_str());
    Palette ui = lightTheme;
    bool systemDark{};
    bool motion{}, systemMotion{};
    Slide switches[4];
    IconMotion icons[IconCount]{};
    uint64_t frameTime{};
    uint64_t movingUntil{}, hoverEnd{}, noticeEnd{};
    void createFields();
    void layoutFields();
    void positionHome();
    void setSize(int w, int h);
    void setFullscreen(bool enter);
    void toggleReadOnly();
    void paint(HDC print = nullptr);
    void drawHome();
    void homeButton(Id id, Rect r, float radius = 7);
    void drawLogin();
    void drawPreferences();
    void drawHistory();
    void loadHistory();
    void setHistory(bool open);
    void historyAction(Id id);
    void toggleRemember(Id id);
    void showNotice(bool about);
    void showGuide();
    void restoreAccount();
    void showPassword(bool visible);
    void clearPassword();
    void drawBar();
    void drawTip(Id id);
    void changeFocus(bool backwards);
    void redraw() { InvalidateRect(hwnd, nullptr, FALSE); }
    void setHover(Point location);
    Id hit(Point location) const;
    void action(Id id);
    HMENU activeMenu{};
    bool measureMenu(MEASUREITEMSTRUCT& item) const;
    bool drawMenu(const DRAWITEMSTRUCT& item) const;
    int trackMenu(HMENU menu, Id anchor);
    void pictureMenu();
    void transferMenu();
    const wchar_t* transferRestriction() const;
    void beginSession();
    bool reviewTarget(bool connecting);
    struct Report {
        ConnectionProgress progress;
        Failure failure{};
        Profile profile{};
        bool highPerformance{}, interrupted{}, soundError{};
        Point dimensions{};
        int zoom{};
        std::wstring rate, codec;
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
    void statistics();
    void pointer(UINT msg, Point p);
    void wheel(UINT msg, Point p, WPARAM flags);
    void resetInput();
    void cancelComposition();
    void positionIme();
    void imeCharacter(wchar_t unit);
    std::optional<Point> inputClick;
    bool windowsIme{}, composing{};
    wchar_t highSurrogate{};
    void changeCursor(const CursorImage* image);
    bool keyboard(MSG& msg);
    void startClipboard();
    void configureClipboard();
    bool clipboardKey(UINT key, bool down, bool repeat);
    void transferText(bool upload, bool paste = false);
    void finishTransfer(ClipResult result);
    enum class FinderRequest { None, Match, Copy, Destination, Pick };
    FinderRequest finderRequest = FinderRequest::None;
    void requestFinderPath(FinderRequest request, std::vector<std::string> names = {});
    void finishFinderRequest(ClipResult result);
    void cancelClipboardRequest();
    void cancelTransfer();
    void applyClipboard();
    bool canTransferFiles() const;
    void nativeTransfer(int choice, HDROP drop = nullptr);
    void sendFiles(std::vector<std::wstring> paths, bool fromClipboard, std::string finderSelection = {});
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
    bool clipboardUpload{};
    std::wstring savedNames;
    void receiveFiles(std::vector<std::string> paths, bool toClipboard);
    std::shared_ptr<ClipboardFiles> pendingFiles, publishedFiles;
    void clearFileQueue();
    void nextFile();
    void updateFileMeter(uint64_t now);
    void drawFileMeter();
    FileMeter fileMeter;
    std::wstring fileTitle, fileDetails;
    struct TransferFile {
        std::wstring local;
        std::string remote; // Empty for uploads.
        std::shared_ptr<const UploadPlan> upload{};
    };
    std::vector<TransferFile> fileQueue;
    size_t fileIndex{};
    void nativeResult(ClipResult result, bool toClipboard = false);
    bool richTransfer{};
    void clipNotice(const wchar_t* text);
    void clipStatus(ClipCode code);

    HWND hwnd{}, address{}, username{}, password{};
    HFONT font{};
    HCURSOR remoteCursor{};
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
    float noticeWidth{};
    DWORD clipSequence{};
    uint64_t noticeUntil{}, transferDeadline{};
    bool leftCtrlDown{}, pasteOnSuccess{}, copyAfterKey{}, pendingCopy{};
    bool allowFinderKey{};
    std::vector<std::string> finderNames;
    std::wstring host, error, stats, rate, codec;
    uint16_t targetPort{};
    float hostWidth{}, suffixWidth{}, rateWidth{}, codecWidth{}, titleEnd{};
    std::wstring hostSuffix;
    std::vector<Hit> buttons;
    Id hover = Empty, pressed = Empty, focus = Empty, invalidField = Empty;
    Profile profile = Profile::Balanced;
    bool highPerformance{};
    bool chinese = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE;
    bool rememberAddress{}, rememberAccount{}, reveal{}, readOnly{}, macKeys = true, shareClipboard{};
    bool viewing{}, fullscreen{}, panning{}, showTip{};
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT), 0, 0, {}, {}, {}};
    RECT previousHome{};
    Point last;
    int mask{}, wheelDelta{}, horizontalDelta{};
    Point clickPoint;
    DWORD lastClick{};
    int lastButton{};
    unsigned clickCount{};
    uint64_t presented{}, lastBytes{}, lastTime{};
};

} // namespace fit
