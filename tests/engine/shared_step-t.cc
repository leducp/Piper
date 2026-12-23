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
using piper::engine::Engine;
using piper::engine::EngineError;
using piper::engine::hash_name;
using piper::engine::Step;
using piper::engine::StepRegistry;

namespace piper_engine_test
{
    // One device instance serves multiple engines. Each engine has its own
    // wiring; the device's output storage and state are shared.
    class SharedDeviceStep final : public Step
    {
    public:
        static constexpr auto READ  = hash_name("read");
        static constexpr auto WRITE = hash_name("write");

        std::error_code declare_io() override
        {
            declare_output<double>("measured", measured_);
            // Optional: the monitor pipeline wires only "measured" and
            // leaves "command" unwired; build() must not flag it.
            declare_input<double>("command", /*optional=*/true);
            return {};
        }

        std::error_code compute(piper::engine::HashedString current) override
        {
            if (current.id == READ)
            {
                measured_ = state_;
            }
            else if (current.id == WRITE and input<double>("command"))
            {
                state_ = *input<double>("command");
            }
            return {};
        }

        double state() const { return state_; }

    private:
        double state_{0.0};
        double measured_{0.0};
    };

    class SourceStep final : public Step
    {
    public:
        std::error_code declare_io() override { declare_output<double>("out", value_); return {}; }
        std::error_code compute(piper::engine::HashedString) override { return {}; }
        void set(double v) { value_ = v; }

    private:
        double value_{0.0};
    };

    class SinkStep final : public Step
    {
    public:
        std::error_code declare_io() override { declare_input<double>("in"); return {}; }
        std::error_code compute(piper::engine::HashedString) override { last_ = *input<double>("in"); return {}; }
        double last() const { return last_; }

    private:
        double last_{0.0};
    };

    NodeType device_meta()
    {
        NodeType nt;
        nt.type       = "shared_device";
        nt.category   = "test";
        nt.attributes = {
            { "measured", "double", AttributeSpec::Role::Output, "" },
            { "command",  "double", AttributeSpec::Role::Input,  "", true },
        };
        return nt;
    }

    NodeType source_meta()
    {
        NodeType nt;
        nt.type       = "test_source";
        nt.category   = "test";
        nt.attributes = { { "out", "double", AttributeSpec::Role::Output, "" } };
        return nt;
    }

    NodeType sink_meta()
    {
        NodeType nt;
        nt.type       = "test_sink";
        nt.category   = "test";
        nt.attributes = { { "in", "double", AttributeSpec::Role::Input, "" } };
        return nt;
    }
}

// The second build must preserve the first engine's wiring. Interleaved
// ticks must use each engine's wiring while sharing the device's state.
TEST(EngineSharedStep, OneLiveInstanceServesTwoEngines)
{
    using namespace piper_engine_test;

    auto device = std::make_shared<SharedDeviceStep>();

    StepRegistry sr;
    sr.add("shared_device", [device] { return device; });
    sr.add("test_source",   [] { return std::make_shared<SourceStep>(); });
    sr.add("test_sink",     [] { return std::make_shared<SinkStep>(); });

    // Control pipeline: source(control) -> device.command[write].
    Graph control;
    control.add_stage(piper::Stage{ "read",    0xFFFFFFFFu });
    control.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });
    control.add_stage(piper::Stage{ "write",   0xFFFFFFFFu });
    auto src_id  = control.add_node(source_meta(), "source", "control", Point{ 0.f, 0.f });
    auto dev_a   = control.add_node(device_meta(), "device", "read",    Point{ 1.f, 0.f });
    ASSERT_FALSE(control.set_attr_stages(dev_a, "command", { "write" }));
    EXPECT_TRUE(control.add_link(PinRef{ src_id, "out" }, PinRef{ dev_a, "command" }, "double"));

    // Monitor pipeline: device.measured[read] -> sink(control).
    Graph monitor;
    monitor.add_stage(piper::Stage{ "read",    0xFFFFFFFFu });
    monitor.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });
    auto dev_b  = monitor.add_node(device_meta(), "device", "read",    Point{ 0.f, 1.f });
    auto snk_id = monitor.add_node(sink_meta(),   "sink",   "control", Point{ 1.f, 1.f });
    EXPECT_TRUE(monitor.add_link(PinRef{ dev_b, "measured" }, PinRef{ snk_id, "in" }, "double"));

    Engine control_engine;
    auto res_a = control_engine.build(control, sr);
    std::string build_error_a;
    if (not res_a.diagnostics.empty())
    {
        build_error_a = res_a.diagnostics.front().message;
    }
    ASSERT_TRUE(res_a.ok) << build_error_a;

    Engine monitor_engine;
    auto res_b = monitor_engine.build(monitor, sr);
    std::string build_error_b;
    if (not res_b.diagnostics.empty())
    {
        build_error_b = res_b.diagnostics.front().message;
    }
    ASSERT_TRUE(res_b.ok) << build_error_b;

    EXPECT_EQ(control_engine.step_for(dev_a), device.get());
    EXPECT_EQ(monitor_engine.step_for(dev_b), device.get());

    auto* source = dynamic_cast<SourceStep*>(control_engine.step_for(src_id));
    auto* sink   = dynamic_cast<SinkStep*>(monitor_engine.step_for(snk_id));
    ASSERT_NE(source, nullptr);
    ASSERT_NE(sink,   nullptr);

    // Cycle 1: command 3.5 through the control pipeline, observe it in
    // the monitor pipeline on the next read.
    source->set(3.5);
    control_engine.play();                     // write: device.state <- 3.5
    EXPECT_DOUBLE_EQ(device->state(), 3.5);    // control wiring survives the monitor build
    monitor_engine.play();                     // read: measured <- state; sink sees it
    EXPECT_DOUBLE_EQ(sink->last(), 3.5);       // monitor wiring resolved

    // Cycle 2: interleaved ticks keep resolving against the right engine.
    source->set(-1.25);
    control_engine.play();
    monitor_engine.play();
    EXPECT_DOUBLE_EQ(device->state(), -1.25);
    EXPECT_DOUBLE_EQ(sink->last(), -1.25);
}

// The device is bound to the engine that used it last; a lookup through one
// engine must not depend on that binding.
TEST(EngineSharedStep, OutputLookupStaysInItsEngine)
{
    using namespace piper_engine_test;

    auto device = std::make_shared<SharedDeviceStep>();
    StepRegistry sr;
    sr.add("shared_device", [device] { return device; });

    Graph g;
    g.add_stage(piper::Stage{ "read", 0xFFFFFFFFu });
    auto const dev = g.add_node(device_meta(), "device", "read", Point{});
    // A distinct id for the device in the second engine.
    Graph other;
    other.add_stage(piper::Stage{ "read", 0xFFFFFFFFu });
    other.add_node(source_meta(), "unused", "", Point{});
    auto const other_dev = other.add_node(device_meta(), "device", "read", Point{});
    sr.add("test_source", [] { return std::make_shared<SourceStep>(); });

    Engine a;
    ASSERT_TRUE(a.build(g, sr).ok);
    auto b = std::make_unique<Engine>();
    ASSERT_TRUE(b->build(other, sr).ok);

    a.play();
    b->play();
    double const* measured = a.output<double>(dev, "measured").value_or(nullptr);
    ASSERT_NE(measured, nullptr);
    EXPECT_EQ(b->output<double>(other_dev, "measured"), measured);
    EXPECT_EQ(a.output<double>(other_dev, "measured").error(), EngineError::UnknownPin);

    b.reset();
    EXPECT_EQ(a.output<double>(dev, "measured"), measured);
    EXPECT_EQ(a.output<float>(dev, "measured").error(), EngineError::WrongType);
    EXPECT_EQ(a.output<double>(dev, "nope").error(), EngineError::UnknownPin);
}
