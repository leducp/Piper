#include <algorithm>
#include <exception>
#include <filesystem>

#include "piper/app/node_packs.h"

#include "piper/app/settings.h"
#include "piper/file.h"
#include "piper/registry.h"
#include "piper/serialize_v2.h"

namespace piper::studio
{
    NodePackLoadResult load_node_pack(std::string const& path,
                                       piper::NodeRegistry& reg)
    {
        NodePackLoadResult r;
        result<std::string> const text = read_file(path);
        if (not text)
        {
            r.errors.push_back(path + ": cannot open");
            return r;
        }
        try
        {
            piper::v2::RegistryLoadResult const loaded =
                piper::v2::deserialize_registry(*text);
            for (auto const& d : loaded.diagnostics)
            {
                r.warnings.push_back(path + ": " + d.message);
            }
            for (auto const* nt : loaded.registry.all())
            {
                std::string const lib{ loaded.registry.library_of(nt->type) };
                if (reg.add(lib, *nt)) { ++r.skipped; }
                else                   { ++r.added; }
            }
        }
        catch (std::exception const& e)
        {
            r.errors.push_back(path + ": " + e.what());
        }
        return r;
    }

    NodePackLoadResult auto_load_node_packs(piper::NodeRegistry& reg)
    {
        NodePackLoadResult r;
        std::string const dir = user_path("XDG_CONFIG_HOME", "/.config", "nodes");
        if (dir.empty()) { return r; }
        std::error_code ec;
        if (not std::filesystem::is_directory(dir, ec)) { return r; }

        std::vector<std::filesystem::path> files;
        for (auto const& entry :
             std::filesystem::directory_iterator{dir, ec})
        {
            if (ec) { break; }
            if (not entry.is_regular_file()) { continue; }
            auto const ext = entry.path().extension().string();
            if (ext == ".json" or ext == ".JSON")
            {
                files.push_back(entry.path());
            }
        }
        std::sort(files.begin(), files.end());

        for (auto const& p : files)
        {
            NodePackLoadResult sub = load_node_pack(p.string(), reg);
            r.added   += sub.added;
            r.skipped += sub.skipped;
            r.errors.insert(r.errors.end(),
                            sub.errors.begin(), sub.errors.end());
            r.warnings.insert(r.warnings.end(),
                              sub.warnings.begin(), sub.warnings.end());
        }
        return r;
    }
}
