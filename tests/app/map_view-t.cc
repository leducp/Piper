#include <gtest/gtest.h>

#include "piper/app/map_view.h"

using Box = piper::canvas::Aabb;
using namespace piper::studio;

TEST(MapView, FitsAndCentresTheGraph)
{
    Box const graph{ ImVec2{ 100.0f, 0.0f }, ImVec2{ 500.0f, 100.0f } };
    Box const map{ ImVec2{ 0.0f, 0.0f }, ImVec2{ 220.0f, 120.0f } };
    MapTransform const t = fit_map(graph, map, 10.0f);

    EXPECT_FLOAT_EQ(t.scale, 0.5f);
    ImVec2 const lo = t.to_map(graph.min);
    ImVec2 const hi = t.to_map(graph.max);
    EXPECT_FLOAT_EQ(lo.x, 10.0f);
    EXPECT_FLOAT_EQ(hi.x, 210.0f);
    EXPECT_FLOAT_EQ(lo.y, 35.0f);
    EXPECT_FLOAT_EQ(hi.y, 85.0f);

    ImVec2 const back = t.to_canvas(ImVec2{ 110.0f, 60.0f });
    EXPECT_FLOAT_EQ(back.x, 300.0f);
    EXPECT_FLOAT_EQ(back.y, 50.0f);
}

TEST(MapView, DegenerateGraphStillMaps)
{
    Box const dot{ ImVec2{ 5.0f, 5.0f }, ImVec2{ 5.0f, 5.0f } };
    MapTransform const t = fit_map(dot, Box{ ImVec2{}, ImVec2{ 100.0f, 50.0f } }, 0.0f);
    EXPECT_GT(t.scale, 0.0f);
    ImVec2 const p = t.to_map(dot.min);
    EXPECT_FLOAT_EQ(p.x, 50.0f);
    EXPECT_FLOAT_EQ(p.y, 25.0f);
}

TEST(MapView, ShowsAllOnlyWhenTheGraphIsInView)
{
    Box const graph{ ImVec2{ 0.0f, 0.0f }, ImVec2{ 100.0f, 100.0f } };
    EXPECT_TRUE(shows_all(Box{ ImVec2{ -10.0f, -10.0f }, ImVec2{ 200.0f, 200.0f } }, graph));
    EXPECT_FALSE(shows_all(Box{ ImVec2{ 10.0f, -10.0f }, ImVec2{ 200.0f, 200.0f } }, graph));
    EXPECT_FALSE(shows_all(Box{ ImVec2{ -10.0f, -10.0f }, ImVec2{ 50.0f, 200.0f } }, graph));
}

TEST(MapView, MergeAndIntersect)
{
    Box const a{ ImVec2{ 0.0f, 0.0f }, ImVec2{ 10.0f, 10.0f } };
    Box const b{ ImVec2{ 5.0f, -5.0f }, ImVec2{ 20.0f, 8.0f } };
    Box const m = a.joined(b);
    EXPECT_FLOAT_EQ(m.min.y, -5.0f);
    EXPECT_FLOAT_EQ(m.max.x, 20.0f);

    Box const i = intersect(a, b);
    EXPECT_FLOAT_EQ(i.min.x, 5.0f);
    EXPECT_FLOAT_EQ(i.max.y, 8.0f);

    Box const none = intersect(a, Box{ ImVec2{ 50.0f, 50.0f }, ImVec2{ 60.0f, 60.0f } });
    EXPECT_FLOAT_EQ(none.width(), 0.0f);
    EXPECT_FLOAT_EQ(none.height(), 0.0f);
}

TEST(MapView, NearestStaysInTheBox)
{
    Box const box{ ImVec2{ 0.0f, 0.0f }, ImVec2{ 10.0f, 20.0f } };
    ImVec2 const inside = nearest(box, ImVec2{ 4.0f, 5.0f });
    EXPECT_FLOAT_EQ(inside.x, 4.0f);
    EXPECT_FLOAT_EQ(inside.y, 5.0f);
    ImVec2 const outside = nearest(box, ImVec2{ -3.0f, 1.0e9f });
    EXPECT_FLOAT_EQ(outside.x, 0.0f);
    EXPECT_FLOAT_EQ(outside.y, 20.0f);
}
