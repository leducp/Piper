#ifndef PIPER_COMMANDS_STAGES_H
#define PIPER_COMMANDS_STAGES_H

#include <optional>
#include <string>
#include <vector>

#include "piper/command.h"
#include "piper/commands/set_field.h"
#include "piper/stage.h"

namespace piper
{
    class AddStageCommand : public Command
    {
    public:
        explicit AddStageCommand(Stage const& stage) : stage_(stage) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        Stage stage_;
        bool  added_{false};
    };

    class RemoveStageCommand : public Command
    {
    public:
        explicit RemoveStageCommand(std::string const& name) : name_(name) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        std::string             name_;
        std::optional<Stage>    snapshot_;
        std::size_t             original_index_{0};
    };

    class MoveStageCommand : public Command
    {
    public:
        MoveStageCommand(std::string const& name, std::string const& target)
            : name_(name), target_(target) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        std::string                name_;
        std::string                target_;
        std::vector<std::string>   before_order_;
        bool                       captured_{false};
    };

    using SetStageColorCommand = SetFieldCommand<
        rgba, &find_stage, &Stage::color, &Graph::set_stage_color,
        Affects::Display, Merge::No, std::string>;
}

#endif
