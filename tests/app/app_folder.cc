#include <gtest/gtest.h>

#include <cstdlib>

#include "app_folder.h"
#include "piper/file.h"
#include "piper/serialize_v2.h"

void redirect(char const* variable, std::string const& folder)
{
#if defined(_WIN32)
    _putenv_s(variable, folder.c_str());
#else
    setenv(variable, folder.c_str(), 1);
#endif
}

AppFolder::AppFolder()
    : dir_(std::filesystem::path(::testing::TempDir())
           / (std::string("piper_app_") + ::testing::UnitTest::GetInstance()->current_test_info()->name()))
{
    std::filesystem::remove_all(dir_);
    std::filesystem::create_directories(dir_);
    redirect("XDG_CONFIG_HOME", path("config"));
    redirect("XDG_DATA_HOME", path("data"));
}

AppFolder::~AppFolder()
{
    std::filesystem::remove_all(dir_);
}

std::vector<std::string> names_in(std::string const& path, piper::NodeRegistry const& registry)
{
    std::vector<std::string> names;
    piper::result<std::string> const text = piper::read_file(path);
    if (not text)
    {
        return { text.error().message() };
    }
    for (auto const& pipeline : piper::v2::deserialize_bundle(*text, registry).pipelines)
    {
        std::string name = pipeline.name + ":";
        for (auto const& node : pipeline.graph.nodes())
        {
            name += " " + node.name;
        }
        names.push_back(name);
    }
    return names;
}
