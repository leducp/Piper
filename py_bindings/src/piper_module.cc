#include <stdexcept>

#include <nanobind/nanobind.h>
#include <nanobind/operators.h>
#include <nanobind/stl/map.h>
#include <nanobind/stl/pair.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/string_view.h>
#include <nanobind/stl/unordered_map.h>
#include <nanobind/stl/vector.h>

#include "piper/attribute.h"
#include "piper/builtin_nodes.h"
#include "piper/color.h"
#include "piper/diagnostic.h"
#include "piper/graph.h"
#include "piper/link.h"
#include "piper/modes.h"
#include "piper/profile.h"
#include "piper/node.h"
#include "piper/node_type.h"
#include "piper/registry.h"
#include "piper/serialize_v2.h"
#include "piper/stage.h"

namespace nb = nanobind;
using namespace piper;

void bind_engine(nb::module_ m);

// A copy of an object owned by a graph or a registry. It refuses edits, which
// would not reach the owner.
template<typename T>
struct ReadOnly : T
{
};

template<typename T>
nb::object read_only(T const* value)
{
    if (value == nullptr)
    {
        return nb::none();
    }
    return nb::cast(ReadOnly<T>{ *value });
}

template<typename T>
nb::class_<ReadOnly<T>, T> bind_read_only(nb::module_& m, char const* name, char const* advice)
{
    nb::class_<ReadOnly<T>, T> c(m, name);
    c.def("__setattr__",
          [advice](nb::handle, nb::handle, nb::handle) { throw nb::attribute_error(advice); });
    return c;
}

NB_MODULE(piper, m)
{
    m.doc() = "Piper -- visual designer for control-system pipelines.";
    m.attr("__version__")        = PIPER_VERSION;
    m.attr("invalid_node_id")    = invalid_node_id;
    m.attr("invalid_link_id")    = invalid_link_id;

    // ---- Diagnostic + nested Kind ----
    auto diag_class = nb::class_<Diagnostic>(m, "Diagnostic");
    nb::enum_<Diagnostic::Kind>(diag_class, "Kind")
        .value("SchemaError",            Diagnostic::Kind::SchemaError)
        .value("DuplicateNodeId",        Diagnostic::Kind::DuplicateNodeId)
        .value("DuplicateLinkId",        Diagnostic::Kind::DuplicateLinkId)
        .value("DuplicateStageName",     Diagnostic::Kind::DuplicateStageName)
        .value("DuplicateProfileName",   Diagnostic::Kind::DuplicateProfileName)
        .value("DuplicateTypeName",      Diagnostic::Kind::DuplicateTypeName)
        .value("UnknownNodeType",        Diagnostic::Kind::UnknownNodeType)
        .value("AttributeMissing",       Diagnostic::Kind::AttributeMissing)
        .value("AttributeAdded",         Diagnostic::Kind::AttributeAdded)
        .value("AttributeDrift",         Diagnostic::Kind::AttributeDrift)
        .value("LinkOrphanedNode",       Diagnostic::Kind::LinkOrphanedNode)
        .value("LinkOrphanedAttribute",  Diagnostic::Kind::LinkOrphanedAttribute)
        .value("LinkTypeMismatch",       Diagnostic::Kind::LinkTypeMismatch)
        .value("InputLinkedTwice",       Diagnostic::Kind::InputLinkedTwice)
        .value("OrphanProfileReference",    Diagnostic::Kind::OrphanProfileReference)
        .value("UnknownStageReference",  Diagnostic::Kind::UnknownStageReference)
        .value("UnknownMode",            Diagnostic::Kind::UnknownMode)
        .value("MissingMode",            Diagnostic::Kind::MissingMode)
        .value("DefaultProfileRepaired", Diagnostic::Kind::DefaultProfileRepaired)
        .value("NodeWithoutStage",       Diagnostic::Kind::NodeWithoutStage)
        .value("DisconnectedNode",       Diagnostic::Kind::DisconnectedNode)
        .value("UnnamedExternal",        Diagnostic::Kind::UnnamedExternal)
        .value("DuplicateExternalName",  Diagnostic::Kind::DuplicateExternalName)
        .value("UnwiredInput",           Diagnostic::Kind::UnwiredInput)
        .value("TimestepMismatch",       Diagnostic::Kind::TimestepMismatch)
        .value("BuildFailed",            Diagnostic::Kind::BuildFailed)
        .value("MissingStep",            Diagnostic::Kind::MissingStep);
    nb::enum_<Diagnostic::Severity>(diag_class, "Severity")
        .value("Error",   Diagnostic::Severity::Error)
        .value("Warning", Diagnostic::Severity::Warning)
        .value("Info",    Diagnostic::Severity::Info);
    diag_class
        .def(nb::init<>())
        .def_rw("kind",      &Diagnostic::kind)
        .def_rw("message",   &Diagnostic::message)
        .def_rw("node_id",   &Diagnostic::node_id)
        .def_rw("attr_name", &Diagnostic::attr_name)
        .def_rw("link_id",   &Diagnostic::link_id)
        .def_rw("profile",   &Diagnostic::profile)
        .def("severity",     &Diagnostic::severity);

    // ---- Point ----
    nb::class_<Point>(m, "Point")
        .def(nb::init<>())
        .def("__init__", [](Point* self, float x, float y) { new (self) Point{x, y}; })
        .def_rw("x", &Point::x)
        .def_rw("y", &Point::y)
        .def(nb::self == nb::self)
        .def(nb::self != nb::self);

    // ---- rgba ----
    nb::class_<rgba>(m, "rgba")
        .def(nb::init<>())
        .def("__init__", [](rgba* self, uint32_t value) { new (self) rgba{value}; },
             nb::arg("value"))
        .def_rw("value", &rgba::value)
        .def_static("from_components", &rgba::from_components,
                    nb::arg("r"), nb::arg("g"), nb::arg("b"), nb::arg("a"));

    // ---- AttributeSpec + Role ----
    auto spec_cls = nb::class_<AttributeSpec>(m, "AttributeSpec");
    nb::enum_<AttributeSpec::Role>(spec_cls, "Role")
        .value("Input",  AttributeSpec::Role::Input)
        .value("Output", AttributeSpec::Role::Output)
        .value("Member", AttributeSpec::Role::Member)
        .value("ExternalInput",  AttributeSpec::Role::ExternalInput)
        .value("ExternalOutput", AttributeSpec::Role::ExternalOutput);
    spec_cls
        .def(nb::init<>())
        .def_rw("name",          &AttributeSpec::name)
        .def_rw("data_type",     &AttributeSpec::data_type)
        .def_rw("role",          &AttributeSpec::role)
        .def_rw("default_value", &AttributeSpec::default_value)
        .def_rw("is_optional",   &AttributeSpec::is_optional);

    // ---- Attribute ----
    nb::class_<Attribute>(m, "Attribute")
        .def(nb::init<>())
        .def_rw("name",      &Attribute::name)
        .def_rw("data_type", &Attribute::data_type)
        .def_rw("role",      &Attribute::role)
        .def_rw("value",     &Attribute::value)
        .def_rw("mode_overloads", &Attribute::mode_overloads)
        .def_rw("stages",    &Attribute::stages);

    // ---- NodeType ----
    nb::class_<NodeType>(m, "NodeType")
        .def(nb::init<>())
        .def_rw("type",       &NodeType::type)
        .def_rw("help",       &NodeType::help)
        .def_rw("category",   &NodeType::category)
        .def_rw("attributes", &NodeType::attributes)
        .def_rw("modes",      &NodeType::modes);

    // ---- PinRef ----
    nb::class_<PinRef>(m, "PinRef")
        .def(nb::init<>())
        .def("__init__",
             [](PinRef* self, NodeId node, std::string attr)
             {
                 new (self) PinRef{ node, std::move(attr) };
             },
             nb::arg("node"), nb::arg("attr"))
        .def_rw("node", &PinRef::node)
        .def_rw("attr", &PinRef::attr)
        .def(nb::self == nb::self)
        .def(nb::self != nb::self);

    // ---- Node ----
    nb::class_<Node>(m, "Node")
        .def(nb::init<>())
        .def_rw("id",    &Node::id)
        .def_rw("type",  &Node::type)
        .def_rw("name",  &Node::name)
        .def_rw("stage", &Node::stage)
        .def_rw("pos",   &Node::pos)
        .def_rw("modes", &Node::modes)
        .def_rw("attrs", &Node::attrs)
        .def("find_attr",
             [](Node const& n, std::string_view name) { return read_only(n.find_attr(name)); });

    // ---- Link ----
    nb::class_<Link>(m, "Link")
        .def(nb::init<>())
        .def_rw("id",        &Link::id)
        .def_rw("from_",     &Link::from)
        .def_rw("to",        &Link::to)
        .def_rw("data_type", &Link::data_type);

    // ---- Read-only copies ----
    char const* const node_advice =
        "this node is a copy, edit the graph: rename_node(), move_node(), set_node_stage(), "
        "set_attr_value(), set_attr_stages(), add_node_mode()";
    char const* const link_advice = "this link is a copy, edit the graph: remove_link(), add_link()";
    bind_read_only<Point>(m, "ReadOnlyPoint", node_advice);
    bind_read_only<PinRef>(m, "ReadOnlyPinRef", link_advice);
    bind_read_only<Attribute>(m, "ReadOnlyAttribute",
        "this attribute is a copy, edit the graph: set_attr_value(), set_attr_stages(), set_mode_overload()");
    bind_read_only<NodeType>(m, "ReadOnlyNodeType",
        "this type is a copy: fill in a new NodeType before NodeRegistry.add()");
    bind_read_only<Node>(m, "ReadOnlyNode", node_advice)
        .def_prop_ro("pos", [](Node const& n) { return ReadOnly<Point>{ n.pos }; })
        .def_prop_ro("attrs",
             [](Node const& n)
             {
                 std::vector<ReadOnly<Attribute>> out;
                 out.reserve(n.attrs.size());
                 for (auto const& attr : n.attrs)
                 {
                     out.push_back({ attr });
                 }
                 return out;
             });
    bind_read_only<Link>(m, "ReadOnlyLink", link_advice)
        .def_prop_ro("from_", [](Link const& l) { return ReadOnly<PinRef>{ l.from }; })
        .def_prop_ro("to",    [](Link const& l) { return ReadOnly<PinRef>{ l.to }; });

    // ---- Stage ----
    nb::class_<Stage>(m, "Stage")
        .def(nb::init<>())
        .def_rw("name",  &Stage::name)
        .def_rw("color", &Stage::color);

    // ---- Profile ----
    nb::class_<Profile>(m, "Profile")
        .def(nb::init<>())
        .def_rw("name",     &Profile::name)
        .def_rw("per_node", &Profile::per_node);

    // ---- NodeRegistry ----
    nb::class_<NodeRegistry>(m, "NodeRegistry")
        .def(nb::init<>())
        .def("add",
             [](NodeRegistry& r, NodeType const& nt) { return not r.add(nt); },
             nb::arg("node_type"))
        .def("add",
             [](NodeRegistry& r, std::string library, NodeType nt)
             {
                 return not r.add(std::move(library), std::move(nt));
             },
             nb::arg("library"), nb::arg("node_type"))
        .def("find",
             [](NodeRegistry const& r, std::string_view name) { return read_only(r.find(name)); },
             nb::arg("name"))
        .def("all",
             [](NodeRegistry const& r)
             {
                 std::vector<NodeType> out;
                 auto const ptrs = r.all();
                 out.reserve(ptrs.size());
                 for (auto const* p : ptrs)
                 {
                     out.push_back(*p);
                 }
                 return out;
             })
        .def("library_of",
             [](NodeRegistry const& r, std::string_view name) -> std::string {
                 return std::string{r.library_of(name)};
             },
             nb::arg("type_name"));

    m.def("register_builtin_nodes", &register_builtin_nodes, nb::arg("registry"),
          "Register Piper's bundled node types into the given registry.");

    // ---- Graph ----
    nb::class_<Graph>(m, "Graph")
        .def(nb::init<>())
        .def("add_node", &Graph::add_node,
             nb::arg("node_type"), nb::arg("name"),
             nb::arg("stage"),     nb::arg("pos"))
        .def("insert_node",
             [](Graph& g, Node const& node) { return not g.insert_node(node); },
             nb::arg("node"))
        .def("remove_node",
             [](Graph& g, NodeId id) { g.remove_node(id); },
             nb::arg("id"))
        .def("add_link",
             [](Graph& g, PinRef const& from, PinRef const& to, std::string const& data_type)
             {
                 return g.add_link(from, to, data_type).value_or(invalid_link_id);
             },
             nb::arg("from"), nb::arg("to"), nb::arg("data_type"))
        .def("insert_link",
             [](Graph& g, Link const& link) { return not g.insert_link(link); },
             nb::arg("link"))
        .def("remove_link",
             [](Graph& g, LinkId id) { g.remove_link(id); },
             nb::arg("id"))
        .def("set_attr_value",
             [](Graph& g, NodeId id, std::string const& name, std::string const& value)
             {
                 return not g.set_attr_value(id, name, value);
             },
             nb::arg("node_id"), nb::arg("attr_name"), nb::arg("value"))
        .def("set_attr_stages",
             [](Graph& g, NodeId id, std::string const& name,
                std::vector<std::string> const& stages)
             {
                 return not g.set_attr_stages(id, name, stages);
             },
             nb::arg("node_id"), nb::arg("attr_name"), nb::arg("stages"))
        .def("move_node",
             [](Graph& g, NodeId id, Point pos) { return not g.move_node(id, pos); })
        .def("set_node_stage",
             [](Graph& g, NodeId id, std::string const& stage) { return not g.set_node_stage(id, stage); })
        .def("rename_node",
             [](Graph& g, NodeId id, std::string const& name) { return not g.rename_node(id, name); })
        .def("add_stage",
             [](Graph& g, Stage const& stage) { return not g.add_stage(stage); })
        .def("remove_stage",
             [](Graph& g, std::string const& name) { g.remove_stage(name); },
             nb::arg("name"))
        .def("add_profile",
             [](Graph& g, Profile const& profile) { return not g.add_profile(profile); })
        .def("replace_profiles",
             [](Graph& g, std::vector<Profile> profiles, std::string const& default_name)
             {
                 g.replace_profiles(std::move(profiles), default_name);
             },
             nb::arg("profiles"), nb::arg("default_name"))
        .def("remove_profile",
             [](Graph& g, std::string const& name)
             {
                 if (auto ec = g.remove_profile(name))
                 {
                     throw std::invalid_argument(ec.message());
                 }
             },
             nb::arg("name"))
        .def("add_node_mode",
             [](Graph& g, NodeId id, std::string const& mode)
             {
                 if (auto ec = g.add_node_mode(id, mode, std::size_t(-1)))
                 {
                     throw std::invalid_argument(ec.message());
                 }
             },
             nb::arg("node_id"), nb::arg("mode"))
        .def("remove_node_mode",
             [](Graph& g, NodeId id, std::string const& mode)
             {
                 if (auto ec = g.remove_node_mode(id, mode))
                 {
                     throw std::invalid_argument(ec.message());
                 }
             },
             nb::arg("node_id"), nb::arg("mode"))
        .def("rename_node_mode",
             [](Graph& g, NodeId id, std::string const& from, std::string const& to)
             {
                 if (auto ec = g.rename_node_mode(id, from, to))
                 {
                     throw std::invalid_argument(ec.message());
                 }
             },
             nb::arg("node_id"), nb::arg("from_"), nb::arg("to"))
        .def("set_mode_overload",
             [](Graph& g, NodeId id, std::string const& attr, std::string const& mode, std::string const& value)
             {
                 if (auto ec = g.set_mode_overload(id, attr, mode, value))
                 {
                     throw std::invalid_argument(ec.message());
                 }
             },
             nb::arg("node_id"), nb::arg("attr"), nb::arg("mode"), nb::arg("value"))
        .def("clear_mode_overload",
             [](Graph& g, NodeId id, std::string const& attr, std::string const& mode)
             {
                 if (auto ec = g.clear_mode_overload(id, attr, mode))
                 {
                     throw std::invalid_argument(ec.message());
                 }
             },
             nb::arg("node_id"), nb::arg("attr"), nb::arg("mode"))
        .def("set_node_mode",
             [](Graph& g, std::string const& profile, NodeId id, std::string const& mode)
             {
                 return not g.set_node_mode(profile, id, mode);
             },
             nb::arg("profile"), nb::arg("node_id"), nb::arg("mode"))
        .def("nodes",  [](Graph const& g) { return g.nodes(); })
        .def("links",  [](Graph const& g) { return g.links(); })
        .def("stages", [](Graph const& g) { return g.stages(); })
        .def("profiles", [](Graph const& g) { return g.profiles(); })
        .def("default_profile_name",
             [](Graph const& g) { return g.default_profile_name(); })
        .def("set_default_profile_name",
             [](Graph& g, std::string const& name)
             {
                 if (auto ec = g.set_default_profile_name(name))
                 {
                     throw std::invalid_argument(ec.message());
                 }
             },
             nb::arg("name"))
        .def("meta",     [](Graph const& g) { return g.meta(); })
        .def("set_meta",
             [](Graph& g, std::map<std::string, std::string> const& m)
             {
                 g.meta() = m;
             },
             nb::arg("meta"))
        .def("find_node",
             [](Graph const& g, NodeId id) { return read_only(g.find_node(id)); },
             nb::arg("id"))
        .def("find_link",
             [](Graph const& g, LinkId id) { return read_only(g.find_link(id)); },
             nb::arg("id"));

    // ---- Modes ----
    m.def("modes_of",
          [](Node const& node, NodeRegistry const& reg) { return modes_of(node, reg); },
          nb::arg("node"), nb::arg("registry"));
    m.def("accepts_mode",
          [](Node const& node, NodeRegistry const& reg, std::string_view mode)
          {
              return accepts_mode(node, reg, mode);
          },
          nb::arg("node"), nb::arg("registry"), nb::arg("mode"));
    m.def("check_profile_modes", &check_profile_modes, nb::arg("graph"), nb::arg("registry"));

    // ---- piper.v2 submodule ----
    auto v2 = m.def_submodule("v2", "V2 file format serializer / deserializer.");
    v2.attr("format_version") = v2::format_version;

    nb::class_<v2::LoadResult>(v2, "LoadResult")
        .def(nb::init<>())
        .def_rw("graph",       &v2::LoadResult::graph)
        .def_rw("diagnostics", &v2::LoadResult::diagnostics);

    nb::class_<v2::Pipeline>(v2, "Pipeline")
        .def(nb::init<>())
        .def_rw("name",        &v2::Pipeline::name)
        .def_rw("graph",       &v2::Pipeline::graph)
        .def_rw("diagnostics", &v2::Pipeline::diagnostics);

    nb::class_<v2::BundleLoadResult>(v2, "BundleLoadResult")
        .def(nb::init<>())
        .def_rw("pipelines",   &v2::BundleLoadResult::pipelines)
        .def_rw("diagnostics", &v2::BundleLoadResult::diagnostics);

    v2.def("serialize",
           [](Graph const& g, std::string const& name)
           {
               return v2::serialize(g, name);
           },
           nb::arg("graph"), nb::arg("name") = std::string{});

    v2.def("deserialize",
           [](std::string_view text, NodeRegistry const& registry)
           {
               return v2::deserialize(text, registry);
           },
           nb::arg("text"), nb::arg("registry"));

    v2.def("deserialize_bundle",
           [](std::string_view text, NodeRegistry const& registry)
           {
               return v2::deserialize_bundle(text, registry);
           },
           nb::arg("text"), nb::arg("registry"));

    // Accepts either a list of v2.Pipeline (the natural shape returned
    // by deserialize_bundle) or a list of (name, Graph) tuples for
    // ad-hoc use. The Pipeline overload lets users round-trip a
    // BundleLoadResult without manually rebuilding tuples.
    v2.def("serialize_bundle",
           [](std::vector<v2::Pipeline> const& pipelines)
           {
               std::vector<v2::PipelineRef> refs;
               refs.reserve(pipelines.size());
               for (auto const& p : pipelines)
               {
                   refs.push_back({ p.name, &p.graph });
               }
               return v2::serialize_bundle(refs);
           },
           nb::arg("pipelines"));

    v2.def("serialize_bundle",
           [](std::vector<std::pair<std::string, Graph>> const& pipelines)
           {
               std::vector<v2::PipelineRef> refs;
               refs.reserve(pipelines.size());
               for (auto const& [name, g] : pipelines)
               {
                   refs.push_back({ name, &g });
               }
               return v2::serialize_bundle(refs);
           },
           nb::arg("pipelines"));

    // ---- piper.engine submodule ----
    auto engine_m = m.def_submodule("engine", "Pipeline runtime: builds an executable schedule from a piper.Graph.");
    bind_engine(engine_m);
}
