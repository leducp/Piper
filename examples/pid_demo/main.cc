#include <cmath>

#include "runner.h"

namespace pid_demo
{
    constexpr int profile_ticks = 1000;   // switch profiles every 1 s

    char const* profile_at(int tick)
    {
        constexpr char const* order[] = { "tight", "loose", "bypass" };
        return order[(tick / profile_ticks) % 3];
    }

    // Square setpoint, period 2 s, amplitude 1.
    float square_setpoint(double t)
    {
        if (std::fmod(t, 2.0) < 1.0) { return 1.0f; }
        return -1.0f;
    }

    std::error_code drive(piper::engine::Engine& engine, int tick)
    {
        if (tick % profile_ticks == 0)
        {
            if (std::error_code const error = engine.set_profile(profile_at(tick)))
            {
                return error;
            }
        }
        // A real host looks the input up once, after the build.
        auto const command = engine.input<float>("command");
        if (not command)
        {
            return command.error();
        }
        **command = square_setpoint(tick * piper_demo::tick_period);
        return {};
    }
}

int main(int argc, char** argv)
{
    piper_demo::Demo const demo{ "pid_demo", { "probe_command", "probe_pid_out", "probe_measured" }, pid_demo::drive };
    return piper_demo::run(demo, argc, argv);
}
