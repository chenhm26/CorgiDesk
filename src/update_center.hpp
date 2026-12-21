#pragma once

#include "update.hpp"

#include <future>
#include <chrono>

namespace fit::update {

// Only the UI thread changes the state shared by tabs. A worker owns its network
// data until it has finished and never captures a window or connection object.
struct Center {
    enum Step { Idle, Checking, Current, Offer, Downloading, Ready, Failed, Cancelling };
    enum Mode { Manual, OnStartup, Automatic };
    Step step = Idle;
    Mode mode = Manual;
    Error error = Error::None;
    Release release;
    Payload package;
    bool open{}, automaticCheck{};
    std::chrono::steady_clock::time_point remindAt{};

    bool busy() const { return job.valid(); }
    bool snoozed() const { return step == Offer && std::chrono::steady_clock::now() < remindAt; }
    bool attention() const { return (step == Offer && !snoozed()) || step == Ready || step == Failed; }
    void start(bool downloading, bool automatic = false);
    void cancel();
    bool poll();

private:
    struct Result {
        Release release;
        Payload payload;
        Error error{};
    };
    std::stop_source stop;
    std::future<Result> job;
};

const wchar_t* problem(Error reason, bool chinese);
std::wstring releaseText(std::wstring_view markdown, bool englishFirst = false);

} // namespace fit::update
