#include <gtest/gtest.h>

#include <string>

#include "piper/app/load_diagnostics.h"
#include "piper/serialize_v2.h"

using piper::Diagnostic;
using piper::Graph;
using piper::NodeRegistry;
using piper::studio::describes_graph;
using piper::studio::still_applying;

NodeRegistry float_registry()
{
    piper::NodeType source;
    source.type       = "Source";
    source.attributes = { { "out", "float", piper::AttributeSpec::Role::Output, "", false } };
    piper::NodeType sink;
    sink.type       = "Sink";
    sink.attributes = { { "in", "float", piper::AttributeSpec::Role::Input, "", false } };
    NodeRegistry registry;
    registry.add(source);
    registry.add(sink);
    return registry;
}

int count_kind(std::vector<Diagnostic> const& diagnostics, Diagnostic::Kind kind)
{
    int n = 0;
    for (auto const& d : diagnostics)
    {
        if (d.kind == kind)
        {
            ++n;
        }
    }
    return n;
}

char const* const mismatched_link = R"({
    "version": 3, "pipelines": [{
    "nodes": [
        {"id": 1, "type": "Source", "name": "a", "stage": "fast", "pos": [0, 0],
         "attrs": [{"name": "out", "data_type": "float", "role": "output"}]},
        {"id": 2, "type": "Sink", "name": "b", "stage": "", "pos": [0, 0],
         "attrs": [{"name": "in", "data_type": "float", "role": "input"}]},
        {"id": 2, "type": "Sink", "name": "dup", "stage": "", "pos": [0, 0],
         "attrs": [{"name": "in", "data_type": "float", "role": "input"}]},
        {"id": 3, "type": "Ghost", "name": "g", "stage": "", "pos": [0, 0], "attrs": []}
    ],
    "links": [
        {"id": 1, "from": {"node": 1, "attr": "out"}, "to": {"node": 2, "attr": "in"},
         "data_type": "double"}
    ],
    "stages": [],
    "profiles": []
}]})";

TEST(LoadDiagnostics, RewiringClearsALinkTypeMismatchAndUndoRestoresIt)
{
    NodeRegistry const registry = float_registry();
    auto loaded = piper::v2::deserialize(mismatched_link, registry);
    ASSERT_EQ(count_kind(loaded.diagnostics, Diagnostic::Kind::LinkTypeMismatch), 1);
    EXPECT_EQ(count_kind(still_applying(loaded.diagnostics, loaded.graph, registry),
                         Diagnostic::Kind::LinkTypeMismatch), 1);

    piper::Link const original = *loaded.graph.find_link(1);
    loaded.graph.remove_link(1);
    EXPECT_TRUE(loaded.graph.add_link({ 1, "out" }, { 2, "in" }, "float"));
    EXPECT_EQ(count_kind(still_applying(loaded.diagnostics, loaded.graph, registry),
                         Diagnostic::Kind::LinkTypeMismatch), 0);

    loaded.graph.insert_link(original);
    EXPECT_EQ(count_kind(still_applying(loaded.diagnostics, loaded.graph, registry),
                         Diagnostic::Kind::LinkTypeMismatch), 1);
}

TEST(LoadDiagnostics, EditsResolveGraphDiagnostics)
{
    NodeRegistry const registry = float_registry();
    auto loaded = piper::v2::deserialize(mismatched_link, registry);
    std::vector<Diagnostic> current = still_applying(loaded.diagnostics, loaded.graph, registry);
    EXPECT_EQ(count_kind(current, Diagnostic::Kind::UnknownNodeType), 1);
    EXPECT_EQ(count_kind(current, Diagnostic::Kind::UnknownStageReference), 1);

    loaded.graph.remove_node(3);
    loaded.graph.add_stage(piper::Stage{ "fast", 0xFFFFFFFFu });
    current = still_applying(loaded.diagnostics, loaded.graph, registry);
    EXPECT_EQ(count_kind(current, Diagnostic::Kind::UnknownNodeType), 0);
    EXPECT_EQ(count_kind(current, Diagnostic::Kind::UnknownStageReference), 0);
}

TEST(LoadDiagnostics, LoaderRepairsAreHistory)
{
    NodeRegistry const registry = float_registry();
    auto loaded = piper::v2::deserialize(mismatched_link, registry);
    ASSERT_EQ(count_kind(loaded.diagnostics, Diagnostic::Kind::DuplicateNodeId), 1);
    EXPECT_FALSE(describes_graph(Diagnostic::Kind::DuplicateNodeId));
    EXPECT_FALSE(describes_graph(Diagnostic::Kind::DefaultProfileRepaired));
    EXPECT_TRUE(describes_graph(Diagnostic::Kind::LinkTypeMismatch));
    EXPECT_EQ(count_kind(still_applying(loaded.diagnostics, loaded.graph, registry),
                         Diagnostic::Kind::DuplicateNodeId), 0);
}

TEST(LoadDiagnostics, AnInputLinkedTwiceIsAProblemUntilOneLinkGoes)
{
    NodeRegistry const registry = float_registry();
    auto loaded = piper::v2::deserialize(mismatched_link, registry);
    ASSERT_TRUE(loaded.graph.add_link({ 1, "out" }, { 2, "in" }, "float"));
    loaded = piper::v2::deserialize(piper::v2::serialize(loaded.graph), registry);
    EXPECT_EQ(count_kind(still_applying(loaded.diagnostics, loaded.graph, registry),
                         Diagnostic::Kind::InputLinkedTwice), 1);
    loaded.graph.remove_link(1);
    EXPECT_EQ(count_kind(still_applying(loaded.diagnostics, loaded.graph, registry),
                         Diagnostic::Kind::InputLinkedTwice), 0);
}
