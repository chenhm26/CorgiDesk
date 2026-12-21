#include "update_center.hpp"

namespace fit::update {

void Center::start(bool downloading, bool automatic) {
    if (busy()) return;
    remindAt = {};
    automaticCheck = automatic;
    error = Error::None;
    step = downloading ? Downloading : Checking;
    package = {};
    if (!downloading) release = {};
    stop = std::stop_source{};
    try {
        job = std::async(std::launch::async, [token = stop.get_token(), version = release.version, downloading] {
            Result result;
            try {
                if (downloading) result.payload = download(token, version, CORGIDESK_VERSION);
                else result.release = check(token, CORGIDESK_VERSION);
            } catch (Error reason) {
                result.error = reason;
            }
            return result;
        });
    } catch (const std::exception&) {
        step = Failed;
        error = Error::Network;
    }
}

void Center::cancel() {
    stop.request_stop();
    package = {};
    release = {};
    step = busy() ? Cancelling : Idle;
    error = Error::None;
}

bool Center::poll() {
    if (!busy() || job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
    Result result;
    try {
        result = job.get();
    } catch (const std::exception&) {
        result.error = Error::Network;
    }
    if (stop.stop_requested() || result.error == Error::Cancelled) step = Idle;
    else if (result.error != Error::None) {
        step = Failed;
        error = result.error;
    } else if (step == Downloading) {
        package = std::move(result.payload);
        step = Ready;
    } else {
        release = std::move(result.release);
        step = release.version.empty() ? Current : Offer;
        if (step == Offer && automaticCheck && mode == Automatic) start(true, true);
    }
    return true;
}

} // namespace fit::update
