#include <exception>
#include <system_error>

#include "piper/app/live_engine.h"

namespace piper::studio
{
    std::string activate_profile(piper::engine::Engine& engine, std::string_view profile)
    {
        try
        {
            std::error_code const err = engine.set_profile(profile);
            if (err)
            {
                return err.message();
            }
        }
        catch (std::exception const& e)
        {
            return std::string{ "on_mode_change threw: " } + e.what();
        }
        catch (...)
        {
            return "on_mode_change threw an unknown exception";
        }
        return {};
    }
}
