#ifndef PIPER_COMMANDS_COMPOSITE_H
#define PIPER_COMMANDS_COMPOSITE_H

#include <memory>
#include <utility>
#include <vector>

#include "piper/command.h"

namespace piper
{
    class CompositeCommand : public Command
    {
    public:
        explicit CompositeCommand(std::vector<std::unique_ptr<Command>> children)
            : children_(std::move(children)) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;
        bool affects_execution() const override;

        std::size_t size() const { return children_.size(); }

    private:
        std::vector<std::unique_ptr<Command>> children_;
    };
}

#endif
