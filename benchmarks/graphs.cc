#include "graphs.h"

#include "piper/link.h"
#include "piper/node_type.h"
#include "piper/stage.h"

namespace piper_bench
{
    using piper::NodeType;
    using piper::PinRef;
    using piper::Point;

    NodeId add_node(Graph& g, Registries const& reg, std::string const& type,
                    std::string const& name, std::string const& stage)
    {
        NodeType const* nt = reg.nodes.find(type);
        if (nt == nullptr)
        {
            fail("unknown node type " + type);
        }
        return g.add_node(*nt, name, stage, Point{ 0.0f, 0.0f });
    }

    void set_value(Graph& g, NodeId id, std::string const& attr, std::string const& value)
    {
        if (not g.set_attr_value(id, attr, value))
        {
            fail("cannot set " + attr);
        }
    }

    NodeId add_valued_node(Graph& g, Registries const& reg, std::string const& type,
                           std::string const& name, std::string const& stage, std::string const& value)
    {
        NodeId const id = add_node(g, reg, type, name, stage);
        set_value(g, id, "value", value);
        return id;
    }

    void link(Graph& g, NodeId from, std::string const& out, NodeId to, std::string const& in)
    {
        if (g.add_link(PinRef{ from, out }, PinRef{ to, in }, "double") == piper::invalid_link_id)
        {
            fail("cannot link " + out + " -> " + in);
        }
    }

    void build(Engine& e, Graph const& g, StepRegistry const& steps)
    {
        auto const res = e.build(g, steps);
        if (not res.ok)
        {
            std::string message = "build failed";
            for (auto const& d : res.diagnostics)
            {
                message += "\n  " + d.message;
            }
            fail(message);
        }
    }

    void add_stage(Graph& g, char const* name)
    {
        g.add_stage(piper::Stage{ name, 0xFFFFFFFFu });
    }
}
