#include <gtest/gtest.h>

#include <memory>
#include <system_error>
#include <vector>

#include "piper/graph.h"
#include "piper/node_type.h"
#include "piper/profile.h"
#include "piper/stage.h"

#include "piper/engine/engine.h"
#include "piper/engine/registry.h"
#include "piper/engine/step.h"

using piper::Graph;
using piper::Point;
using piper::Profile;
using piper::engine::Engine;
using piper::engine::HashedString;
using piper::engine::StepRegistry;

namespace piper_engine_test
{
    // Fails with EPIPE where told to.
    class FailingStep final : public piper::engine::Step
    {
    public:
        std::error_code on_mode_change(HashedString mode) override
        {
            if (fail_mode and mode == "other")
            {
                return std::make_error_code(std::errc::broken_pipe);
            }
            return {};
        }
        std::error_code compute(HashedString) override
        {
            if (fail_compute)
            {
                return std::make_error_code(std::errc::broken_pipe);
            }
            ++ticks;
            return {};
        }

        bool fail_mode{false};
        bool fail_compute{false};
        int  ticks{0};
    };

    // first [read], failing [read], last [write], in run order.
    struct FailingPipeline
    {
        Graph        graph;
        StepRegistry steps;
        Engine       engine;
        std::vector<std::shared_ptr<FailingStep>> made;
        std::vector<piper::NodeId>                ids;

        FailingPipeline()
        {
            steps.add("failing", [this] { return made.emplace_back(std::make_shared<FailingStep>()); });
            graph.add_stage(piper::Stage{ "read",  0xFFFFFFFFu });
            graph.add_stage(piper::Stage{ "write", 0xFFFFFFFFu });
            piper::NodeType nt;
            nt.type = "failing";
            for (char const* stage : { "read", "read", "write" })
            {
                ids.push_back(graph.add_node(nt, "f", stage, Point{}));
                graph.add_node_mode(ids.back(), "other", std::size_t(-1));
            }
            Profile other;
            other.name = "other";
            for (piper::NodeId id : ids)
            {
                other.per_node[id] = "other";
            }
            graph.add_profile(other);
        }
    };
}

TEST(EngineErrors, ATickStopsAtTheFailingStep)
{
    piper_engine_test::FailingPipeline p;
    EXPECT_EQ(p.engine.tick("read"), piper::engine::EngineError::NotBuilt);
    EXPECT_EQ(p.engine.play(),       piper::engine::EngineError::NotBuilt);
    ASSERT_TRUE(p.engine.build(p.graph, p.steps).ok);
    EXPECT_FALSE(p.engine.play());
    EXPECT_EQ(p.engine.failed_node(), piper::invalid_node_id);

    p.made[1]->fail_compute = true;
    EXPECT_EQ(p.engine.tick("read"), std::errc::broken_pipe);
    EXPECT_EQ(p.engine.failed_node(), p.ids[1]);
    EXPECT_EQ(p.engine.play(), std::errc::broken_pipe);
    EXPECT_EQ(p.made[0]->ticks, 3);
    EXPECT_EQ(p.made[1]->ticks, 1);
    EXPECT_EQ(p.made[2]->ticks, 1);

    // Like a throwing step, it does not stop the engine for good.
    p.made[1]->fail_compute = false;
    EXPECT_FALSE(p.engine.play());
    EXPECT_EQ(p.made[2]->ticks, 2);
    EXPECT_EQ(p.engine.tick("nowhere"), piper::engine::EngineError::UnknownStage);
}

TEST(EngineErrors, AFailingModeChangeStopsTheEngine)
{
    piper_engine_test::FailingPipeline p;
    ASSERT_TRUE(p.engine.build(p.graph, p.steps).ok);
    p.made[2]->fail_mode = true;
    EXPECT_EQ(p.engine.set_profile("other"), std::errc::broken_pipe);
    EXPECT_EQ(p.engine.failed_node(), p.ids[2]);
    EXPECT_EQ(p.engine.play(), piper::engine::EngineError::NotBuilt);
}

TEST(EngineErrors, CompareEqualToTheStandardConditions)
{
    using piper::engine::EngineError;
    for (EngineError e : { EngineError::UnknownProfile, EngineError::UnwiredInput, EngineError::UnknownPin,
                           EngineError::UnknownMember, EngineError::UnknownExternal, EngineError::UnknownStage })
    {
        EXPECT_EQ(make_error_code(e), std::errc::no_such_file_or_directory);
    }
    EXPECT_EQ(make_error_code(EngineError::WrongType),      std::errc::invalid_argument);
    EXPECT_EQ(make_error_code(EngineError::InvalidMember),  std::errc::invalid_argument);
    EXPECT_EQ(make_error_code(EngineError::DuplicateStep),  std::errc::file_exists);
    EXPECT_EQ(make_error_code(EngineError::DuplicateInput), std::errc::file_exists);
    EXPECT_EQ(make_error_code(EngineError::NotBuilt),       std::errc::operation_not_permitted);
}
