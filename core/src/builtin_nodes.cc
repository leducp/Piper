#include <stdint.h>

#include <string>
#include <type_traits>

#include "piper/builtin_nodes.h"

#include "piper/builtin_types.h"
#include "piper/node_type.h"
#include "piper/vec.h"

namespace piper
{
    template<typename T>
    constexpr char const* default_value_string()
    {
        if      constexpr (std::is_same_v<T, float>)         { return "0.0";   }
        else if constexpr (std::is_same_v<T, double>)        { return "0.0";   }
        else if constexpr (std::is_integral_v<T>)            { return "0";     }
        else if constexpr (std::is_same_v<T, Vec2<float>>)   { return "0,0";   }
        else if constexpr (std::is_same_v<T, Vec3<float>>)   { return "0,0,0"; }
        else
        {
            static_assert(sizeof(T) == 0, "default_value_string<T>: unsupported T");
        }
    }

    // Default bounds for the min/max member pair on clamp and
    // external_input. An unsigned T must not default to a negative
    // string: the step refuses it and the build fails.
    template<typename T>
    constexpr char const* range_min_string()
    {
        if      constexpr (std::is_floating_point_v<T>) { return "-1.0"; }
        else if constexpr (std::is_signed_v<T>)         { return "-100"; }
        else                                            { return "0";    }
    }

    template<typename T>
    constexpr char const* range_max_string()
    {
        if constexpr (std::is_floating_point_v<T>) { return "1.0"; }
        else                                       { return "100"; }
    }

    template<typename T>
    std::string typed_node_name(std::string const& base)
    {
        return base + "<" + data_type_string<T>() + ">";
    }

    template<typename T>
    NodeType make_constant()
    {
        NodeType nt;
        nt.type     = typed_node_name<T>("constant");
        nt.category = "constant";
        nt.help     = std::string("Constant ") + data_type_string<T>() + " source";
        nt.attributes = {
            { "value", data_type_string<T>(), AttributeSpec::Role::Member, default_value_string<T>() },
            { "out",   data_type_string<T>(), AttributeSpec::Role::Output, ""                        },
        };
        return nt;
    }

    template<typename T>
    NodeType make_sin_wave()
    {
        NodeType nt;
        nt.type     = typed_node_name<T>("sin_wave");
        nt.category = "generator";
        nt.help     = std::string("Sine wave generator (") + data_type_string<T>() + " output). "
                      "dt is the per-tick time step the host advances; "
                      "set it to whatever cadence your loop runs at.";
        nt.attributes = {
            { "frequency", "float",                AttributeSpec::Role::Member, "1.0"   },
            { "amplitude", "float",                AttributeSpec::Role::Member, "1.0"   },
            { "phase",     "float",                AttributeSpec::Role::Member, "0.0"   },
            { "dt",        "float",                AttributeSpec::Role::Member, "0.001" },
            { "dt_in",     data_type_string<T>(),  AttributeSpec::Role::Input,  "", true },
            { "out",       data_type_string<T>(),  AttributeSpec::Role::Output, ""      },
        };
        return nt;
    }

    template<typename T>
    NodeType make_square_wave()
    {
        NodeType nt;
        nt.type     = typed_node_name<T>("square_wave");
        nt.category = "generator";
        nt.help     = std::string("Square wave generator (") + data_type_string<T>() + " output), "
                      "+amplitude for the first `duty` fraction of each period, -amplitude after. "
                      "dt is the per-tick time step the host advances.";
        nt.attributes = {
            { "frequency", "float",                AttributeSpec::Role::Member, "1.0"   },
            { "amplitude", "float",                AttributeSpec::Role::Member, "1.0"   },
            { "phase",     "float",                AttributeSpec::Role::Member, "0.0"   },
            { "duty",      "float",                AttributeSpec::Role::Member, "0.5"   },
            { "dt",        "float",                AttributeSpec::Role::Member, "0.001" },
            { "dt_in",     data_type_string<T>(),  AttributeSpec::Role::Input,  "", true },
            { "out",       data_type_string<T>(),  AttributeSpec::Role::Output, ""      },
        };
        return nt;
    }

    template<typename T>
    NodeType make_triangle_wave()
    {
        NodeType nt;
        nt.type     = typed_node_name<T>("triangle_wave");
        nt.category = "generator";
        nt.help     = std::string("Triangle wave generator (") + data_type_string<T>() + " output), "
                      "in phase with sin_wave. dt is the per-tick time step the host advances.";
        nt.attributes = {
            { "frequency", "float",                AttributeSpec::Role::Member, "1.0"   },
            { "amplitude", "float",                AttributeSpec::Role::Member, "1.0"   },
            { "phase",     "float",                AttributeSpec::Role::Member, "0.0"   },
            { "dt",        "float",                AttributeSpec::Role::Member, "0.001" },
            { "dt_in",     data_type_string<T>(),  AttributeSpec::Role::Input,  "", true },
            { "out",       data_type_string<T>(),  AttributeSpec::Role::Output, ""      },
        };
        return nt;
    }

    template<typename T>
    NodeType make_cyclic_error()
    {
        NodeType nt;
        nt.type     = typed_node_name<T>("cyclic_error");
        nt.category = "generator";
        nt.help     = std::string("Shaft position with cyclic errors (") + data_type_string<T>() + " output): "
                      "theta / ratio + sum of amplitude_k sin(order_k theta + phase_k), with "
                      "theta the input angle [rad], turning at `speed` turns per second. "
                      "Models strain wave gear "
                      "transmission error (order 2 per wave generator turn), encoder "
                      "eccentricity (order 1), cogging (order = pole count). wrap folds the "
                      "output into [0, 2 pi). dt is the per-tick time step the host advances.";
        nt.attributes = {
            { "speed",       "float",               AttributeSpec::Role::Member, "1.0"   },
            { "ratio",       "float",               AttributeSpec::Role::Member, "1.0"   },
            { "order_1",     "float",               AttributeSpec::Role::Member, "2.0"   },
            { "amplitude_1", "float",               AttributeSpec::Role::Member, "0.01"  },
            { "phase_1",     "float",               AttributeSpec::Role::Member, "0.0"   },
            { "order_2",     "float",               AttributeSpec::Role::Member, "1.0"   },
            { "amplitude_2", "float",               AttributeSpec::Role::Member, "0.0"   },
            { "phase_2",     "float",               AttributeSpec::Role::Member, "0.0"   },
            { "order_3",     "float",               AttributeSpec::Role::Member, "4.0"   },
            { "amplitude_3", "float",               AttributeSpec::Role::Member, "0.0"   },
            { "phase_3",     "float",               AttributeSpec::Role::Member, "0.0"   },
            { "wrap",        "bool",                AttributeSpec::Role::Member, "false" },
            { "dt",          "float",               AttributeSpec::Role::Member, "0.001" },
            { "dt_in",       data_type_string<T>(), AttributeSpec::Role::Input,  "", true },
            { "out",         data_type_string<T>(), AttributeSpec::Role::Output, ""      },
        };
        return nt;
    }

    template<typename T>
    NodeType make_quantize()
    {
        NodeType nt;
        nt.type     = typed_node_name<T>("quantize");
        nt.category = "filter";
        nt.help     = std::string("Rounds `in` to the nearest multiple of `step` (") + data_type_string<T>()
                    + "), e.g. one encoder count. step <= 0 passes the input through.";
        nt.attributes = {
            { "in",   data_type_string<T>(), AttributeSpec::Role::Input,  ""    },
            { "step", "float",               AttributeSpec::Role::Member, "0.0" },
            { "out",  data_type_string<T>(), AttributeSpec::Role::Output, ""    },
        };
        return nt;
    }

    template<typename T>
    NodeType make_low_pass()
    {
        NodeType nt;
        nt.type     = typed_node_name<T>("low_pass");
        nt.category = "filter";
        nt.help     = std::string("First-order low-pass filter (") + data_type_string<T>() + "). "
                      "cutoff is in Hz and cannot be negative. dt is the per-tick time "
                      "step the host advances; the output holds while it is not positive.";
        nt.attributes = {
            { "in",     data_type_string<T>(), AttributeSpec::Role::Input,  ""      },
            { "cutoff", "float",               AttributeSpec::Role::Member, "10.0"  },
            { "dt",     "float",               AttributeSpec::Role::Member, "0.001" },
            { "dt_in",  data_type_string<T>(), AttributeSpec::Role::Input,  "", true },
            { "out",    data_type_string<T>(), AttributeSpec::Role::Output, ""      },
        };
        return nt;
    }

    template<typename T>
    NodeType make_alpha_beta()
    {
        NodeType nt;
        nt.type     = typed_node_name<T>("alpha_beta");
        nt.category = "filter";
        nt.help     = std::string("Alpha-beta tracker (") + data_type_string<T>() + "). "
                      "Corrects on the stages where `in` is active, outputs the prediction "
                      "at the engine's time on the stages where `out` is active: stage `in` "
                      "on the stage that carries new samples to resample them. `stamp` is the "
                      "measurement time in nanoseconds on the engine's clock; unwired, the tick "
                      "time is used. "
                      "alpha = beta = 1 is a first-order hold.";
        nt.attributes = {
            { "in",    data_type_string<T>(), AttributeSpec::Role::Input,  ""       },
            { "stamp", "int64_t",             AttributeSpec::Role::Input,  "", true },
            { "alpha", "double",              AttributeSpec::Role::Member, "1.0"    },
            { "beta",  "double",              AttributeSpec::Role::Member, "1.0"    },
            { "out",   data_type_string<T>(), AttributeSpec::Role::Output, ""       },
        };
        return nt;
    }

    template<typename T>
    NodeType make_probe()
    {
        NodeType nt;
        nt.type     = typed_node_name<T>("probe");
        nt.category = "probe";
        nt.help     = std::string("Inspection sink for a ") + data_type_string<T>()
                    + " signal (no engine impl).";
        nt.attributes = {
            { "in", data_type_string<T>(), AttributeSpec::Role::Input, "" },
        };
        return nt;
    }

    template<typename T>
    NodeType make_external_input()
    {
        NodeType nt;
        nt.type     = typed_node_name<T>("external_input");
        nt.category = "external";
        nt.help     = std::string("Externally-set ") + data_type_string<T>()
                    + " source. 'value' is the external name the host passes to"
                      " Engine::input<" + data_type_string<T>()
                    + ">(name). min/max bound the slider in the editor's "
                      "Live panel; the engine itself does no clamping.";
        nt.attributes = {
            { "value", data_type_string<T>(), AttributeSpec::Role::ExternalInput, ""                    },
            { "min",   data_type_string<T>(), AttributeSpec::Role::Member,        range_min_string<T>() },
            { "max",   data_type_string<T>(), AttributeSpec::Role::Member,        range_max_string<T>() },
            { "out",   data_type_string<T>(), AttributeSpec::Role::Output,        ""                    },
        };
        return nt;
    }

    template<typename T>
    NodeType make_external_output()
    {
        NodeType nt;
        nt.type     = typed_node_name<T>("external_output");
        nt.category = "external";
        nt.help     = std::string("Externally-read ") + data_type_string<T>()
                    + " sink. 'value' is the external name the host passes to"
                      " Engine::output<" + data_type_string<T>() + ">(name).";
        nt.attributes = {
            { "in",    data_type_string<T>(), AttributeSpec::Role::Input,          "" },
            { "value", data_type_string<T>(), AttributeSpec::Role::ExternalOutput, "" },
        };
        return nt;
    }

    NodeType make_random()
    {
        NodeType nt;
        nt.type     = "random";
        nt.category = "generator";
        nt.help     = "Uniform random float generator over [min, max); min cannot exceed max";
        nt.attributes = {
            { "seed", "int32_t",   AttributeSpec::Role::Member, "0"   },
            { "min",  "float", AttributeSpec::Role::Member, "0.0" },
            { "max",  "float", AttributeSpec::Role::Member, "1.0" },
            { "out",  "float", AttributeSpec::Role::Output, ""    },
        };
        return nt;
    }

    template<typename T>
    NodeType make_add()
    {
        NodeType nt;
        nt.type     = typed_node_name<T>("add");
        nt.category = "arithmetic";
        nt.help     = std::string("Sum of two ") + data_type_string<T>() + " values";
        nt.attributes = {
            { "a",   data_type_string<T>(), AttributeSpec::Role::Input,  "" },
            { "b",   data_type_string<T>(), AttributeSpec::Role::Input,  "" },
            { "out", data_type_string<T>(), AttributeSpec::Role::Output, "" },
        };
        return nt;
    }

    template<typename T>
    NodeType make_subtract()
    {
        NodeType nt;
        nt.type     = typed_node_name<T>("subtract");
        nt.category = "arithmetic";
        nt.help     = std::string("Difference of two ") + data_type_string<T>() + " values (a - b)";
        nt.attributes = {
            { "a",   data_type_string<T>(), AttributeSpec::Role::Input,  "" },
            { "b",   data_type_string<T>(), AttributeSpec::Role::Input,  "" },
            { "out", data_type_string<T>(), AttributeSpec::Role::Output, "" },
        };
        return nt;
    }

    template<typename T>
    NodeType make_mux3()
    {
        NodeType nt;
        nt.type     = typed_node_name<T>("mux3");
        nt.category = "control";
        nt.help     = std::string("3-input ") + data_type_string<T>()
                    + " multiplexer; int32_t selector saturates at 0 and 2";
        nt.attributes = {
            { "in0",    data_type_string<T>(), AttributeSpec::Role::Input,  "" },
            { "in1",    data_type_string<T>(), AttributeSpec::Role::Input,  "" },
            { "in2",    data_type_string<T>(), AttributeSpec::Role::Input,  "" },
            { "select", "int32_t",             AttributeSpec::Role::Input,  "" },
            { "out",    data_type_string<T>(), AttributeSpec::Role::Output, "" },
        };
        return nt;
    }

    template<typename T>
    NodeType make_clamp()
    {
        NodeType nt;
        nt.type     = typed_node_name<T>("clamp");
        nt.category = "control";
        nt.help     = std::string("Saturates a ") + data_type_string<T>()
                    + " to [min, max]; min cannot exceed max.";
        nt.attributes = {
            { "in",  data_type_string<T>(), AttributeSpec::Role::Input,  ""                   },
            { "min", data_type_string<T>(), AttributeSpec::Role::Member, range_min_string<T>() },
            { "max", data_type_string<T>(), AttributeSpec::Role::Member, range_max_string<T>() },
            { "out", data_type_string<T>(), AttributeSpec::Role::Output, ""                   },
        };
        return nt;
    }

    template<typename T>
    NodeType make_pid()
    {
        NodeType nt;
        nt.type     = typed_node_name<T>("pid");
        nt.category = "control";
        nt.help     = std::string("Discrete PID (") + data_type_string<T>()
                    + "); kp/ki/kd as inputs so they can be wired to constants, "
                      "presets, or live signals. At out_min or out_max, the integral "
                      "only moves away from the limit. dt is the per-tick time step; "
                      "the output holds while it is not positive.";
        nt.attributes = {
            { "setpoint", data_type_string<T>(), AttributeSpec::Role::Input,  ""      },
            { "measured", data_type_string<T>(), AttributeSpec::Role::Input,  ""      },
            { "kp",       data_type_string<T>(), AttributeSpec::Role::Input,  ""      },
            { "ki",       data_type_string<T>(), AttributeSpec::Role::Input,  ""      },
            { "kd",       data_type_string<T>(), AttributeSpec::Role::Input,  ""      },
            { "dt",       "float",               AttributeSpec::Role::Member, "0.001" },
            { "dt_in",    data_type_string<T>(), AttributeSpec::Role::Input,  "", true },
            // Output saturation + conditional integration. Defaults are
            // ~unbounded so behavior is unchanged unless the user sets
            // a real actuator limit.
            { "out_min",  "float",               AttributeSpec::Role::Member, "-1e30" },
            { "out_max",  "float",               AttributeSpec::Role::Member, "1e30"  },
            { "out",      data_type_string<T>(), AttributeSpec::Role::Output, ""      },
        };
        return nt;
    }

    template<typename T>
    NodeType make_multiply()
    {
        NodeType nt;
        nt.type     = typed_node_name<T>("multiply");
        nt.category = "arithmetic";
        nt.help     = std::string("Product of two ") + data_type_string<T>() + " values";
        nt.attributes = {
            { "a",   data_type_string<T>(), AttributeSpec::Role::Input,  "" },
            { "b",   data_type_string<T>(), AttributeSpec::Role::Input,  "" },
            { "out", data_type_string<T>(), AttributeSpec::Role::Output, "" },
        };
        return nt;
    }

    template<typename T>
    NodeType make_abs()
    {
        NodeType nt;
        nt.type     = typed_node_name<T>("abs");
        nt.category = "arithmetic";
        nt.help     = std::string("Absolute value of a ") + data_type_string<T>();
        nt.attributes = {
            { "in",  data_type_string<T>(), AttributeSpec::Role::Input,  "" },
            { "out", data_type_string<T>(), AttributeSpec::Role::Output, "" },
        };
        return nt;
    }

    // Named by both ends: the destination alone does not identify the
    // conversion once more than two scalar types exist. Submenu is
    // keyed on the source so the convert tree stays navigable at
    // N*(N-1) entries.
    template<typename From, typename To>
    NodeType make_cast()
    {
        NodeType nt;
        nt.type     = std::string("cast<") + data_type_string<From>()
                    + "," + data_type_string<To>() + ">";
        nt.category = std::string("convert/from ") + data_type_string<From>();
        nt.help     = std::string("Converts a ") + data_type_string<From>()
                    + " to a " + data_type_string<To>()
                    + ". Float to integer truncates toward zero, saturates out of "
                      "range and gives 0 for NaN; integer to integer keeps the low bits.";
        nt.attributes = {
            { "in",  data_type_string<From>(), AttributeSpec::Role::Input,  "" },
            { "out", data_type_string<To>(),   AttributeSpec::Role::Output, "" },
        };
        return nt;
    }

    // ---- example::* ----
    // Illustrative nodes used by the bundled walkthrough. Pin
    // semantics are deliberately generic ("command" / "measured")
    // because the kind of value flowing through (torque, position,
    // velocity, ...) is engine-defined. Replace these with your
    // real domain-specific types in production registries.

    NodeType make_jacobian_2x2()
    {
        NodeType nt;
        nt.type     = "jacobian_2x2";
        nt.category = "example";
        nt.help     = "Example: 2x2 linear transform (e.g. cartesian -> joint). "
                      "Generic float pins; replace with your engine's kinematics node.";
        nt.attributes = {
            { "in_a",  "float", AttributeSpec::Role::Input,  ""    },
            { "in_b",  "float", AttributeSpec::Role::Input,  ""    },
            { "out_a", "float", AttributeSpec::Role::Output, ""    },
            { "out_b", "float", AttributeSpec::Role::Output, ""    },
            { "j00",   "float", AttributeSpec::Role::Member, "1.0" },
            { "j01",   "float", AttributeSpec::Role::Member, "0.0" },
            { "j10",   "float", AttributeSpec::Role::Member, "0.0" },
            { "j11",   "float", AttributeSpec::Role::Member, "1.0" },
        };
        return nt;
    }

    NodeType make_motor()
    {
        NodeType nt;
        nt.type     = "motor";
        nt.category = "example";
        nt.help     = "Example: motor with one generic command input and one "
                      "measured-output. Pin semantics (torque / position / "
                      "velocity) are engine-defined; rename or split this node "
                      "in your registry.";
        nt.attributes = {
            { "command",  "float", AttributeSpec::Role::Input,  ""    },
            { "measured", "float", AttributeSpec::Role::Output, ""    },
            { "ratio",    "float", AttributeSpec::Role::Member, "1.0" },
        };
        return nt;
    }

    // Every node family that is meaningful for one scalar T. abs is
    // skipped for unsigned T (it would be the identity); the
    // time-stepped families are float-domain only.
    template<typename T>
    void register_scalar_nodes(NodeRegistry& reg)
    {
        reg.add("math", make_constant<T>());
        reg.add("math", make_add<T>());
        reg.add("math", make_subtract<T>());
        reg.add("math", make_multiply<T>());
        if constexpr (std::is_signed_v<T>)
        {
            reg.add("math", make_abs<T>());
        }
        if constexpr (std::is_floating_point_v<T>)
        {
            reg.add("math",    make_sin_wave<T>());
            reg.add("math",    make_square_wave<T>());
            reg.add("math",    make_triangle_wave<T>());
            reg.add("math",    make_cyclic_error<T>());
            reg.add("math",    make_quantize<T>());
            reg.add("math",    make_low_pass<T>());
            reg.add("math",    make_alpha_beta<T>());
            reg.add("control", make_pid<T>());
        }

        reg.add("control", make_mux3<T>());
        reg.add("control", make_clamp<T>());

        reg.add("io", make_external_input<T>());
        reg.add("io", make_external_output<T>());

        reg.add("example", make_probe<T>());
    }

    template<typename... Ts>
    void register_scalar_nodes_for(NodeRegistry& reg, TypeList<Ts...>)
    {
        (register_scalar_nodes<Ts>(reg), ...);
    }

    template<typename T>
    void register_vector_nodes(NodeRegistry& reg)
    {
        reg.add("math", make_constant<T>());
        reg.add("math", make_add<T>());
        reg.add("math", make_subtract<T>());
    }

    template<typename... Ts>
    void register_vector_nodes_for(NodeRegistry& reg, TypeList<Ts...>)
    {
        (register_vector_nodes<Ts>(reg), ...);
    }

    template<typename From, typename To>
    void register_cast(NodeRegistry& reg)
    {
        if constexpr (not std::is_same_v<From, To>)
        {
            reg.add("math", make_cast<From, To>());
        }
    }

    template<typename From, typename... Ts>
    void register_casts_from(NodeRegistry& reg, TypeList<Ts...>)
    {
        (register_cast<From, Ts>(reg), ...);
    }

    template<typename... Ts>
    void register_casts_for(NodeRegistry& reg, TypeList<Ts...> list)
    {
        (register_casts_from<Ts>(reg, list), ...);
    }

    void register_builtin_nodes(NodeRegistry& reg)
    {
        register_scalar_nodes_for(reg, BuiltinScalars{});
        register_vector_nodes_for(reg, BuiltinVectors{});
        register_casts_for(reg, BuiltinScalars{});

        reg.add("math", make_random());

        // ---- example: nodes with no engine impl ----
        reg.add("example", make_jacobian_2x2());
        reg.add("example", make_motor());
    }
}
