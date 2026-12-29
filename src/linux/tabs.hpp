#pragma once

#include "window.hpp"
#include <QTabWidget>

namespace fit {

class Sessions : public QTabWidget {
public:
    explicit Sessions(std::shared_ptr<LinuxWorkspace> shared = std::make_shared<LinuxWorkspace>());
    ~Sessions() override;
    void moveSession(Window* view, Sessions* destination);
    bool available() const { return !closingAll && count() && isEnabled(); }
protected:
    void closeEvent(QCloseEvent*) override;
    void changeEvent(QEvent*) override;
private:
    Sessions(std::shared_ptr<LinuxWorkspace>, Window* initial);
    void addSession();
    void adopt(Window* view);
    void activate();
    void closeNext();
    std::shared_ptr<LinuxWorkspace> workspace;
    bool closingAll{};
};

} // namespace fit
