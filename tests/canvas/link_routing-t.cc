#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include "piper/canvas/cull.h"

using namespace piper::canvas;

TEST(LinkBezier, EndpointsArePassedThrough)
{
    auto const bez = link_bezier({ 100.0f, 50.0f }, { 300.0f, 75.0f }, 50.0f);
    EXPECT_FLOAT_EQ(bez.a.x, 100.0f);
    EXPECT_FLOAT_EQ(bez.a.y,  50.0f);
    EXPECT_FLOAT_EQ(bez.b.x, 300.0f);
    EXPECT_FLOAT_EQ(bez.b.y,  75.0f);
}

TEST(LinkBezier, ControlPointsExtendHorizontallyByDxOver2)
{
    // |dx| = 200, dx*0.5 = 100, base strength 50 -> ext = 100.
    auto const bez = link_bezier({ 100.0f, 100.0f }, { 300.0f, 100.0f }, 50.0f);
    EXPECT_FLOAT_EQ(bez.c1.x, 200.0f);
    EXPECT_FLOAT_EQ(bez.c1.y, 100.0f);
    EXPECT_FLOAT_EQ(bez.c2.x, 200.0f);
    EXPECT_FLOAT_EQ(bez.c2.y, 100.0f);
}

TEST(LinkBezier, ShortDistanceFallsBackToMinStrength)
{
    // |dx| = 10, dx*0.5 = 5, base strength 50 -> ext = 50.
    auto const bez = link_bezier({ 100.0f, 0.0f }, { 110.0f, 0.0f }, 50.0f);
    EXPECT_FLOAT_EQ(bez.c1.x, 150.0f);
    EXPECT_FLOAT_EQ(bez.c2.x,  60.0f);
}

TEST(LinkBezier, ReverseDirectionStillExtendsControlPointsAway)
{
    // Output to the right of input -- bezier sweeps as an S-curve.
    auto const bez = link_bezier({ 300.0f, 100.0f }, { 100.0f, 100.0f }, 50.0f);
    // |dx| = 200, ext = 100. c1 leaves a to the right; c2 leaves b to the left.
    EXPECT_FLOAT_EQ(bez.c1.x, 400.0f);
    EXPECT_FLOAT_EQ(bez.c2.x,   0.0f);
}

TEST(LinkBezier, ControlPointsHaveSameYAsEndpoints)
{
    auto const bez = link_bezier({ 0.0f, 50.0f }, { 200.0f, 150.0f }, 50.0f);
    EXPECT_FLOAT_EQ(bez.c1.y,  50.0f);
    EXPECT_FLOAT_EQ(bez.c2.y, 150.0f);
}

TEST(ClipSegment, KeepsOnlyTheInsidePart)
{
    Aabb const box{ { 0.0f, 0.0f }, { 100.0f, 100.0f } };
    auto const across = clip_segment(Segment{ { -50.0f, 50.0f }, { 150.0f, 50.0f } }, box);
    ASSERT_TRUE(across.has_value());
    EXPECT_FLOAT_EQ(across->a.x, 0.0f);
    EXPECT_FLOAT_EQ(across->b.x, 100.0f);
    EXPECT_FLOAT_EQ(across->b.y, 50.0f);

    EXPECT_FALSE(clip_segment(Segment{ { -50.0f, 120.0f }, { 150.0f, 120.0f } }, box).has_value());
    EXPECT_FALSE(clip_segment(Segment{ { -80.0f, 50.0f }, { 50.0f, 180.0f } }, box).has_value());
    float const inf = std::numeric_limits<float>::infinity();
    EXPECT_FALSE(clip_segment(Segment{ { 0.0f, 0.0f }, { inf, 50.0f } }, box).has_value());
}

TEST(BezierDashes, CoverTheWholeCurveWhenItIsVisible)
{
    Aabb const view{ { -10.0f, -10.0f }, { 1000.0f, 100.0f } };
    auto const dashes = bezier_dashes(link_bezier({ 0.0f, 50.0f }, { 200.0f, 50.0f }, 50.0f), 6.0f, 4.0f, view);
    float on = 0.0f;
    for (Segment const& s : dashes)
    {
        on += std::hypot(s.b.x - s.a.x, s.b.y - s.a.y);
    }
    EXPECT_NEAR(on, 200.0f * 0.6f, 0.5f);
    EXPECT_FLOAT_EQ(dashes.front().a.x, 0.0f);
}

TEST(BezierDashes, AHugeWireOnlyCostsItsVisiblePart)
{
    Aabb const view{ { 0.0f, 0.0f }, { 1000.0f, 1000.0f } };
    for (float far : { 1.0e6f, 1.0e12f, 1.0e30f })
    {
        auto const bez = link_bezier({ -far, 500.0f }, { far, 500.0f }, 50.0f);
        auto const dashes = bezier_dashes(bez, 0.6f, 0.4f, view);
        EXPECT_FALSE(dashes.empty()) << far;
        EXPECT_LE(dashes.size(), 1000u + 2u * 48u) << far;
        for (Segment const& s : dashes)
        {
            EXPECT_GE(s.a.x, 0.0f);
            EXPECT_LE(s.b.x, 1000.0f);
        }
    }
}

TEST(BezierDashes, NothingOffScreenOrWithoutALength)
{
    Aabb const view{ { 0.0f, 0.0f }, { 100.0f, 100.0f } };
    EXPECT_TRUE(bezier_dashes(link_bezier({ 0.0f, 500.0f }, { 900.0f, 500.0f }, 50.0f), 6.0f, 4.0f, view).empty());
    EXPECT_TRUE(bezier_dashes(link_bezier({ 0.0f, 50.0f }, { 90.0f, 50.0f }, 50.0f), 0.0f, 0.0f, view).empty());
}
