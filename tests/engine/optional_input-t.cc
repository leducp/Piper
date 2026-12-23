#include <gtest/gtest.h>

#include <memory>

#include "piper/attribute.h"
#include "piper/graph.h"
#include "piper/node_type.h"
#include "piper/stage.h"

#include "piper/engine/engine.h"
#include "piper/engine/registry.h"
#include "piper/engine/step.h"

using piper::AttributeSpec;
using piper::Graph;
using piper::NodeType;
using piper::PinRef;
using piper::Point;
using piper::engine::BuildDiagnostic;
using piper::engine::Engine;
using piper::engine::Step;
using piper::engine::StepRegistry;

namespace piper_engine_test
{
    class OptionalCommandStep final : public Step
    {
    public:
        std::error_code declare_io() override
        {
            declare_output<double>("out", out_);
            declare_input<double>("command", /*optional=*/true);
            return {};
        }

        std::error_code compute(piper::engine::HashedString) override
        {
            if (input<double>("command"))
            {
                out_ = *input<double>("command");
            }
            else
            {
                out_ = fallback_;
            }
            return {};
        }

        double out() const { return out_; }

    private:
        double out_{0.0};
        double fallback_{-1.0};
    };

    class RequiredCommandStep final : public Step
    {
    public:
        std::error_code declare_io() override
        {
            declare_output<double>("out", out_);
            declare_input<double>("command");
            return {};
        }

        std::error_code compute(piper::engine::HashedString) override
        {
            out_ = *input<double>("command");
            return {};
        }

    private:
        double out_{0.0};
    };

    NodeType command_meta(char const* type, bool optional)
    {
        NodeType nt;
        nt.type       = type;
        nt.category   = "test";
        nt.attributes = {
            { "out",     "double", AttributeSpec::Role::Output, "" },
            { "command", "double", AttributeSpec::Role::Input,  "", optional },
        };
        return nt;
    }
}

TEST(EngineOptionalInput, OptionalUnwiredInputBuildsAndReadsSafely)
{
    using namespace piper_engine_test;

    auto step = std::make_shared<OptionalCommandStep>();

    StepRegistry sr;
    sr.add("optional_command", [step] { return step; });

    Graph g;
    g.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });
    auto id = g.add_node(command_meta("optional_command", true), "dev", "control", Point{ 0.f, 0.f });
    (void)id;

    Engine e;
    auto res = e.build(g, sr);

    std::string build_error = "no diagnostics";
    if (not res.diagnostics.empty())
    {
        build_error = res.diagnostics.front().message;
    }
    ASSERT_TRUE(res.ok) << build_error;
    EXPECT_TRUE(res.diagnostics.empty());

    // compute() must not throw on the unwired optional pin; it falls back.
    e.play();
    EXPECT_DOUBLE_EQ(step->out(), -1.0);
}

TEST(EngineOptionalInput, RequiredUnwiredInputFailsBuild)
{
    using namespace piper_engine_test;

    auto step = std::make_shared<RequiredCommandStep>();

    StepRegistry sr;
    sr.add("required_command", [step] { return step; });

    Graph g;
    g.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });
    g.add_node(command_meta("required_command", false), "dev", "control", Point{ 0.f, 0.f });

    Engine e;
    auto res = e.build(g, sr);

    EXPECT_FALSE(res.ok);
    bool flagged_command = false;
    for (auto const& d : res.diagnostics)
    {
        if (d.kind == BuildDiagnostic::Kind::UnresolvedInput and d.attr_name == "command")
        {
            flagged_command = true;
        }
    }
    EXPECT_TRUE(flagged_command) << "required 'command' should fail the build";
}
