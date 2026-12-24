#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "piper/command_stack.h"
#include "piper/commands/nodes.h"
#include "piper/graph.h"

#include "test_helpers.h"

using namespace piper;
using piper::fixtures::make_adder;

TEST(AddNodeCommand, AddRevertReaddRestoresExactId)
{
    Graph g;
    auto type = make_adder();
    CommandStack stack;

    auto cmd = std::make_unique<AddNodeCommand>(type, "n", "control", Point{ 5, 5 });
    AddNodeCommand* cmd_ptr = cmd.get();
    stack.push(std::move(cmd), g);

    NodeId const original_id = cmd_ptr->node_id();
    ASSERT_NE(original_id, invalid_node_id);

    stack.undo(g);
    EXPECT_EQ(g.find_node(original_id), nullptr);

    stack.redo(g);
    auto const* restored = g.find_node(original_id);
    ASSERT_NE(restored, nullptr);
    EXPECT_EQ(restored->name, "n");
    EXPECT_EQ(restored->stage, "control");
}

TEST(AddNodeCommand, AttrEditsBetweenApplyAndRevertSurviveRedo)
{
    Graph g;
    auto type = make_adder();
    CommandStack stack;

    auto cmd = std::make_unique<AddNodeCommand>(type, "n", "", Point{});
    AddNodeCommand* cmd_ptr = cmd.get();
    stack.push(std::move(cmd), g);
    NodeId const id = cmd_ptr->node_id();

    // Independent edit: change attr value (not via the command stack).
    g.set_attr_value(id, "k", "9.9");

    stack.undo(g);  // captures the edit into the snapshot
    stack.redo(g);

    auto const* restored = g.find_node(id);
    ASSERT_NE(restored, nullptr);
    auto const* k = restored->find_attr("k");
    ASSERT_NE(k, nullptr);
    EXPECT_EQ(k->value, "9.9");
}

TEST(DeleteNodeCommand, RestoresNodeAndIncidentLinks)
{
    Graph g;
    auto type = make_adder();
    auto a = g.add_node(type, "a", "", {});
    auto b = g.add_node(type, "b", "", {});
    auto c = g.add_node(type, "c", "", {});
    EXPECT_TRUE(g.add_link({ a, "out" }, { b, "a" }, "float"));
    EXPECT_TRUE(g.add_link({ b, "out" }, { c, "a" }, "float"));
    EXPECT_TRUE(g.add_link({ a, "out" }, { c, "a" }, "float"));
    ASSERT_EQ(g.links().size(), 3u);

    CommandStack stack;
    stack.push(std::make_unique<DeleteNodeCommand>(b), g);
    EXPECT_EQ(g.nodes().size(), 2u);
    EXPECT_EQ(g.links().size(), 1u);

    stack.undo(g);
    EXPECT_EQ(g.nodes().size(), 3u);
    EXPECT_EQ(g.links().size(), 3u);
    EXPECT_NE(g.find_node(b), nullptr);
}

TEST(MoveNodeCommand, ApplyRevertRoundTrip)
{
    Graph g;
    auto type = make_adder();
    auto id = g.add_node(type, "n", "", Point{ 10, 10 });
    CommandStack stack;

    stack.push(std::make_unique<MoveNodeCommand>(id, Point{ 100, 200 }), g);
    Point const moved{ 100, 200 };
    EXPECT_EQ(g.find_node(id)->pos, moved);

    stack.undo(g);
    Point const original{ 10, 10 };
    EXPECT_EQ(g.find_node(id)->pos, original);

    stack.redo(g);
    EXPECT_EQ(g.find_node(id)->pos, moved);
}

TEST(RenameNodeCommand, ApplyRevertRoundTrip)
{
    Graph g;
    auto type = make_adder();
    auto id = g.add_node(type, "old", "", {});
    CommandStack stack;

    stack.push(std::make_unique<RenameNodeCommand>(id, "new"), g);
    EXPECT_EQ(g.find_node(id)->name, "new");

    stack.undo(g);
    EXPECT_EQ(g.find_node(id)->name, "old");

    stack.redo(g);
    EXPECT_EQ(g.find_node(id)->name, "new");
}

TEST(SetNodeStageCommand, ApplyRevertRoundTrip)
{
    Graph g;
    auto type = make_adder();
    auto id = g.add_node(type, "n", "control", {});
    CommandStack stack;

    stack.push(std::make_unique<SetNodeStageCommand>(id, "feedback"), g);
    EXPECT_EQ(g.find_node(id)->stage, "feedback");

    stack.undo(g);
    EXPECT_EQ(g.find_node(id)->stage, "control");

    stack.redo(g);
    EXPECT_EQ(g.find_node(id)->stage, "feedback");
}

TEST(CreateLinkCommand, ApplyRevertRoundTripPreservesId)
{
    Graph g;
    auto type = make_adder();
    auto a = g.add_node(type, "a", "", {});
    auto b = g.add_node(type, "b", "", {});
    CommandStack stack;

    auto cmd = std::make_unique<CreateLinkCommand>(PinRef{ a, "out" }, PinRef{ b, "a" }, "float");
    CreateLinkCommand* cmd_ptr = cmd.get();
    stack.push(std::move(cmd), g);
    LinkId const original = cmd_ptr->link_id();
    ASSERT_NE(original, invalid_link_id);

    stack.undo(g);
    EXPECT_EQ(g.find_link(original), nullptr);

    stack.redo(g);
    EXPECT_NE(g.find_link(original), nullptr);
}

TEST(DeleteLinkCommand, RestoresExactLink)
{
    Graph g;
    auto type = make_adder();
    auto a = g.add_node(type, "a", "", {});
    auto b = g.add_node(type, "b", "", {});
    auto link_id = *g.add_link({ a, "out" }, { b, "a" }, "float");
    CommandStack stack;

    stack.push(std::make_unique<DeleteLinkCommand>(link_id), g);
    EXPECT_EQ(g.find_link(link_id), nullptr);

    stack.undo(g);
    auto const* restored = g.find_link(link_id);
    ASSERT_NE(restored, nullptr);
    EXPECT_EQ(restored->data_type, "float");
}

TEST(SetAttributeValueCommand, ApplyRevertRoundTrip)
{
    Graph g;
    auto type = make_adder();
    auto id = g.add_node(type, "n", "", {});
    CommandStack stack;

    stack.push(std::make_unique<SetAttributeValueCommand>(id, "k", "5.0"), g);
    EXPECT_EQ(g.find_node(id)->find_attr("k")->value, "5.0");

    stack.undo(g);
    EXPECT_EQ(g.find_node(id)->find_attr("k")->value, "1.0");
}

TEST(SetAttributeStagesCommand, ApplyRevertRoundTrip)
{
    Graph g;
    auto type = make_adder();
    auto id = g.add_node(type, "n", "", {});
    CommandStack stack;

    std::vector<std::string> const new_stages{ "control", "feedback" };
    stack.push(std::make_unique<SetAttributeStagesCommand>(id, "out", new_stages), g);
    EXPECT_EQ(g.find_node(id)->find_attr("out")->stages, new_stages);

    stack.undo(g);
    EXPECT_TRUE(g.find_node(id)->find_attr("out")->stages.empty());
}

TEST(DeleteNodeCommand, NodeWithNoIncidentLinks)
{
    Graph g;
    auto type = make_adder();
    auto id = g.add_node(type, "alone", "", {});
    CommandStack stack;

    stack.push(std::make_unique<DeleteNodeCommand>(id), g);
    EXPECT_TRUE(g.nodes().empty());

    stack.undo(g);
    ASSERT_NE(g.find_node(id), nullptr);
    EXPECT_TRUE(g.links().empty());
}

TEST(MoveNodeCommand, MergesWithinGroup)
{
    Graph g;
    auto type = make_adder();
    auto id = g.add_node(type, "n", "", Point{ 0, 0 });
    CommandStack stack;

    stack.open_group();
    stack.push(std::make_unique<MoveNodeCommand>(id, Point{ 10, 10 }), g);
    stack.push(std::make_unique<MoveNodeCommand>(id, Point{ 20, 20 }), g);
    stack.push(std::make_unique<MoveNodeCommand>(id, Point{ 30, 30 }), g);
    stack.close_group();

    EXPECT_EQ(stack.undo_size(), 1u);
    Point const final_pos{ 30, 30 };
    EXPECT_EQ(g.find_node(id)->pos, final_pos);

    stack.undo(g);
    Point const original{ 0, 0 };
    EXPECT_EQ(g.find_node(id)->pos, original);

    stack.redo(g);
    EXPECT_EQ(g.find_node(id)->pos, final_pos);
}

TEST(MoveNodeCommand, DoesNotMergeAcrossDifferentNodes)
{
    Graph g;
    auto type = make_adder();
    auto a = g.add_node(type, "a", "", {});
    auto b = g.add_node(type, "b", "", {});
    CommandStack stack;

    stack.open_group();
    stack.push(std::make_unique<MoveNodeCommand>(a, Point{ 10, 10 }), g);
    stack.push(std::make_unique<MoveNodeCommand>(b, Point{ 20, 20 }), g);
    stack.push(std::make_unique<MoveNodeCommand>(a, Point{ 30, 30 }), g);
    stack.close_group();

    // The composite should hold all three: A merges only with the
    // back of the group, which alternates B between A's pushes.
    stack.undo(g);
    Point const a_orig{ 0, 0 };
    Point const b_orig{ 0, 0 };
    EXPECT_EQ(g.find_node(a)->pos, a_orig);
    EXPECT_EQ(g.find_node(b)->pos, b_orig);
}

TEST(MoveNodeCommand, DoubleApplyDoesNotStompOldPos)
{
    // Direct test of the optional guard: if apply is called twice
    // without an intervening revert, the second apply must not
    // overwrite the captured old_pos.
    Graph g;
    auto type = make_adder();
    auto id = g.add_node(type, "n", "", Point{ 0, 0 });

    auto cmd = std::make_unique<MoveNodeCommand>(id, Point{ 10, 10 });
    cmd->apply(g);
    cmd->apply(g);   // idempotent -- old_pos must still be (0, 0)
    cmd->revert(g);

    Point const original{ 0, 0 };
    EXPECT_EQ(g.find_node(id)->pos, original);
}

TEST(SetNodeNoteCommand, ApplyRevertRoundTrip)
{
    Graph g;
    auto type = make_adder();
    auto id   = g.add_node(type, "n", "", Point{});
    CommandStack stack;

    stack.push(std::make_unique<SetNodeNoteCommand>(id, "tuned for X joint"), g);
    EXPECT_EQ(g.find_node(id)->note, "tuned for X joint");

    stack.undo(g);
    EXPECT_TRUE(g.find_node(id)->note.empty());

    stack.redo(g);
    EXPECT_EQ(g.find_node(id)->note, "tuned for X joint");
}

TEST(SetNodeNoteCommand, EmptyNoteRoundTrip)
{
    Graph g;
    auto type = make_adder();
    auto id   = g.add_node(type, "n", "", Point{});
    CommandStack stack;
    g.set_node_note(id, "initial");

    stack.push(std::make_unique<SetNodeNoteCommand>(id, ""), g);
    EXPECT_TRUE(g.find_node(id)->note.empty());

    stack.undo(g);
    EXPECT_EQ(g.find_node(id)->note, "initial");
}

TEST(CommandStack, SetPinFlipSideRoundTripsThroughUndo)
{
    Graph g;
    auto type = make_adder();
    CommandStack stack;

    stack.push(std::make_unique<AddNodeCommand>(type, "n", "", Point{}), g);
    NodeId const id = g.nodes().front().id;
    EXPECT_FALSE(g.find_node(id)->find_attr("a")->flip_side);

    stack.push(std::make_unique<SetPinFlipSideCommand>(id, "a", true), g);
    EXPECT_TRUE(g.find_node(id)->find_attr("a")->flip_side);

    stack.undo(g);
    EXPECT_FALSE(g.find_node(id)->find_attr("a")->flip_side);

    stack.redo(g);
    EXPECT_TRUE(g.find_node(id)->find_attr("a")->flip_side);
}
