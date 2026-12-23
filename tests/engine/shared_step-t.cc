#include <gtest/gtest.h>

#include <memory>

#include "engine_rig.h"

using piper::AttributeSpec;
using piper::NodeType;
using piper::engine::Engine;
using piper::engine::EngineError;
using piper::engine::hash_name;
using piper::engine::Step;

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

    NodeType shared_device_type()
    {
        return make_type("shared_device", {
            { "measured", "double", AttributeSpec::Role::Output, "" },
            { "command",  "double", AttributeSpec::Role::Input,  "", true },
        });
    }

    // The device is shared between rigs.
    struct DeviceRig : EngineRig
    {
        DeviceRig(std::shared_ptr<SharedDeviceStep> const& device, std::vector<std::string> const& stages)
            : EngineRig(stages)
        {
            steps.add("shared_device", [device] { return device; });
            add_step<SourceStep>("test_source");
            add_step<SinkStep>("test_sink");
        }
    };
}

// The second build must preserve the first engine's wiring. Interleaved
// ticks must use each engine's wiring while sharing the device's state.
TEST(EngineSharedStep, OneLiveInstanceServesTwoEngines)
{
    using namespace piper_engine_test;

    auto device = std::make_shared<SharedDeviceStep>();

    // Control pipeline: source(control) -> device.command[write].
    DeviceRig control(device, { "read", "control", "write" });
    auto const src_id = control.add(make_type("test_source", { { "out", "double", AttributeSpec::Role::Output, "" } }),
                                    "source", {}, "control");
    auto const dev_a = control.add(shared_device_type(), "device");
    ASSERT_FALSE(control.graph.set_attr_stages(dev_a, "command", { "write" }));
    control.link({ src_id, "out" }, { dev_a, "command" });

    // Monitor pipeline: device.measured[read] -> sink(control).
    DeviceRig monitor(device, { "read", "control" });
    auto const dev_b  = monitor.add(shared_device_type(), "device");
    auto const snk_id = monitor.add(make_type("test_sink", { { "in", "double", AttributeSpec::Role::Input, "" } }),
                                    "sink", {}, "control");
    monitor.link({ dev_b, "measured" }, { snk_id, "in" });

    ASSERT_TRUE(control.build());
    ASSERT_TRUE(monitor.build());
    EXPECT_EQ(control.engine.step_for(dev_a), device.get());
    EXPECT_EQ(monitor.engine.step_for(dev_b), device.get());

    auto* source = dynamic_cast<SourceStep*>(control.engine.step_for(src_id));
    auto* sink   = dynamic_cast<SinkStep*>(monitor.engine.step_for(snk_id));
    ASSERT_NE(source, nullptr);
    ASSERT_NE(sink,   nullptr);

    // Cycle 1: command 3.5 through the control pipeline, observe it in
    // the monitor pipeline on the next read.
    source->set(3.5);
    control.engine.play();                     // write: device.state <- 3.5
    EXPECT_DOUBLE_EQ(device->state(), 3.5);    // control wiring survives the monitor build
    monitor.engine.play();                     // read: measured <- state; sink sees it
    EXPECT_DOUBLE_EQ(sink->last(), 3.5);       // monitor wiring resolved

    // Cycle 2: interleaved ticks keep resolving against the right engine.
    source->set(-1.25);
    control.engine.play();
    monitor.engine.play();
    EXPECT_DOUBLE_EQ(device->state(), -1.25);
    EXPECT_DOUBLE_EQ(sink->last(), -1.25);
}

// The device is bound to the engine that used it last; a lookup through one
// engine must not depend on that binding.
TEST(EngineSharedStep, OutputLookupStaysInItsEngine)
{
    using namespace piper_engine_test;

    auto device = std::make_shared<SharedDeviceStep>();
    DeviceRig rig(device, { "read" });
    auto const dev = rig.add(shared_device_type(), "device");
    // A distinct id for the device in the second engine.
    DeviceRig other(device, { "read" });
    other.add("constant<double>", "unused");
    auto const other_dev = other.add(shared_device_type(), "device");

    Engine& a = rig.engine;
    ASSERT_TRUE(rig.build());
    auto b = std::make_unique<Engine>();
    ASSERT_TRUE(b->build(other.graph, other.steps).ok);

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
