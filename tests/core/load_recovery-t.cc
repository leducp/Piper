#include <gtest/gtest.h>

#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "piper/builtin_nodes.h"
#include "piper/label.h"
#include "piper/registry.h"
#include "piper/serialize_v2.h"

using namespace piper;
using nlohmann::json;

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
            pipeline.update(json::parse(extra));
            return v2::deserialize(json{ { "version", 3 }, { "pipelines", { pipeline } } }.dump(), registry);
        }

        static int schema_errors(std::vector<Diagnostic> const& diagnostics)
        {
            int count = 0;
            for (Diagnostic const& d : diagnostics)
            {
                if (d.kind == Diagnostic::Kind::SchemaError)
                {
                    ++count;
                }
            }
            return count;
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
        EXPECT_EQ(schema_errors(loaded.diagnostics), 5);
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
            EXPECT_EQ(schema_errors(loaded.diagnostics), 1);
            EXPECT_EQ(loaded.graph.nodes().size(), 2u);
            EXPECT_NE(v2::serialize(loaded.graph).find("\"ok\""), std::string::npos);
        }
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
