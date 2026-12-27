#include "pcm_queue.h"

#include <chrono>
#include <utility>

namespace voicevox {

bool PcmQueue::Push(const uint8_t* data, size_t size) {
    {
        std::lock_guard<std::mutex> guard(mutex_);
        if (cancelled_) return false;
        pending_.insert(pending_.end(), data, data + size);
    }
    changed_.notify_one();
    return true;
}

void PcmQueue::Finish(bool ok, std::string error) {
    {
        std::lock_guard<std::mutex> guard(mutex_);
        finished_ = true;
        ok_ = ok;
        error_ = std::move(error);
    }
    changed_.notify_one();
}

PcmQueue::Status PcmQueue::Pop(std::vector<uint8_t>* out, unsigned timeoutMs) {
    out->clear();
    std::unique_lock<std::mutex> lock(mutex_);
    changed_.wait_for(lock, std::chrono::milliseconds(timeoutMs),
                      [this] { return finished_ || !pending_.empty(); });
    if (!pending_.empty()) {
        out->swap(pending_);
        return Status::Data;
    }
    return finished_ ? Status::End : Status::Timeout;
}

void PcmQueue::Cancel() {
    std::lock_guard<std::mutex> guard(mutex_);
    cancelled_ = true;
}

bool PcmQueue::cancelled() const {
    std::lock_guard<std::mutex> guard(mutex_);
    return cancelled_;
}

bool PcmQueue::ok() const {
    std::lock_guard<std::mutex> guard(mutex_);
    return ok_;
}

std::string PcmQueue::error() const {
    std::lock_guard<std::mutex> guard(mutex_);
    return error_;
}

}  // namespace voicevox
