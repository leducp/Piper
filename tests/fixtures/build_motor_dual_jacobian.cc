#include "build_motor_dual_jacobian.h"

#include <stdexcept>
#include <string>
#include <utility>

namespace piper::fixtures
{
    Graph build_motor_dual_jacobian(NodeRegistry const& reg)
    {
        Graph g;

        // Two stages: command/setpoint flow lives in "control",
        // measured pose comes back in "feedback". The motor node's
        // measured pin lives only in the feedback stage via a
        // per-pin override -- this is the canonical Bus pattern
        // where one node's pins span multiple stages.
        g.add_stage({ "control",  rgba::from_components(0xFF, 0x60, 0x60, 0xFF) });
        g.add_stage({ "feedback", rgba::from_components(0x42, 0xA1, 0x42, 0xFF) });

        auto require = [&](char const* type_name)
        {
            NodeType const* nt = reg.find(type_name);
            if (nt == nullptr)
            {
                throw std::runtime_error(
                    std::string{"registry missing '"} + type_name + "'");
            }
            return nt;
        };

        NodeType const* constant_f = require("constant<float>");
        NodeType const* jacobian   = require("jacobian_2x2");
        NodeType const* motor      = require("motor");
        NodeType const* probe_f    = require("probe<float>");

        auto target_x = g.add_node(*constant_f, "target_x", "control",  Point{  45.0f,  90.0f });
        auto target_y = g.add_node(*constant_f, "target_y", "control",  Point{  45.0f, 270.0f });
        auto jac      = g.add_node(*jacobian,   "jacobian", "control",  Point{ 320.0f, 160.0f });
        auto motor_a  = g.add_node(*motor,      "motor_a",  "control",  Point{ 585.0f,  90.0f });
        auto motor_b  = g.add_node(*motor,      "motor_b",  "control",  Point{ 585.0f, 270.0f });
        auto pose_a   = g.add_node(*probe_f,    "pose_a",   "feedback", Point{ 900.0f,  90.0f });
        auto pose_b   = g.add_node(*probe_f,    "pose_b",   "feedback", Point{ 900.0f, 270.0f });

        // Bus pattern: each motor primarily lives in "control" but its
        // measured-output pin reports back in "feedback".
        g.set_attr_stages(motor_a, "measured", { "feedback" });
        g.set_attr_stages(motor_b, "measured", { "feedback" });

        g.set_attr_value(target_x, "value", "1.0");
        g.set_attr_value(target_y, "value", "0.0");

        std::pair<PinRef, PinRef> const wires[] = {
            { { target_x, "out"      }, { jac,     "in_a"    } },
            { { target_y, "out"      }, { jac,     "in_b"    } },
            { { jac,      "out_a"    }, { motor_a, "command" } },
            { { jac,      "out_b"    }, { motor_b, "command" } },
            { { motor_a,  "measured" }, { pose_a,  "in"      } },
            { { motor_b,  "measured" }, { pose_b,  "in"      } },
        };
        for (auto const& [from, to] : wires)
        {
            if (not g.add_link(from, to, "float"))
            {
                throw std::runtime_error("build_motor_dual_jacobian: no pin " + from.attr + " or " + to.attr);
            }
        }

        return g;
    }
}
