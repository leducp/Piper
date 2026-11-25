#include <cmath>

#include <gtest/gtest.h>

#include "piper/builtin_nodes.h"
#include "piper/engine/builtin_steps.h"
#include "piper/engine/engine.h"

TEST(EnginePendulum, IntegratesGravityTorqueAndFriction)
{
    piper::NodeRegistry nodes;
    piper::register_builtin_nodes(nodes);
    piper::engine::StepRegistry steps;
    piper::engine::register_builtin_steps(steps);

    piper::Graph graph;
    graph.add_stage({ "plant", 0xFFFFFFFFu });
    auto const source = graph.add_node(*nodes.find("external_input<double>"), "command", "plant", {});
    auto const plant = graph.add_node(*nodes.find("pendulum<double>"), "pendulum", "plant", {});
    ASSERT_TRUE(graph.set_attr_value(source, "value", "command"));
    ASSERT_TRUE(graph.set_attr_value(plant, "l", "2.0"));
    ASSERT_TRUE(graph.set_attr_value(plant, "initial_theta", "0.1"));
    ASSERT_TRUE(graph.set_attr_value(plant, "dt", "0.1"));
    ASSERT_NE(graph.add_link({ source, "out" }, { plant, "torque" }, "double"), piper::invalid_link_id);

    piper::engine::Engine engine;
    ASSERT_TRUE(engine.build(graph, steps).ok);
    auto* const command = engine.input<double>("command");
    auto const* const pendulum = engine.step_for(plant);
    ASSERT_NE(command, nullptr);
    ASSERT_NE(pendulum, nullptr);
    EXPECT_DOUBLE_EQ(pendulum->output<double>("theta"), 0.1);

    constexpr double dt = 0.1;
    constexpr double inertia = 4.0;
    double const first_velocity = dt * 9.81 * std::sin(0.1) / inertia;
    double const first_angle = 0.1 + dt * first_velocity;
    engine.play();
    EXPECT_GT(pendulum->output<double>("theta"), 0.1);
    EXPECT_DOUBLE_EQ(pendulum->output<double>("theta"), first_angle);

    *command = -2.0;
    double const acceleration = (9.81 * std::sin(first_angle) - 2.0 - 0.1 * first_velocity) / inertia;
    double const second_velocity = first_velocity + dt * acceleration;
    engine.play();
    EXPECT_DOUBLE_EQ(pendulum->output<double>("theta"), first_angle + dt * second_velocity);
}
