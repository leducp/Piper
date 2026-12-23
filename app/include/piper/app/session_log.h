#ifndef PIPER_APP_SESSION_LOG_H
#define PIPER_APP_SESSION_LOG_H

#include <chrono>
#include <cstddef>
#include <deque>
#include <string>

#include "piper/diagnostic.h"

namespace piper::studio
{
    // Messages of this studio session, oldest first. A message repeating the
    // last one's severity and text counts as a repeat of it.
    class SessionLog
    {
    public:
        static constexpr std::size_t capacity = 2000;

        struct Entry
        {
            std::chrono::system_clock::time_point time;
            Diagnostic::Severity                  severity;
            std::string                           text;
            int                                   repeats{0};
        };

        void add(Diagnostic::Severity severity, std::string text);
        void clear();

        std::deque<Entry> const& entries() const;
        // Latest warning or error; nullptr when there is none.
        Entry const* latest_problem() const;

    private:
        std::deque<Entry> entries_;
    };

    // HH:MM:SS in local time.
    std::string clock_time(std::chrono::system_clock::time_point time);
}

#endif
