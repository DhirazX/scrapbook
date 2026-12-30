#pragma once
#include <atomic>
#include <memory>

namespace scrapbook {

// Tells work on another thread that nobody waits for it any more. Like std::stop_token, which
// Apple's compiler does not have in every version.
class StopToken
{
public:
    StopToken() = default; // never stops
    bool stopped() const { return m_flag && m_flag->load(std::memory_order_relaxed); }

private:
    friend class StopSource;
    explicit StopToken(std::shared_ptr<const std::atomic<bool>> flag) : m_flag(std::move(flag)) {}
    std::shared_ptr<const std::atomic<bool>> m_flag;
};

class StopSource
{
public:
    StopToken token() const { return StopToken(m_flag); }
    void stop() { m_flag->store(true, std::memory_order_relaxed); }

private:
    std::shared_ptr<std::atomic<bool>> m_flag = std::make_shared<std::atomic<bool>>(false);
};

}
