#include "engine_rig.h"

#include "piper/builtin_nodes.h"
#include "piper/file.h"
#include "piper/serialize_v2.h"

#include "piper/engine/builtin_steps.h"

namespace piper_engine_test
{
    piper::NodeType make_type(std::string const& type, std::vector<piper::AttributeSpec> const& attributes)
    {
        piper::NodeType nt;
        nt.type       = type;
        nt.attributes = attributes;
        return nt;
    }

    EngineRig::EngineRig(std::vector<std::string> const& stages)
    {
        piper::register_builtin_nodes(nodes);
        piper::engine::register_builtin_steps(steps);
        for (auto const& stage : stages)
        {
            EXPECT_FALSE(graph.add_stage(piper::Stage{ stage, 0xFFFFFFFFu }));
        }
    }

    piper::NodeId EngineRig::add(piper::NodeType const& type, std::string const& name,
                                 Members const& members, std::string const& stage)
    {
        std::string home = stage;
        if (home.empty())
        {
            home = graph.stages().front().name;
        }
        piper::NodeId const id = graph.add_node(type, name, home, piper::Point{});
        for (auto const& [member, value] : members)
        {
            EXPECT_FALSE(graph.set_attr_value(id, member, value)) << name << "." << member;
        }
        return id;
    }

    piper::NodeId EngineRig::add(std::string const& builtin, std::string const& name,
                                 Members const& members, std::string const& stage)
    {
        piper::NodeType const* type = nodes.find(builtin);
        if (type == nullptr)
        {
            ADD_FAILURE() << "no built-in type " << builtin;
            return piper::invalid_node_id;
        }
        return add(*type, name, members, stage);
    }

    piper::LinkId EngineRig::link(piper::PinRef const& from, piper::PinRef const& to)
    {
        std::string data_type;
        for (piper::PinRef const& pin : { to, from })
        {
            if (piper::Attribute const* attr = piper::find_attribute(graph, pin.node, pin.attr))
            {
                data_type = attr->data_type;
            }
        }
        auto const id = graph.add_link(from, to, data_type);
        EXPECT_TRUE(id) << from.attr << " -> " << to.attr;
        return id.value_or(piper::invalid_link_id);
    }

    testing::AssertionResult EngineRig::load(std::string const& path)
    {
        auto const text = piper::read_file(std::string{ PIPER_SOURCE_DIR } + "/examples/" + path);
        if (not text)
        {
            return testing::AssertionFailure() << path << ": " << text.error().message();
        }
        graph = piper::v2::deserialize(*text, nodes).graph;
        return testing::AssertionSuccess();
    }

    testing::AssertionResult EngineRig::build()
    {
        auto const result = engine.build(graph, steps);
        diagnostics = result.diagnostics;
        if (result.ok)
        {
            return testing::AssertionSuccess();
        }
        std::string reason = "no diagnostic";
        if (not diagnostics.empty())
        {
            reason = diagnostics.front().message;
        }
        return testing::AssertionFailure() << reason;
    }
}
