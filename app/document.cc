#include "piper/app/document.h"

#include <utility>

#include "piper/app/autosave.h"
#include "piper/app/settings.h"
#include "piper/file.h"
#include "piper/serialize_v2.h"
#include "piper/stage.h"

namespace piper::studio
{
    Document::Document(piper::Theme const&        theme,
                       piper::NodeRegistry const& registry)
        : adapter(graph, registry, theme)
        , editor(adapter)
    {
    }

    void Document::edit(std::unique_ptr<Command> command)
    {
        command_stack.push(std::move(command), graph);
        edited();
    }

    void Document::edited()
    {
        dirty      = true;
        lint_dirty = true;
        if (find_stage(graph, current_stage) == nullptr)
        {
            current_stage.clear();
            adapter.set_current_stage(current_stage);
        }
        adapter.rebuild();
    }

    Document* find_document(Documents const& documents, std::string const& path)
    {
        std::string const key = settings_file_key(path);
        for (auto const& doc : documents)
        {
            if (not doc->file->path.empty() and settings_file_key(doc->file->path) == key)
            {
                return doc.get();
            }
        }
        return nullptr;
    }

    std::error_code save_document(Documents const& documents, Document const& doc, std::string const& path)
    {
        Document const* shown = find_document(documents, path);
        if (shown != nullptr and shown->file != doc.file)
        {
            return std::make_error_code(std::errc::device_or_resource_busy);
        }

        std::vector<std::string> pipelines = doc.file->pipelines;
        for (auto const& tab : documents)
        {
            if (tab->file == doc.file)
            {
                pipelines[tab->file_index] = v2::serialize(tab->graph, tab->pipeline_name);
            }
        }
        if (std::error_code const error = write_file(path, v2::join_bundles(pipelines), Backup::Yes))
        {
            return error;
        }

        doc.file->path      = path;
        doc.file->pipelines = std::move(pipelines);
        for (auto const& tab : documents)
        {
            if (tab->file == doc.file)
            {
                tab->dirty = false;
                autosave_remove(*tab);
            }
        }
        return {};
    }
}
