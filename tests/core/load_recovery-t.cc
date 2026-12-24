#include <gtest/gtest.h>

#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "piper/builtin_nodes.h"
#include "piper/label.h"
#include "piper/registry.h"
#include "piper/serialize_v2.h"

#include "test_helpers.h"

using namespace piper;
using nlohmann::json;
using piper::fixtures::of_kind;

namespace piper_load_recovery_test
{
    struct LoadRecovery : ::testing::Test
    {
        NodeRegistry registry;

        void SetUp() override { register_builtin_nodes(registry); }

        // Two nodes, with `extra` merged into the pipeline.
        v2::LoadResult load(char const* extra)
        {
            json pipeline = json::parse(R"({
                "nodes": [ { "id": 1, "type": "low_pass<float>", "name": "a", "pos": [1, 2] },
                           { "id": 2, "type": "low_pass<float>", "name": "b", "pos": [3, 4] } ] })");
            for (json& node : pipeline["nodes"])
            {
                node["attrs"] = json::parse(R"([ { "name": "in",  "data_type": "float", "role": "input" },
                                                 { "name": "out", "data_type": "float", "role": "output" } ])");
            }
            pipeline.update(json::parse(extra));
            return v2::deserialize(json{ { "version", 3 }, { "pipelines", { pipeline } } }.dump(), registry);
        }
    };

    TEST_F(LoadRecovery, LinksOfLabelsSurvive)
    {
        Graph g;
        NodeType const& low_pass = *registry.find("low_pass<float>");
        NodeId const a = g.add_node(low_pass, "a", "", Point{});
        NodeId const b = g.add_node(low_pass, "b", "", Point{});
        Label in;
        in.id   = 10;
        in.name = "x";
        in.kind = LabelKind::In;
        Label out = in;
        out.id    = 11;
        out.kind  = LabelKind::Out;
        ASSERT_FALSE(g.insert_label(in));
        ASSERT_FALSE(g.insert_label(out));
        ASSERT_FALSE(g.insert_link(Link{ 1, { a, "out" }, { in.id, label_pin_name }, "float" }));
        ASSERT_FALSE(g.insert_link(Link{ 2, { out.id, label_pin_name }, { b, "in" }, "float" }));

        std::string const text = v2::serialize(g, "main");
        v2::LoadResult const loaded = v2::deserialize(text, registry);
        EXPECT_EQ(loaded.graph.links().size(), 2u);
        EXPECT_EQ(v2::serialize(loaded.graph, "main"), text);
    }

    TEST_F(LoadRecovery, NumberOutOfRangeIsSavedAsTyped)
    {
        Graph g;
        NodeId const id = g.add_node(*registry.find("low_pass<float>"), "a", "", Point{});
        std::string const member = "cutoff";
        ASSERT_FALSE(g.set_attr_value(id, member, "1e999"));
        std::string text;
        ASSERT_NO_THROW(text = v2::serialize(g));
        v2::LoadResult const loaded = v2::deserialize(text, registry);
        EXPECT_EQ(loaded.graph.find_node(id)->find_attr(member)->value, "1e999");
    }

    TEST_F(LoadRecovery, BadPointsKeepTheirOwner)
    {
        v2::LoadResult const loaded = load(R"({
            "nodes": [ { "id": 1, "type": "low_pass<float>", "pos": [1e300, 2] },
                       { "id": 2, "type": "low_pass<float>", "pos": [null, null] } ],
            "labels":      [ { "id": 3, "name": "l", "pos": [0, -1e300] } ],
            "annotations": [ { "id": 1, "pos": [1e300, 0], "size": ["w", 1] } ] })");
        EXPECT_EQ(of_kind(loaded.diagnostics, Diagnostic::Kind::SchemaError).size(), 5u);
        ASSERT_EQ(loaded.graph.nodes().size(), 2u);
        EXPECT_EQ(loaded.graph.nodes()[0].pos.x, 0.0f);
        ASSERT_EQ(loaded.graph.labels().size(), 1u);
        EXPECT_EQ(loaded.graph.labels()[0].pos.y, 0.0f);
        ASSERT_EQ(loaded.graph.annotations().size(), 1u);
        EXPECT_EQ(loaded.graph.annotations()[0].size.x, Annotation{}.size.x);
    }

    TEST_F(LoadRecovery, MalformedEntryLeavesTheRest)
    {
        for (char const* extra : {
                 R"({ "stages":      [ { "name": 3 }, { "name": "ok" } ] })",
                 R"({ "labels":      [ { "id": "x" }, { "id": 9, "name": "ok" } ] })",
                 R"({ "annotations": [ { "id": "x" }, { "id": 9, "text": "ok" } ] })",
                 R"({ "profiles":    [ { "name": 3 }, { "name": "ok" } ] })",
                 R"({ "profiles":    [ { "name": "ok", "per_node": [ { "node": "x", "mode": "enable" },
                                                                    { "node": 1, "mode": "disable" } ] } ] })" })
        {
            SCOPED_TRACE(extra);
            v2::LoadResult loaded;
            ASSERT_NO_THROW(loaded = load(extra));
            EXPECT_EQ(of_kind(loaded.diagnostics, Diagnostic::Kind::SchemaError).size(), 1u);
            EXPECT_EQ(loaded.graph.nodes().size(), 2u);
            EXPECT_NE(v2::serialize(loaded.graph).find("\"ok\""), std::string::npos);
        }
    }

    TEST_F(LoadRecovery, MalformedColoursAreReported)
    {
        for (char const* extra : {
                 R"({ "annotations": [ { "id": 1, "color": "red" } ] })",
                 R"({ "annotations": [ { "id": 1, "color": 7 } ] })",
                 R"({ "labels":      [ { "id": 9, "color": 7 } ] })",
                 R"({ "stages":      [ { "name": "s", "color": 7 } ] })" })
        {
            SCOPED_TRACE(extra);
            v2::LoadResult const loaded = load(extra);
            EXPECT_EQ(of_kind(loaded.diagnostics, Diagnostic::Kind::SchemaError).size(), 1u);
            EXPECT_EQ(loaded.graph.annotations().size() + loaded.graph.labels().size() + loaded.graph.stages().size(), 1u);
        }
    }

    TEST_F(LoadRecovery, ReservedIdsAreRefused)
    {
        for (char const* id : { "0", "18446744073709551615" })
        {
            for (std::string const& entry : {
                     R"("nodes":       [ { "id": ID, "type": "low_pass<float>" }, { "id": ID, "type": "low_pass<float>" } ])",
                     R"("links":       [ { "id": ID, "from": { "node": 1, "attr": "out" }, "to": { "node": 2, "attr": "in" } },
                                         { "id": ID, "from": { "node": 2, "attr": "out" }, "to": { "node": 1, "attr": "in" } } ])",
                     R"("labels":      [ { "id": ID }, { "id": ID } ])",
                     R"("annotations": [ { "id": ID }, { "id": ID } ])" })
            {
                std::string extra = "{" + entry + "}";
                for (std::size_t at = extra.find("ID"); at != std::string::npos; at = extra.find("ID"))
                {
                    extra.replace(at, 2, id);
                }
                SCOPED_TRACE(extra);
                v2::LoadResult loaded = load(extra.c_str());
                EXPECT_EQ(of_kind(loaded.diagnostics, Diagnostic::Kind::SchemaError).size(), 2u);
                EXPECT_EQ(loaded.graph.links().size() + loaded.graph.labels().size() + loaded.graph.annotations().size(), 0u);
                NodeId const added = loaded.graph.add_node(*registry.find("low_pass<float>"), "new", "", Point{});
                EXPECT_NE(loaded.graph.find_node(added), nullptr);
            }
        }
    }

    TEST_F(LoadRecovery, ASecondLinkIntoAnInputIsReportedAndKept)
    {
        v2::LoadResult const loaded = load(R"({
            "labels": [ { "id": 3, "kind": "in", "name": "l" } ],
            "links":  [ { "id": 1, "from": { "node": 1, "attr": "out" }, "to": { "node": 2, "attr": "in" } },
                        { "id": 2, "from": { "node": 2, "attr": "out" }, "to": { "node": 2, "attr": "in" } },
                        { "id": 3, "from": { "node": 1, "attr": "out" }, "to": { "node": 3, "attr": "pin" } },
                        { "id": 4, "from": { "node": 2, "attr": "out" }, "to": { "node": 3, "attr": "pin" } } ] })");
        EXPECT_EQ(loaded.graph.links().size(), 4u);
        auto const twice = of_kind(loaded.diagnostics, Diagnostic::Kind::InputLinkedTwice);
        ASSERT_EQ(twice.size(), 2u);
        EXPECT_EQ(twice[0].node_id, 2u);
        EXPECT_EQ(twice[0].attr_name, "in");
        EXPECT_EQ(twice[0].link_id, 2u);
        EXPECT_EQ(twice[1].node_id, 3u);
        EXPECT_EQ(twice[0].severity(), Diagnostic::Severity::Error);
    }

    TEST_F(LoadRecovery, SectionsOfAnotherTypeAreReported)
    {
        for (char const* extra : {
                 R"({ "nodes": {} })", R"({ "links": {} })", R"({ "stages": "s" })", R"({ "profiles": 3 })",
                 R"({ "labels": null })", R"({ "annotations": {} })", R"({ "meta": [] })",
                 R"({ "nodes": [ { "id": 1, "type": "low_pass<float>", "attrs": {} } ] })",
                 R"({ "nodes": [ { "id": 1, "type": "low_pass<float>", "attrs": [
                      { "name": "cutoff", "data_type": "float", "role": "member", "mode_overloads": [] } ] } ] })",
                 R"({ "profiles": [ { "name": "p", "per_node": {} } ] })" })
        {
            SCOPED_TRACE(extra);
            EXPECT_EQ(of_kind(load(extra).diagnostics, Diagnostic::Kind::SchemaError).size(), 1u);
        }
        for (char const* text : { R"({ "version": 3, "types": {} })",
                                  R"({ "version": 3, "types": [ { "type": "t", "attributes": {} } ] })" })
        {
            SCOPED_TRACE(text);
            EXPECT_EQ(v2::deserialize_registry(text).diagnostics.size(), 1u);
        }
    }

    TEST_F(LoadRecovery, DeepNestingFails)
    {
        std::string const deep  = std::string(200'000, '[') + std::string(200'000, ']');
        std::string const graph = R"({"version": 3, "pipelines": [ { "meta": { "k": )" + deep + " } } ]}";
        EXPECT_THROW(v2::deserialize_bundle(graph, registry), std::runtime_error);
        EXPECT_THROW(v2::split_bundle(graph), std::runtime_error);
        EXPECT_THROW(v2::deserialize_registry(R"({"version": 3, "x": )" + deep + "}"), std::runtime_error);
    }

    TEST_F(LoadRecovery, UnreadableFilesFail)
    {
        for (char const* text : { "{", "[]", R"({"version": "3"})", R"({"version": 2, "pipelines": []})", R"({"version": 99})",
                                  R"({"version": 3, "nodes": []})", R"({"version": 3, "x": 1e999})" })
        {
            SCOPED_TRACE(text);
            EXPECT_THROW(v2::deserialize_bundle(text, registry), std::runtime_error);
        }
    }

    TEST_F(LoadRecovery, SplitBundleKeepsWhatCannotBeLoaded)
    {
        json const file = json::parse(R"({ "version": 3, "pipelines": [ 7, { "name": "a", "unknown": [1] }, { "name": "b" } ] })");
        std::vector<std::string> const parts = v2::split_bundle(file.dump());
        ASSERT_EQ(parts.size(), 3u);
        EXPECT_EQ(v2::deserialize_bundle(parts[1], registry).pipelines.at(0).name, "a");
        EXPECT_EQ(json::parse(v2::join_bundles(parts)), file);
    }
}
