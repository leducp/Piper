#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <utility>

#include "piper/attribute.h"
#include "piper/graph.h"
#include "piper/node_type.h"
#include "piper/stage.h"

#include "piper/engine/engine.h"
#include "piper/engine/registry.h"
#include "piper/engine/step.h"

namespace piper_step_lifetime_test
{
    using piper::AttributeSpec;
    using piper::engine::Engine;
    using piper::engine::EngineError;
    using piper::engine::HashedString;
    using piper::engine::Step;
    using piper::engine::StepRegistry;

    class Device final : public Step
    {
    public:
        ~Device() override
        {
            if (on_destroy)
            {
                on_destroy();
            }
        }

        std::error_code declare_io() override { return declare_output<double>("out", out_); }
        std::error_code compute(HashedString) override
        {
            out_ += 1.0;
            return {};
        }

        std::function<void()> on_destroy;

    private:
        double out_{0.0};
    };

    piper::Graph device_graph()
    {
        piper::NodeType type;
        type.type       = "device";
        type.attributes = { { "out",  "double", AttributeSpec::Role::Output, "" },
                            { "gain", "double", AttributeSpec::Role::Member, "2" } };
        piper::Graph graph;
        graph.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });
        graph.add_node(type, "device", "control", piper::Point{});
        return graph;
    }

    void expect_unbound(Step const& step)
    {
        EXPECT_EQ(step.member("gain").error(), EngineError::NotBuilt);
        EXPECT_EQ(step.output<double>("out").error(), EngineError::NotBuilt);
        EXPECT_EQ(step.now().error(), EngineError::NotBuilt);
        EXPECT_EQ(step.current_mode().error(), EngineError::NotBuilt);
    }

    class StepLifetime : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            steps_.add("device", [this] { return device_; });
        }

        piper::Graph            graph_{device_graph()};
        piper::NodeId           id_{graph_.nodes().front().id};
        std::shared_ptr<Device> device_{std::make_shared<Device>()};
        StepRegistry            steps_;
    };

    TEST_F(StepLifetime, SharedStepOutlivesTheLastEngineThatBoundIt)
    {
        Engine first;
        ASSERT_TRUE(first.build(graph_, steps_).ok);
        {
            Engine second;
            ASSERT_TRUE(second.build(graph_, steps_).ok);
            EXPECT_TRUE(device_->member("gain"));
        }
        expect_unbound(*device_);

        EXPECT_FALSE(first.play());
        EXPECT_EQ(device_->member("gain")->get(), "2");
    }

    TEST_F(StepLifetime, DestroyingAnotherEngineKeepsTheBinding)
    {
        Engine first;
        ASSERT_TRUE(first.build(graph_, steps_).ok);
        {
            Engine second;
            ASSERT_TRUE(second.build(graph_, steps_).ok);
            EXPECT_FALSE(first.play());
        }
        EXPECT_EQ(device_->member("gain")->get(), "2");
    }

    TEST_F(StepLifetime, StepOutlivesARebuildWithoutIt)
    {
        Engine engine;
        ASSERT_TRUE(engine.build(graph_, steps_).ok);
        EXPECT_EQ(engine.shared_step_for(id_), device_);
        EXPECT_EQ(engine.shared_step_for(id_ + 1), nullptr);
        ASSERT_TRUE(engine.build(piper::Graph{}, steps_).ok);
        expect_unbound(*device_);
    }

    TEST_F(StepLifetime, StepFollowsAMovedEngine)
    {
        auto source = std::make_unique<Engine>();
        ASSERT_TRUE(source->build(graph_, steps_).ok);
        Engine moved{ std::move(*source) };
        source.reset();
        EXPECT_EQ(device_->member("gain")->get(), "2");
        EXPECT_TRUE(device_->now());
        EXPECT_FALSE(moved.play());
        EXPECT_DOUBLE_EQ(*device_->output<double>("out"), 1.0);

        moved = Engine{};
        expect_unbound(*device_);
    }

    TEST_F(StepLifetime, DestructorOfAStepReachesItsEngine)
    {
        Engine engine;
        ASSERT_TRUE(engine.build(graph_, steps_).ok);
        int destroyed = 0;
        device_->on_destroy = [&]
        {
            ++destroyed;
            EXPECT_EQ(engine.step_for(id_), nullptr);
            EXPECT_EQ(engine.play(), EngineError::NotBuilt);
        };
        device_.reset();
        ASSERT_TRUE(engine.build(piper::Graph{}, StepRegistry{}).ok);
        EXPECT_EQ(destroyed, 1);
    }
}
