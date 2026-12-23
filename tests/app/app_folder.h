#ifndef PIPER_TESTS_APP_FOLDER_H
#define PIPER_TESTS_APP_FOLDER_H

#include <filesystem>
#include <string>
#include <vector>

#include "piper/registry.h"

// The settings, autosaves and files of one test, removed with it.
class AppFolder
{
public:
    AppFolder();
    ~AppFolder();
    AppFolder(AppFolder const&)            = delete;
    AppFolder& operator=(AppFolder const&) = delete;

    std::string path(std::string const& name) const { return (dir_ / name).string(); }

private:
    std::filesystem::path dir_;
};

// "pipeline: node node ..." for each pipeline of the file.
std::vector<std::string> names_in(std::string const& path, piper::NodeRegistry const& registry);

#endif
