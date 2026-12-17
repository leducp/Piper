#include <gtest/gtest.h>

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <memory>
#include <new>
#include <string>
#include <string_view>

#include "piper/builtin_nodes.h"
#include "piper/graph.h"
#include "piper/node_type.h"
#include "piper/registry.h"
#include "piper/stage.h"

#include "piper/engine/builtin_steps.h"
#include "piper/engine/engine.h"
#include "piper/engine/registry.h"
#include "piper/engine/step.h"

using piper::AttributeSpec;
using piper::Graph;
using piper::NodeId;
using piper::NodeType;
using piper::PinRef;
using piper::Point;
using piper::engine::Engine;
using piper::engine::HashedString;
using piper::engine::Step;
using piper::engine::StepRegistry;

namespace piper_engine_test
{
    std::atomic<bool>        count_allocations{false};
    std::atomic<std::size_t> allocations{0};
}

// Replaces the global allocator for the whole test binary; counts only while armed.
void* operator new(std::size_t size)
{
    if (piper_engine_test::count_allocations.load(std::memory_order_relaxed))
    {
        piper_engine_test::allocations.fetch_add(1, std::memory_order_relaxed);
    }
    if (size == 0)
    {
        size = 1;
    }
    void* p = std::malloc(size);
    if (p == nullptr)
    {
        throw std::bad_alloc{};
    }
    return p;
}

void* operator new(std::size_t size, std::nothrow_t const&) noexcept
{
    try
    {
        return ::operator new(size);
    }
    catch (...)
    {
        return nullptr;
    }
}

void operator delete(void* p) noexcept
{
    std::free(p);
}

void operator delete(void* p, std::size_t) noexcept
{
    std::free(p);
}

void operator delete(void* p, std::nothrow_t const&) noexcept
{
    std::free(p);
}

namespace piper_engine_test
{
    // Longer than any small-string buffer.
    constexpr std::string_view long_input  = "input_pin_with_a_name_past_the_sso_limit";
    constexpr std::string_view long_output = "output_pin_with_a_name_past_the_sso_limit";
    constexpr std::string_view long_member = "member_with_a_name_well_past_the_sso_limit";

    class LongNames final : public Step
    {
    public:
        void declare_io() override
        {
            declare_input<double>(long_input);
            declare_output<double>(long_output, out_);
        }

        void compute(HashedString) override
        {
            wired       = has_input(long_input);
            member_value = &member(long_member);
            set_output<double>(long_output, input<double>(long_input) + 1.0);
            out_read    = output<double>(long_output);
        }

        bool               wired{false};
        std::string const* member_value{nullptr};
        double             out_read{0.0};

    private:
        double out_{0.0};
    };

    struct LongNameRig
    {
        Graph        graph;
        StepRegistry steps;
        Engine       engine;
        NodeId       step_id{piper::invalid_node_id};

        LongNameRig()
        {
            piper::NodeRegistry nodes;
            piper::register_builtin_nodes(nodes);
            piper::engine::register_builtin_steps(steps);
            steps.add("long_names", [] { return std::make_shared<LongNames>(); });

            graph.add_stage(piper::Stage{ "control", 0xFFFFFFFFu });

            NodeType nt;
            nt.type       = "long_names";
            nt.category   = "test";
            nt.attributes = {
                { std::string{ long_input },  "double", AttributeSpec::Role::Input,  "" },
                { std::string{ long_output }, "double", AttributeSpec::Role::Output, "" },
                { std::string{ long_member }, "double", AttributeSpec::Role::Member, "4.25" },
            };
            auto const source = graph.add_node(*nodes.find("constant<double>"), "source", "control", Point{ 0.0f, 0.0f });
            graph.set_attr_value(source, "value", "2.5");
            step_id = graph.add_node(nt, "long", "control", Point{ 1.0f, 0.0f });
            graph.add_link(PinRef{ source, "out" }, PinRef{ step_id, std::string{ long_input } }, "double");
        }

        LongNames& step()
        {
            return dynamic_cast<LongNames&>(*engine.step_for(step_id));
        }
    };
}

TEST(NameLookup, LongPinAndMemberNames)
{
    piper_engine_test::LongNameRig rig;
    ASSERT_TRUE(rig.engine.build(rig.graph, rig.steps).ok);

    rig.engine.tick("control");

    auto const& step = rig.step();
    EXPECT_TRUE(step.wired);
    ASSERT_NE(step.member_value, nullptr);
    EXPECT_EQ(*step.member_value, "4.25");
    EXPECT_DOUBLE_EQ(step.out_read, 3.5);
    EXPECT_DOUBLE_EQ(rig.step().output<double>(piper_engine_test::long_output), 3.5);
}

TEST(NameLookup, TickWithLongNamesDoesNotAllocate)
{
    piper_engine_test::LongNameRig rig;
    ASSERT_TRUE(rig.engine.build(rig.graph, rig.steps).ok);
    HashedString const control{ "control" };
    rig.engine.tick(control);

    piper_engine_test::allocations = 0;
    piper_engine_test::count_allocations = true;
    rig.engine.tick(control);
    piper_engine_test::count_allocations = false;

    EXPECT_EQ(piper_engine_test::allocations.load(), 0u);
    EXPECT_TRUE(rig.step().wired);
}
