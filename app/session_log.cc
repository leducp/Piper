#include <cstdio>
#include <ctime>
#include <utility>

#include "piper/app/session_log.h"

namespace piper::studio
{
    void SessionLog::add(Diagnostic::Severity severity, std::string text)
    {
        auto const now = std::chrono::system_clock::now();
        if (not entries_.empty() and entries_.back().severity == severity and entries_.back().text == text)
        {
            ++entries_.back().repeats;
            entries_.back().time = now;
            return;
        }
        entries_.push_back(Entry{ now, severity, std::move(text), 0 });
        if (entries_.size() > capacity)
        {
            entries_.pop_front();
        }
    }

    void SessionLog::clear()
    {
        entries_.clear();
    }

    std::deque<SessionLog::Entry> const& SessionLog::entries() const
    {
        return entries_;
    }

    SessionLog::Entry const* SessionLog::latest_problem() const
    {
        for (auto it = entries_.rbegin(); it != entries_.rend(); ++it)
        {
            if (it->severity != Diagnostic::Severity::Info)
            {
                return &*it;
            }
        }
        return nullptr;
    }

    std::string clock_time(std::chrono::system_clock::time_point time)
    {
        std::time_t const seconds = std::chrono::system_clock::to_time_t(time);
        std::tm local{};
        localtime_r(&seconds, &local);
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d", local.tm_hour, local.tm_min, local.tm_sec);
        return buf;
    }
}
