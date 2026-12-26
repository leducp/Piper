#include <gtest/gtest.h>

#include <limits>
#include <set>
#include <string>

#include "piper/graph.h"

#include "test_helpers.h"

using namespace piper;
using piper::fixtures::make_adder;

TEST(GraphLimits, ReservedIdsCannotBeInserted)
{
    Graph g;
    NodeId const a = g.add_node(make_adder(), "a", "", Point{});
    NodeId const b = g.add_node(make_adder(), "b", "", Point{});
    for (uint64_t const id : { uint64_t{ 0 }, std::numeric_limits<uint64_t>::max() })
    {
        Node node;
        node.id = id;
        EXPECT_EQ(g.insert_node(node), GraphError::InvalidId);
        EXPECT_EQ(g.insert_link(Link{ id, { a, "out" }, { b, "a" }, "float" }), GraphError::InvalidId);
        Label label;
        label.id = id;
        EXPECT_EQ(g.insert_label(label), GraphError::InvalidId);
        Annotation annotation;
        annotation.id = id;
        EXPECT_EQ(g.insert_annotation(annotation), GraphError::InvalidId);
    }
    EXPECT_EQ(g.add_node(make_adder(), "c", "", Point{}), b + 1);
    EXPECT_EQ(g.add_link({ a, "out" }, { b, "a" }, "float"), LinkId{ 1 });
}

TEST(GraphLimits, StagesOutnumberThePalette)
{
    Graph g;
    std::set<uint32_t> colours;
    for (int i = 0; i < 1000; ++i)
    {
        ASSERT_FALSE(g.add_stage({ std::to_string(i), rgba{} }));
        EXPECT_NE(g.stages().back().color, rgba{});
        colours.insert(g.stages().back().color.value);
        if (i == 635)
        {
            EXPECT_EQ(colours.size(), 636u);
        }
    }
    EXPECT_EQ(g.stages().size(), 1000u);
}
