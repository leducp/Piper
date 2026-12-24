#include <gtest/gtest.h>

#include <filesystem>
#include <sstream>
#include <string>

#include "piper/app/scope_csv.h"

using namespace piper::studio::scope;

namespace piper_scope_csv_test
{
    std::string csv(Scope const& scope)
    {
        std::ostringstream out;
        write_csv(out, scope);
        return out.str();
    }

    // Two channels, three stages of which "idle" never runs; four base ticks of 1 s.
    Scope recorded()
    {
        Scope scope;
        sync_channels(scope, { { "a", "gain, \"x\"" }, { "b", "b" } });
        scope.capture.restart({ "a", "b" }, { "control", "idle", "slow" });
        for (int tick = 1; tick <= 4; ++tick)
        {
            uint64_t fired = 1;
            if (tick == 3)
            {
                fired = 5;
            }
            double const values[] = { 0.1 * tick, 1.0 / 3.0 };
            scope.capture.record(tick, fired, values);
        }
        return scope;
    }
}

using piper_scope_csv_test::csv;
using piper_scope_csv_test::recorded;

TEST(ScopeCsv, WritesTheHistoryWithFullPrecision)
{
    EXPECT_EQ(csv(recorded()),
              "time (s),\"gain, \"\"x\"\"\",b,stage control,stage slow\n"
              "1.0,0.1,0.3333333333333333,1,0\n"
              "2.0,0.2,0.3333333333333333,1,0\n"
              "3.0,0.30000000000000004,0.3333333333333333,1,1\n"
              "4.0,0.4,0.3333333333333333,1,0\n");
}

TEST(ScopeCsv, KeepsShownChannelsAndThePictureWhenStopped)
{
    Scope scope = recorded();
    scope.channels[1].on = false;
    scope.capture.add_channel("late");
    sync_channels(scope, { { "a", "a" }, { "b", "b" }, { "late", "late" } });
    scope.capture.set_mode(Mode::roll);
    scope.capture.set_timebase(0.1);
    scope.capture.stop();
    EXPECT_EQ(csv(scope), "time (s),a,late,stage control,stage slow\n"
                          "3.0,0.30000000000000004,nan,1,1\n"
                          "4.0,0.4,nan,1,0\n");
    EXPECT_EQ(csv_blocker(scope.capture), "");
    EXPECT_NE(csv_blocker(Capture{}), "");
}

TEST(ScopeCsv, ReportsWhyAFileCannotBeWritten)
{
    std::filesystem::path const file = std::filesystem::path(::testing::TempDir()) / "piper_scope.csv";
    EXPECT_FALSE(save_csv(file.string(), recorded()));
    EXPECT_GT(std::filesystem::file_size(file), 0u);
    std::filesystem::remove(file);
    EXPECT_EQ(save_csv((file / "missing" / "scope.csv").string(), recorded()), std::errc::no_such_file_or_directory);
    if (std::filesystem::exists("/dev/full"))
    {
        EXPECT_EQ(save_csv("/dev/full", recorded()), std::errc::no_space_on_device);
    }
}
