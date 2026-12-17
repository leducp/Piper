#include <gtest/gtest.h>

#include <string>

#include "piper/app/session_log.h"

using piper::Diagnostic;
using piper::studio::SessionLog;

TEST(SessionLog, KeepsOrderAndFoldsRepeats)
{
    SessionLog log;
    log.add(Diagnostic::Severity::Info, "saved");
    log.add(Diagnostic::Severity::Error, "build failed");
    log.add(Diagnostic::Severity::Error, "build failed");
    log.add(Diagnostic::Severity::Warning, "build failed");

    ASSERT_EQ(log.entries().size(), 3u);
    EXPECT_EQ(log.entries()[0].text, "saved");
    EXPECT_EQ(log.entries()[1].repeats, 1);
    EXPECT_EQ(log.entries()[2].severity, Diagnostic::Severity::Warning);
    EXPECT_EQ(log.entries()[2].repeats, 0);
}

TEST(SessionLog, LatestProblemSkipsInfo)
{
    SessionLog log;
    EXPECT_EQ(log.latest_problem(), nullptr);

    log.add(Diagnostic::Severity::Info, "loaded");
    EXPECT_EQ(log.latest_problem(), nullptr);

    log.add(Diagnostic::Severity::Warning, "font missing");
    log.add(Diagnostic::Severity::Info, "saved");
    ASSERT_NE(log.latest_problem(), nullptr);
    EXPECT_EQ(log.latest_problem()->text, "font missing");

    log.add(Diagnostic::Severity::Error, "save failed");
    EXPECT_EQ(log.latest_problem()->text, "save failed");

    log.clear();
    EXPECT_TRUE(log.entries().empty());
    EXPECT_EQ(log.latest_problem(), nullptr);
}

TEST(SessionLog, DropsOldestPastCapacity)
{
    SessionLog log;
    for (std::size_t i = 0; i < SessionLog::capacity + 5; ++i)
    {
        log.add(Diagnostic::Severity::Info, std::to_string(i));
    }
    ASSERT_EQ(log.entries().size(), SessionLog::capacity);
    EXPECT_EQ(log.entries().front().text, "5");
}

TEST(SessionLog, ClockTimeIsHoursMinutesSeconds)
{
    std::string const text = piper::studio::clock_time(std::chrono::system_clock::now());
    ASSERT_EQ(text.size(), 8u);
    EXPECT_EQ(text[2], ':');
    EXPECT_EQ(text[5], ':');
}
