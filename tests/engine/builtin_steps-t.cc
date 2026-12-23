#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <clocale>
#include <cmath>
#include <cstdint>
#include <limits>
#include <locale>
#include <numbers>
#include <random>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "piper/builtin_nodes.h"
#include "piper/builtin_types.h"
#include "piper/graph.h"
#include "piper/profile.h"
#include "piper/registry.h"
#include "piper/stage.h"

#include "piper/engine/builtin_steps.h"
#include "piper/engine/engine.h"
#include "piper/engine/registry.h"

using piper::AttributeSpec;
using piper::NodeId;
using piper::PinRef;
using piper::Point;
using piper::engine::BuildDiagnostic;
using piper::engine::Engine;

namespace piper_engine_test
{
    using Members = std::vector<std::pair<std::string, std::string>>;
    using Inputs  = std::vector<std::pair<std::string, double>>;

    constexpr double pi = std::numbers::pi_v<double>;

    // One built-in step. Each required input, and `dt_in` when asked, is an
    // external input named after its pin. `other` holds the members of a
    // second mode, which the profile "other" selects.
    class StepRig
    {
    public:
        StepRig(std::string const& type, Members const& members = {}, bool wire_dt = false, Members const& other = {})
        {
            piper::NodeRegistry nodes;
            piper::register_builtin_nodes(nodes);
            piper::engine::StepRegistry steps;
            piper::engine::register_builtin_steps(steps);

            piper::Graph g;
            g.add_stage(piper::Stage{ "s", 0xFFFFFFFFu });
            auto const& spec = *nodes.find(type);
            id = g.add_node(spec, "step", "s", Point{});
            for (auto const& [name, value] : members)
            {
                g.set_attr_value(id, name, value);
            }
            piper::Profile profile;
            profile.name = "other";
            for (auto const& attr : spec.attributes)
            {
                if (attr.role == AttributeSpec::Role::Input
                    and (not attr.is_optional or (wire_dt and attr.name == "dt_in")))
                {
                    NodeId const in = g.add_node(*nodes.find("external_input<" + attr.data_type + ">"), attr.name, "s", Point{});
                    g.set_attr_value(in, "value", attr.name);
                    EXPECT_TRUE(g.add_link(PinRef{ in, "out" }, PinRef{ id, attr.name }, attr.data_type));
                    input_types_.emplace_back(attr.name, attr.data_type);
                }
                auto const* sink = nodes.find("external_output<" + attr.data_type + ">");
                if (attr.role == AttributeSpec::Role::Output and sink != nullptr)
                {
                    NodeId const out = g.add_node(*sink, attr.name, "s", Point{});
                    g.set_attr_value(out, "value", attr.name);
                    EXPECT_TRUE(g.add_link(PinRef{ id, attr.name }, PinRef{ out, "in" }, attr.data_type));
                    out_type_ = attr.data_type;
                }
            }
            if (not other.empty())
            {
                EXPECT_FALSE(g.add_node_mode(id, "other", std::size_t(-1)));
                for (auto const& [name, value] : other)
                {
                    g.set_mode_overload(id, name, "other", value);
                }
                for (auto const& node : g.nodes())
                {
                    profile.per_node[node.id] = node.modes.front();
                }
                profile.per_node[id] = "other";
                g.add_profile(profile);
            }
            build = engine.build(g, steps);
        }

        void set(std::string const& pin, double value)
        {
            auto const it = std::ranges::find(input_types_, pin, &std::pair<std::string, std::string>::first);
            ASSERT_NE(it, input_types_.end()) << pin;
            write(piper::BuiltinScalars{}, it->second, pin, value);
        }

        void play(int ticks = 1)
        {
            for (int i = 0; i < ticks; ++i)
            {
                ASSERT_FALSE(engine.play());
            }
        }

        double out()
        {
            double value = std::numeric_limits<double>::quiet_NaN();
            read(piper::BuiltinScalars{}, value);
            return value;
        }

        template<typename T>
        T run(std::vector<std::pair<std::string, T>> const& inputs)
        {
            for (auto const& [pin, value] : inputs)
            {
                **engine.input<T>(pin) = value;
            }
            play();
            return **engine.output<T>("out");
        }

        Engine              engine;
        Engine::BuildResult build;
        NodeId              id{piper::invalid_node_id};

    private:
        template<typename... Ts>
        void write(piper::TypeList<Ts...>, std::string const& type, std::string const& pin, double value)
        {
            auto const try_type = [&]<typename T>(T)
            {
                if (type == piper::data_type_string<T>())
                {
                    **engine.input<T>(pin) = static_cast<T>(value);
                }
            };
            (try_type(Ts{}), ...);
        }

        template<typename... Ts>
        void read(piper::TypeList<Ts...>, double& value)
        {
            auto const try_type = [&]<typename T>(T)
            {
                if (out_type_ == piper::data_type_string<T>())
                {
                    value = static_cast<double>(**engine.output<T>("out"));
                }
            };
            (try_type(Ts{}), ...);
        }

        std::vector<std::pair<std::string, std::string>> input_types_;
        std::string                                      out_type_;
    };

    struct OutputCase
    {
        std::string type;
        Members     members;
        Inputs      inputs;
        int         ticks;
        double      expected;
    };

    // Uses a comma as the decimal point, in C++ and, where the system has such a locale, in C.
    class CommaLocale
    {
    public:
        CommaLocale()
            : cpp_{ std::locale::global(std::locale(std::locale::classic(), new Comma)) }
        {
            for (char const* name : { "fr_FR.UTF-8", "de_DE.UTF-8", "fr_FR.utf8", "de_DE.utf8", "de-DE" })
            {
                if (std::setlocale(LC_NUMERIC, name) != nullptr)
                {
                    break;
                }
            }
        }
        ~CommaLocale()
        {
            std::locale::global(cpp_);
            std::setlocale(LC_NUMERIC, "C");
        }

    private:
        class Comma final : public std::numpunct<char>
        {
            char do_decimal_point() const override { return ','; }
        };
        std::locale cpp_;
    };
}

using namespace piper_engine_test;

TEST(BuiltinSteps, OutputOfEveryStep)
{
    Inputs const gains{ { "setpoint", 3 }, { "measured", 1 }, { "kp", 0 }, { "ki", 0 }, { "kd", 0 } };
    auto const with = [&](std::string const& pin, double value)
    {
        Inputs inputs = gains;
        std::ranges::find(inputs, pin, &std::pair<std::string, double>::first)->second = value;
        return inputs;
    };
    std::vector<OutputCase> cases{
        { "abs<int32_t>",         {}, { { "in", -4 } }, 1, 4 },
        { "abs<double>",          {}, { { "in", -2.5 } }, 1, 2.5 },
        { "alpha_beta<double>",   {}, { { "in", 3 } }, 1, 3 },
        { "quantize<double>",     { { "step", "0.1" } }, { { "in", 0.26 } }, 1, 0.3 },
        { "cast<double,int32_t>", {}, { { "in", 1.9 } }, 1, 1 },
        { "cast<double,int32_t>", {}, { { "in", -1.9 } }, 1, -1 },
        { "cast<int32_t,double>", {}, { { "in", -7 } }, 1, -7 },
        { "clamp<double>",        {}, { { "in", 0.5 } }, 1, 0.5 },
        { "clamp<double>",        {}, { { "in", -5 } }, 1, -1 },
        { "sin_wave<double>",      { { "amplitude", "2" }, { "dt", "0.25" } }, {}, 2, 2 },
        { "square_wave<double>",   { { "amplitude", "2" }, { "dt", "0.25" } }, {}, 3, -2 },
        { "triangle_wave<double>", { { "amplitude", "2" }, { "dt", "0.25" } }, {}, 2, 2 },
        { "cyclic_error<double>",  { { "amplitude_1", "0" }, { "dt", "0.25" } }, {}, 2, pi / 2.0 },
        { "low_pass<double>",      { { "cutoff", "0.15915494309189535" }, { "dt", "1" } }, { { "in", 1 } }, 2, 0.75 },
        { "low_pass<double>",      { { "cutoff", "0" } }, { { "in", 1 } }, 5, 0 },
        { "low_pass<double>",      { { "cutoff", "inf" } }, { { "in", 3 } }, 1, 3 },
        { "pid<double>",           {}, with("kp", 2), 1, 4 },
        { "pid<double>",           { { "dt", "0.5" } }, with("ki", 2), 3, 6 },
        { "pid<double>",           { { "out_max", "1.5" } }, with("kp", 2), 1, 1.5 },
        { "pid<double>",           { { "out_min", "-1.5" } }, with("kp", -2), 1, -1.5 },
    };
    std::vector<std::pair<double, double>> const selections{ { -1, 10 }, { 0, 10 }, { 1, 20 }, { 2, 30 }, { 9, 30 } };
    for (std::string const t : { "float", "double", "int8_t", "int16_t", "int32_t", "int64_t",
                                 "uint8_t", "uint16_t", "uint32_t", "uint64_t" })
    {
        cases.push_back({ "constant<" + t + ">", { { "value", "7" } }, {}, 1, 7 });
        cases.push_back({ "add<" + t + ">",      {}, { { "a", 5 }, { "b", 3 } }, 1, 8 });
        cases.push_back({ "subtract<" + t + ">", {}, { { "a", 5 }, { "b", 3 } }, 1, 2 });
        cases.push_back({ "multiply<" + t + ">", {}, { { "a", 5 }, { "b", 3 } }, 1, 15 });
        cases.push_back({ "clamp<" + t + ">",    { { "min", "1" }, { "max", "2" } }, { { "in", 5 } }, 1, 2 });
        for (auto const& [select, expected] : selections)
        {
            cases.push_back({ "mux3<" + t + ">", {},
                              { { "in0", 10 }, { "in1", 20 }, { "in2", 30 }, { "select", select } }, 1, expected });
        }
    }
    for (auto const& c : cases)
    {
        StepRig rig(c.type, c.members);
        ASSERT_TRUE(rig.build.ok) << c.type;
        for (auto const& [pin, value] : c.inputs)
        {
            rig.set(pin, value);
        }
        rig.play(c.ticks);
        EXPECT_NEAR(rig.out(), c.expected, 1e-12) << c.type;
    }
}

TEST(BuiltinSteps, RandomDrawsTheSequenceOfItsSeed)
{
    StepRig rig("random", { { "seed", "-5" }, { "min", "2" }, { "max", "3" } });
    std::mt19937 rng(static_cast<uint32_t>(-5));
    std::uniform_real_distribution<float> dist(2.0f, 3.0f);
    for (int i = 0; i < 10; ++i)
    {
        rig.play();
        EXPECT_EQ(rig.out(), dist(rng));
    }
}

TEST(BuiltinSteps, CastSaturates)
{
    double const nan = std::numeric_limits<double>::quiet_NaN();
    std::vector<OutputCase> const cases{
        { "cast<double,int32_t>", {}, { { "in", 3e9 } },   1, 2147483647.0 },
        { "cast<double,int32_t>", {}, { { "in", -3e9 } },  1, -2147483648.0 },
        { "cast<double,int32_t>", {}, { { "in", nan } },   1, 0 },
        { "cast<float,int32_t>",  {}, { { "in", 3e9 } },   1, 2147483647.0 },
        { "cast<float,int32_t>",  {}, { { "in", 2147483520.0 } }, 1, 2147483520.0 },
        { "cast<float,uint8_t>",  {}, { { "in", 300 } },   1, 255 },
        { "cast<float,uint8_t>",  {}, { { "in", -1 } },    1, 0 },
        { "cast<float,uint8_t>",  {}, { { "in", nan } },   1, 0 },
        { "cast<float,int8_t>",   {}, { { "in", -128.5 } }, 1, -128 },
        { "cast<double,int64_t>", {}, { { "in", 1e19 } },  1, 9223372036854775807.0 },
        { "cast<double,uint64_t>", {}, { { "in", 1e20 } }, 1, 18446744073709551615.0 },
    };
    for (auto const& c : cases)
    {
        StepRig rig(c.type);
        rig.set("in", c.inputs[0].second);
        rig.play();
        EXPECT_EQ(rig.out(), c.expected) << c.type << " of " << c.inputs[0].second;
    }
}

// The values were already these on x86: UBSan is what fails without the fix.
TEST(BuiltinSteps, IntegerArithmeticWraps)
{
    using Limits32 = std::numeric_limits<int32_t>;
    using Limits64 = std::numeric_limits<int64_t>;
    EXPECT_EQ(StepRig("add<int32_t>").run<int32_t>({ { "a", Limits32::max() }, { "b", 1 } }), Limits32::min());
    EXPECT_EQ(StepRig("add<int64_t>").run<int64_t>({ { "a", Limits64::max() }, { "b", 1 } }), Limits64::min());
    EXPECT_EQ(StepRig("subtract<int32_t>").run<int32_t>({ { "a", Limits32::min() }, { "b", 1 } }), Limits32::max());
    EXPECT_EQ(StepRig("multiply<int32_t>").run<int32_t>({ { "a", Limits32::max() }, { "b", 2 } }), -2);
    EXPECT_EQ(StepRig("multiply<uint16_t>").run<uint16_t>({ { "a", 65535 }, { "b", 65535 } }), 1);
    EXPECT_EQ(StepRig("abs<int32_t>").run<int32_t>({ { "in", Limits32::min() } }), Limits32::min());
    EXPECT_EQ(StepRig("abs<int8_t>").run<int8_t>({ { "in", -128 } }), -128);
}

TEST(BuiltinSteps, MembersMustBeOneValueOfTheirType)
{
    std::vector<std::array<std::string, 3>> const refused{
        { "constant<float>",    "value", "0,5" },
        { "constant<float>",    "value", "1.5oops" },
        { "constant<float>",    "value", "1.5 2" },
        { "constant<float>",    "value", "" },
        { "constant<float>",    "value", "nan" },
        { "constant<float>",    "value", "1e39" },
        { "constant<int32_t>",  "value", "3000000000" },
        { "constant<int32_t>",  "value", "1e3" },
        { "constant<int32_t>",  "value", "1.9" },
        { "constant<int32_t>",  "value", "+-1" },
        { "constant<uint8_t>",  "value", "300" },
        { "constant<uint8_t>",  "value", "-1" },
        { "random",             "seed",  "5x" },
        { "cyclic_error<double>", "wrap",  "True" },
        { "cyclic_error<double>", "ratio", "0" },
        { "pid<float>",         "out_max", "1,5" },
        { "low_pass<float>",    "cutoff", "-1" },
        { "pid<float>",         "out_min", "2e30" },
        { "clamp<int32_t>",     "min",   "101" },
        { "random",             "min",   "2" },
        { "constant<vec2<float>>", "value", "1" },
        { "constant<vec2<float>>", "value", "1,2,3" },
        { "constant<vec3<float>>", "value", "1,2,3oops" },
        { "constant<vec3<float>>", "value", "1,2" },
    };
    for (auto const& [type, member, text] : refused)
    {
        StepRig rig(type, { { member, text } });
        EXPECT_FALSE(rig.build.ok) << type << " " << member << " = '" << text << "'";
        ASSERT_FALSE(rig.build.diagnostics.empty()) << type << " '" << text << "'";
        auto const& d = rig.build.diagnostics.front();
        EXPECT_EQ(d.kind, BuildDiagnostic::Kind::ModeChangeFailed);
        EXPECT_EQ(d.attr_name, member) << type;
        EXPECT_NE(d.message.find("'" + member + "'"), std::string::npos) << d.message;
    }
}

TEST(BuiltinSteps, MembersReadTheSameInEveryLocale)
{
    std::vector<std::tuple<std::string, std::string, double>> const accepted{
        { "constant<float>",    " 0.5 ",      0.5 },
        { "constant<double>",   "-1.25e3",    -1250.0 },
        { "constant<double>",   "+.5",        0.5 },
        { "constant<double>",   "12345.5",    12345.5 },
        { "constant<double>",   "-inf",       -std::numeric_limits<double>::infinity() },
        { "constant<int8_t>",   "-128",       -128.0 },
        { "constant<int32_t>",  " +5",        5.0 },
        { "constant<uint8_t>",  "255",        255.0 },
        { "constant<uint64_t>", "4294967296", 4294967296.0 },
    };
    CommaLocale const comma;
    for (auto const& [type, text, expected] : accepted)
    {
        StepRig rig(type, { { "value", text } });
        ASSERT_TRUE(rig.build.ok) << type << " '" << text << "'";
        rig.play();
        EXPECT_EQ(rig.out(), expected) << type << " '" << text << "'";
    }
    StepRig vec("constant<vec3<float>>", { { "value", "1.5, -2 ,3" } });
    ASSERT_TRUE(vec.build.ok);
    auto const value = vec.engine.step_for(vec.id)->output<piper::Vec3<float>>("out");
    ASSERT_TRUE(value);
    EXPECT_EQ(value->get(), (piper::Vec3<float>{ 1.5f, -2.0f, 3.0f }));
}

TEST(BuiltinSteps, PidDerivativeOpposesTheMeasuredMotion)
{
    StepRig rig("pid<double>", { { "dt", "0.5" } });
    rig.set("kd", 11);
    rig.play();
    EXPECT_EQ(rig.out(), 0.0);
    rig.set("measured", 1);
    rig.play();
    EXPECT_NEAR(rig.out(), -2.0, 1e-12);
    rig.set("setpoint", 100);
    rig.play();
    EXPECT_NEAR(rig.out(), -2.0 * 10.0 / 11.0, 1e-12);
}

// The integral reaches 1, then the mode lowers the limits below its term.
TEST(BuiltinSteps, PidLeavesItsLimitWhenTheErrorTurns)
{
    for (double const sign : { 1.0, -1.0 })
    {
        StepRig rig("pid<double>", { { "out_min", "-10" }, { "out_max", "10" } }, false,
                    { { "out_min", "-1" }, { "out_max", "1" } });
        rig.set("ki", 5.0 * sign);
        rig.set("setpoint", 1);
        rig.play(1000);
        EXPECT_NEAR(rig.out(), 5.0 * sign, 1e-9);
        ASSERT_FALSE(rig.engine.set_profile("other"));

        rig.play(1000);
        EXPECT_EQ(rig.out(), sign);

        rig.set("measured", 2);
        rig.play(1000);
        EXPECT_NEAR(rig.out(), 0.0, 1e-9) << "ki sign " << sign;
        rig.play(1000);
        EXPECT_EQ(rig.out(), -sign);
    }
}

TEST(BuiltinSteps, ATimestepThatIsNotPositiveHoldsTheOutput)
{
    std::vector<std::pair<std::string, std::string>> const steps{ { "pid<double>", "measured" }, { "low_pass<double>", "in" } };
    for (auto const& [type, pin] : steps)
    {
        for (double const bad : { 0.0, -0.001, -10.0, std::numeric_limits<double>::quiet_NaN() })
        {
            StepRig rig(type, {}, true);
            StepRig twin(type, {}, true);
            for (StepRig* r : { &rig, &twin })
            {
                if (pin == "measured")
                {
                    r->set("kp", 1);
                    r->set("ki", 1);
                    r->set("kd", 0.1);
                }
            }
            rig.set("dt_in", bad);
            rig.play();
            EXPECT_EQ(rig.out(), 0.0);
            for (int i = 0; i < 5; ++i)
            {
                for (StepRig* r : { &rig, &twin })
                {
                    r->set("dt_in", 0.001);
                    r->set(pin, 1.0 + i);
                    r->play();
                }
                EXPECT_EQ(rig.out(), twin.out()) << type << " dt " << bad;
                rig.set("dt_in", bad);
                rig.play();
                EXPECT_EQ(rig.out(), twin.out()) << type << " dt " << bad;
            }
        }
    }
}

TEST(BuiltinSteps, FloatStepsConvergeAtHighRates)
{
    StepRig filter("low_pass<float>", { { "cutoff", "0.1" }, { "dt", "0.0001" } });
    filter.set("in", 1);
    filter.play(480000);
    EXPECT_NEAR(filter.out(), 1.0, 1e-6);

    StepRig pid("pid<float>");
    pid.set("ki", 1);
    pid.set("setpoint", 100);
    pid.play(1000);
    pid.set("setpoint", 0.001);
    pid.play(100000);
    EXPECT_NEAR(pid.out(), 100.1, 1e-3);
}

TEST(BuiltinSteps, AFrequencyChangeKeepsThePhase)
{
    double const cycles = 1250.0 / 1024.0;
    double const frac   = cycles - 1.0;
    std::vector<std::tuple<std::string, std::string, double>> const waves{
        { "sin_wave<double>",      "frequency", std::sin(2.0 * pi * cycles) },
        { "square_wave<double>",   "frequency", 1.0 },
        { "triangle_wave<double>", "frequency", 4.0 * frac },
        { "cyclic_error<double>",  "speed",     2.0 * pi * cycles + 0.01 * std::sin(4.0 * pi * cycles) },
    };
    for (auto const& [type, member, expected] : waves)
    {
        StepRig rig(type, { { "dt", "0.0009765625" } }, false, { { member, "1.5" } });
        rig.play(1250);
        ASSERT_FALSE(rig.engine.set_profile("other"));
        rig.play();
        EXPECT_NEAR(rig.out(), expected, 1e-9) << type;
    }
}

TEST(BuiltinSteps, WavesDoNotDrift)
{
    // One hour at 1 kHz ends on a whole period.
    StepRig rig("sin_wave<double>");
    rig.play(3600001);
    EXPECT_NEAR(rig.out(), 0.0, 1e-8);
}
