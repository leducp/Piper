#include <gtest/gtest.h>

#include "piper/app/map_view.h"

using piper::Point;
using namespace piper::studio;

TEST(MapView, FitsAndCentresTheGraph)
{
    Box const graph{ Point{ 100.0f, 0.0f }, Point{ 500.0f, 100.0f } };
    Box const map{ Point{ 0.0f, 0.0f }, Point{ 220.0f, 120.0f } };
    MapTransform const t = fit_map(graph, map, 10.0f);

    EXPECT_FLOAT_EQ(t.scale, 0.5f);
    Point const lo = t.to_map(graph.min);
    Point const hi = t.to_map(graph.max);
    EXPECT_FLOAT_EQ(lo.x, 10.0f);
    EXPECT_FLOAT_EQ(hi.x, 210.0f);
    EXPECT_FLOAT_EQ(lo.y, 35.0f);
    EXPECT_FLOAT_EQ(hi.y, 85.0f);

    Point const back = t.to_canvas(Point{ 110.0f, 60.0f });
    EXPECT_FLOAT_EQ(back.x, 300.0f);
    EXPECT_FLOAT_EQ(back.y, 50.0f);
}

TEST(MapView, DegenerateGraphStillMaps)
{
    Box const dot{ Point{ 5.0f, 5.0f }, Point{ 5.0f, 5.0f } };
    MapTransform const t = fit_map(dot, Box{ Point{}, Point{ 100.0f, 50.0f } }, 0.0f);
    EXPECT_GT(t.scale, 0.0f);
    Point const p = t.to_map(dot.min);
    EXPECT_FLOAT_EQ(p.x, 50.0f);
    EXPECT_FLOAT_EQ(p.y, 25.0f);
}

TEST(MapView, ShowsAllOnlyWhenTheGraphIsInView)
{
    Box const graph{ Point{ 0.0f, 0.0f }, Point{ 100.0f, 100.0f } };
    EXPECT_TRUE(shows_all(Box{ Point{ -10.0f, -10.0f }, Point{ 200.0f, 200.0f } }, graph));
    EXPECT_FALSE(shows_all(Box{ Point{ 10.0f, -10.0f }, Point{ 200.0f, 200.0f } }, graph));
    EXPECT_FALSE(shows_all(Box{ Point{ -10.0f, -10.0f }, Point{ 50.0f, 200.0f } }, graph));
}

TEST(MapView, MergeAndIntersect)
{
    Box const a{ Point{ 0.0f, 0.0f }, Point{ 10.0f, 10.0f } };
    Box const b{ Point{ 5.0f, -5.0f }, Point{ 20.0f, 8.0f } };
    Box const m = merge(a, b);
    EXPECT_FLOAT_EQ(m.min.y, -5.0f);
    EXPECT_FLOAT_EQ(m.max.x, 20.0f);

    Box const i = intersect(a, b);
    EXPECT_FLOAT_EQ(i.min.x, 5.0f);
    EXPECT_FLOAT_EQ(i.max.y, 8.0f);

    Box const none = intersect(a, Box{ Point{ 50.0f, 50.0f }, Point{ 60.0f, 60.0f } });
    EXPECT_FLOAT_EQ(none.width(), 0.0f);
    EXPECT_FLOAT_EQ(none.height(), 0.0f);
}

TEST(MapView, NearestStaysInTheBox)
{
    Box const box{ Point{ 0.0f, 0.0f }, Point{ 10.0f, 20.0f } };
    Point const inside = nearest(box, Point{ 4.0f, 5.0f });
    EXPECT_FLOAT_EQ(inside.x, 4.0f);
    EXPECT_FLOAT_EQ(inside.y, 5.0f);
    Point const outside = nearest(box, Point{ -3.0f, 1.0e9f });
    EXPECT_FLOAT_EQ(outside.x, 0.0f);
    EXPECT_FLOAT_EQ(outside.y, 20.0f);
}
