#include "piper/app/document.h"

#include <utility>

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
        adapter.rebuild();
    }
}
