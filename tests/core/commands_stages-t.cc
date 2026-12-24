#include <gtest/gtest.h>

#include <memory>

#include "piper/command_stack.h"
#include "piper/commands/stages.h"
#include "piper/graph.h"

using namespace piper;

TEST(StageCommands, AddRemovePreservePosition)
{
    Graph g;
    g.add_stage({ "first",  rgba{} });
    g.add_stage({ "second", rgba{} });
    g.add_stage({ "third",  rgba{} });

    CommandStack stack;
    stack.push(std::make_unique<RemoveStageCommand>("second"), g);

    ASSERT_EQ(g.stages().size(), 2u);
    EXPECT_EQ(g.stages()[0].name, "first");
    EXPECT_EQ(g.stages()[1].name, "third");

    stack.undo(g);
    ASSERT_EQ(g.stages().size(), 3u);
    EXPECT_EQ(g.stages()[0].name, "first");
    EXPECT_EQ(g.stages()[1].name, "second");   // restored at index 1
    EXPECT_EQ(g.stages()[2].name, "third");
}

TEST(StageCommands, MoveStageRevertsOrder)
{
    Graph g;
    g.add_stage({ "a", rgba{} });
    g.add_stage({ "b", rgba{} });
    g.add_stage({ "c", rgba{} });

    CommandStack stack;
    // Top-to-bottom drop ("a" dropped onto "c"): a goes after c.
    stack.push(std::make_unique<MoveStageCommand>("a", "c"), g);

    ASSERT_EQ(g.stages().size(), 3u);
    EXPECT_EQ(g.stages()[0].name, "b");
    EXPECT_EQ(g.stages()[1].name, "c");
    EXPECT_EQ(g.stages()[2].name, "a");

    stack.undo(g);
    EXPECT_EQ(g.stages()[0].name, "a");
    EXPECT_EQ(g.stages()[1].name, "b");
    EXPECT_EQ(g.stages()[2].name, "c");
}

TEST(StageCommands, MoveStageBottomToTopDropsBeforeTarget)
{
    Graph g;
    g.add_stage({ "a", rgba{} });
    g.add_stage({ "b", rgba{} });
    g.add_stage({ "c", rgba{} });

    CommandStack stack;
    // Bottom-to-top drop ("c" dropped onto "a"): c goes before a.
    stack.push(std::make_unique<MoveStageCommand>("c", "a"), g);

    ASSERT_EQ(g.stages().size(), 3u);
    EXPECT_EQ(g.stages()[0].name, "c");
    EXPECT_EQ(g.stages()[1].name, "a");
    EXPECT_EQ(g.stages()[2].name, "b");

    stack.undo(g);
    EXPECT_EQ(g.stages()[0].name, "a");
    EXPECT_EQ(g.stages()[2].name, "c");
}

TEST(StageCommands, SetStageColorRoundTrip)
{
    Graph g;
    rgba const initial = rgba::from_components(0x10, 0x20, 0x30, 0xFF);
    g.add_stage({ "render", initial });

    CommandStack stack;
    rgba const updated = rgba::from_components(0xAA, 0xBB, 0xCC, 0xFF);
    stack.push(std::make_unique<SetStageColorCommand>("render", updated), g);
    EXPECT_EQ(g.stages()[0].color, updated);

    stack.undo(g);
    EXPECT_EQ(g.stages()[0].color, initial);

    stack.redo(g);
    EXPECT_EQ(g.stages()[0].color, updated);
}

TEST(StageCommands, SetStageColorUnknownIsNoop)
{
    Graph g;
    rgba const initial = rgba::from_components(0x10, 0x20, 0x30, 0xFF);
    g.add_stage({ "render", initial });

    CommandStack stack;
    rgba const c = rgba::from_components(0x11, 0x22, 0x33, 0xFF);
    stack.push(std::make_unique<SetStageColorCommand>("nope", c), g);
    EXPECT_EQ(g.stages()[0].color, initial);
    stack.undo(g);
    EXPECT_EQ(g.stages()[0].color, initial);
}

TEST(StageCommands, NewStagesTakeTheNextFreeColour)
{
    Graph g;
    CommandStack stack;
    for (char const* name : { "a", "b", "c" })
    {
        stack.push(std::make_unique<AddStageCommand>(Stage{ name, {} }), g);
    }
    rgba const a = g.stages()[0].color;
    rgba const b = g.stages()[1].color;
    EXPECT_NE(a, rgba{});
    EXPECT_NE(a, b);
    EXPECT_NE(b, g.stages()[2].color);
    EXPECT_NE(a, g.stages()[2].color);

    stack.push(std::make_unique<RemoveStageCommand>("a"), g);
    stack.push(std::make_unique<AddStageCommand>(Stage{ "d", {} }), g);
    EXPECT_EQ(g.stages()[2].color, a);
    stack.undo(g);
    stack.redo(g);
    EXPECT_EQ(g.stages()[2].color, a);

    Stage const white{ "white", 0xFFFFFFFFu };
    ASSERT_FALSE(g.add_stage(white));
    EXPECT_EQ(g.stages()[3].color, white.color);
}

TEST(StageCommands, UndoOfARefusedAddKeepsTheStage)
{
    Graph g;
    g.add_stage({ "a", rgba{ 1 } });
    CommandStack stack;
    stack.push(std::make_unique<AddStageCommand>(Stage{ "a", rgba{ 2 } }), g);
    stack.undo(g);
    ASSERT_EQ(g.stages().size(), 1u);
    EXPECT_EQ(g.stages()[0].color, rgba{ 1 });
}
