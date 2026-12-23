#include <gtest/gtest.h>

#include <cstddef>
#include <string>
#include <string_view>

#include "alloc_counter.h"
#include "engine_rig.h"

using piper::AttributeSpec;
using piper::engine::HashedString;
using piper::engine::Step;

namespace piper_engine_test
{
    // Longer than any small-string buffer.
    constexpr std::string_view long_input  = "input_pin_with_a_name_past_the_sso_limit";
    constexpr std::string_view long_output = "output_pin_with_a_name_past_the_sso_limit";
    constexpr std::string_view long_member = "member_with_a_name_well_past_the_sso_limit";

    class LongNames final : public Step
    {
    public:
        std::error_code declare_io() override
        {
            declare_input<double>(long_input);
            declare_output<double>(long_output, out_);
            return {};
        }

        std::error_code compute(HashedString) override
        {
            wired       = input<double>(long_input).has_value();
            member_value = &member(long_member)->get();
            set_output<double>(long_output, *input<double>(long_input) + 1.0);
            out_read    = *output<double>(long_output);
            return {};
        }

        bool               wired{false};
        std::string const* member_value{nullptr};
        double             out_read{0.0};

    private:
        double out_{0.0};
    };

    struct LongNameRig : EngineRig
    {
        piper::NodeId step_id{piper::invalid_node_id};

        LongNameRig()
        {
            add_step<LongNames>("long_names");
            auto const source = add("constant<double>", "source", { { "value", "2.5" } });
            step_id = add(make_type("long_names", {
                { std::string{ long_input },  "double", AttributeSpec::Role::Input,  "" },
                { std::string{ long_output }, "double", AttributeSpec::Role::Output, "" },
                { std::string{ long_member }, "double", AttributeSpec::Role::Member, "4.25" },
            }), "long");
            link({ source, "out" }, { step_id, std::string{ long_input } });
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
    ASSERT_TRUE(rig.build());

    rig.engine.tick("control");

    auto const& step = rig.step();
    EXPECT_TRUE(step.wired);
    ASSERT_NE(step.member_value, nullptr);
    EXPECT_EQ(*step.member_value, "4.25");
    EXPECT_DOUBLE_EQ(step.out_read, 3.5);
    EXPECT_DOUBLE_EQ(*rig.step().output<double>(piper_engine_test::long_output), 3.5);
}

TEST(NameLookup, TickWithLongNamesDoesNotAllocate)
{
    piper_engine_test::LongNameRig rig;
    ASSERT_TRUE(rig.build());
    HashedString const control{ "control" };
    rig.engine.tick(control);

    std::size_t const before = piper::fixtures::allocation_count();
    rig.engine.tick(control);
    std::size_t const after = piper::fixtures::allocation_count();

    EXPECT_EQ(after - before, 0u);
    EXPECT_TRUE(rig.step().wired);
}
