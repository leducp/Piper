#include <gtest/gtest.h>

#include <memory>
#include <stdexcept>
#include <system_error>
#include <vector>

#include "engine_rig.h"

using piper::Profile;
using piper::engine::HashedString;

namespace piper_engine_test
{
    // Fails with EPIPE, or throws, where told to.
    class FailingStep final : public piper::engine::Step
    {
    public:
        std::error_code on_mode_change(HashedString mode) override
        {
            if (fail_mode and mode == "other")
            {
                if (throws)
                {
                    throw std::runtime_error("mode");
                }
                return std::make_error_code(std::errc::broken_pipe);
            }
            return {};
        }
        std::error_code compute(HashedString) override
        {
            if (fail_compute)
            {
                if (throws)
                {
                    throw std::runtime_error("compute");
                }
                return std::make_error_code(std::errc::broken_pipe);
            }
            ++ticks;
            return {};
        }

        bool fail_mode{false};
        bool fail_compute{false};
        bool throws{false};
        int  ticks{0};
    };

    // first [read], failing [read], last [write], in run order.
    struct FailingPipeline : EngineRig
    {
        std::vector<std::shared_ptr<FailingStep>> made;
        std::vector<piper::NodeId>                ids;

        FailingPipeline() : EngineRig({ "read", "write" })
        {
            steps.add("failing", [this] { return made.emplace_back(std::make_shared<FailingStep>()); });
            for (char const* stage : { "read", "read", "write" })
            {
                ids.push_back(add(make_type("failing", {}), "f", {}, stage));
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
    ASSERT_TRUE(p.build());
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
    ASSERT_TRUE(p.build());
    p.made[2]->fail_mode = true;
    EXPECT_EQ(p.engine.set_profile("other"), std::errc::broken_pipe);
    EXPECT_EQ(p.engine.failed_node(), p.ids[2]);
    EXPECT_EQ(p.engine.play(), piper::engine::EngineError::NotBuilt);
    p.made[2]->fail_mode = false;
    EXPECT_EQ(p.engine.set_profile("default"), piper::engine::EngineError::NotBuilt);
    ASSERT_TRUE(p.build());
    EXPECT_FALSE(p.engine.set_profile("other"));
    EXPECT_FALSE(p.engine.play());
}

TEST(EngineErrors, AStepThatThrowsIsTheFailedNode)
{
    piper_engine_test::FailingPipeline p;
    ASSERT_TRUE(p.build());
    p.made[0]->fail_compute = true;
    EXPECT_EQ(p.engine.play(), std::errc::broken_pipe);
    p.made[0]->fail_compute = false;

    p.made[1]->throws       = true;
    p.made[1]->fail_compute = true;
    EXPECT_THROW(p.engine.play(), std::runtime_error);
    EXPECT_EQ(p.engine.failed_node(), p.ids[1]);

    p.made[2]->throws    = true;
    p.made[2]->fail_mode = true;
    EXPECT_THROW(p.engine.set_profile("other"), std::runtime_error);
    EXPECT_EQ(p.engine.failed_node(), p.ids[2]);
}

TEST(EngineErrors, AThrowingFactoryFailsTheBuild)
{
    piper_engine_test::EngineRig rig;
    rig.steps.add("broken", []() -> std::shared_ptr<piper::engine::Step> { throw std::runtime_error("no such motor"); });
    piper::NodeId const id = rig.add(piper_engine_test::make_type("broken", {}), "motor");
    ASSERT_NO_THROW(EXPECT_FALSE(rig.build()));
    ASSERT_EQ(rig.diagnostics.size(), 1u);
    EXPECT_EQ(rig.diagnostics[0].kind, piper::engine::BuildDiagnostic::Kind::UnknownStepFactory);
    EXPECT_EQ(rig.diagnostics[0].node_id, id);
    EXPECT_NE(rig.diagnostics[0].message.find("no such motor"), std::string::npos);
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
