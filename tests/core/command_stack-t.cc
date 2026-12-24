#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "piper/command_stack.h"
#include "piper/commands.h"
#include "piper/graph.h"

#include "test_helpers.h"

using namespace piper;
using piper::fixtures::make_adder;

TEST(CommandStack, EmptyOnConstruction)
{
    CommandStack stack;
    EXPECT_FALSE(stack.can_undo());
    EXPECT_FALSE(stack.can_redo());
    EXPECT_EQ(stack.undo_size(), 0u);
    EXPECT_EQ(stack.redo_size(), 0u);
}

TEST(CommandStack, PushAppliesAndAddsToUndo)
{
    Graph g;
    auto type = make_adder();
    CommandStack stack;

    stack.push(std::make_unique<AddNodeCommand>(type, "n", "", Point{}), g);
    EXPECT_EQ(g.nodes().size(), 1u);
    EXPECT_TRUE(stack.can_undo());
    EXPECT_FALSE(stack.can_redo());
}

TEST(CommandStack, UndoReverts)
{
    Graph g;
    auto type = make_adder();
    CommandStack stack;

    stack.push(std::make_unique<AddNodeCommand>(type, "n", "", Point{}), g);
    stack.undo(g);
    EXPECT_TRUE(g.nodes().empty());
    EXPECT_FALSE(stack.can_undo());
    EXPECT_TRUE(stack.can_redo());
}

TEST(CommandStack, RedoReapplies)
{
    Graph g;
    auto type = make_adder();
    CommandStack stack;

    stack.push(std::make_unique<AddNodeCommand>(type, "n", "", Point{}), g);
    stack.undo(g);
    stack.redo(g);
    EXPECT_EQ(g.nodes().size(), 1u);
    EXPECT_TRUE(stack.can_undo());
    EXPECT_FALSE(stack.can_redo());
}

TEST(CommandStack, NewPushClearsRedoStack)
{
    Graph g;
    auto type = make_adder();
    CommandStack stack;

    stack.push(std::make_unique<AddNodeCommand>(type, "a", "", Point{}), g);
    stack.push(std::make_unique<AddNodeCommand>(type, "b", "", Point{}), g);
    stack.undo(g);
    ASSERT_TRUE(stack.can_redo());

    stack.push(std::make_unique<AddNodeCommand>(type, "c", "", Point{}), g);
    EXPECT_FALSE(stack.can_redo());
}

TEST(CommandStack, UndoOnEmptyIsNoop)
{
    Graph g;
    CommandStack stack;
    stack.undo(g);
    EXPECT_TRUE(g.nodes().empty());
}

TEST(CommandStack, RedoOnEmptyIsNoop)
{
    Graph g;
    CommandStack stack;
    stack.redo(g);
    EXPECT_TRUE(g.nodes().empty());
}

TEST(CommandStack, ExecutionRevisionIgnoresLayoutEdits)
{
    Graph g;
    CommandStack stack;
    auto add = std::make_unique<AddNodeCommand>(make_adder(), "n", "", Point{});
    AddNodeCommand const* added = add.get();
    stack.push(std::move(add), g);
    NodeId const id = added->node_id();

    std::size_t const built = stack.execution_revision();
    std::size_t const seen  = stack.revision();
    {
        ScopedGroup group{ stack };
        stack.push(std::make_unique<MoveNodeCommand>(id, Point{ 5.0f, 5.0f }), g);
        stack.push(std::make_unique<RenameNodeCommand>(id, "m"), g);
    }
    stack.undo(g);
    stack.redo(g);
    EXPECT_EQ(stack.execution_revision(), built);
    EXPECT_GT(stack.revision(), seen);

    stack.push(std::make_unique<SetAttributeValueCommand>(id, "k", "2.0"), g);
    std::size_t const tuned = stack.execution_revision();
    EXPECT_GT(tuned, built);
    stack.undo(g);
    EXPECT_GT(stack.execution_revision(), tuned);
}

TEST(CommandStack, ClearChangesTheRevisions)
{
    CommandStack stack;
    std::size_t const seen  = stack.revision();
    std::size_t const built = stack.execution_revision();
    stack.clear();
    EXPECT_NE(stack.revision(), seen);
    EXPECT_NE(stack.execution_revision(), built);
}

TEST(CommandStack, ClearEmptiesBothStacks)
{
    Graph g;
    auto type = make_adder();
    CommandStack stack;

    stack.push(std::make_unique<AddNodeCommand>(type, "a", "", Point{}), g);
    stack.push(std::make_unique<AddNodeCommand>(type, "b", "", Point{}), g);
    stack.undo(g);

    stack.clear();
    EXPECT_FALSE(stack.can_undo());
    EXPECT_FALSE(stack.can_redo());
}

TEST(CommandStack, EmptyGroupIsNotPushed)
{
    Graph g;
    CommandStack stack;

    stack.open_group();
    stack.close_group();
    EXPECT_EQ(stack.undo_size(), 0u);
}

TEST(CommandStack, NestedGroupRequiresMatchingClosesToCommit)
{
    // Symmetric open/close -- only the outermost close commits.
    Graph g;
    auto type = make_adder();
    auto id = g.add_node(type, "n", "", {});
    CommandStack stack;

    stack.open_group();
    stack.open_group();
    stack.push(std::make_unique<MoveNodeCommand>(id, Point{ 10, 10 }), g);
    stack.close_group();
    EXPECT_EQ(stack.undo_size(), 0u);   // inner close: still inside outer group
    EXPECT_TRUE(stack.group_open());

    stack.push(std::make_unique<MoveNodeCommand>(id, Point{ 20, 20 }), g);
    stack.close_group();
    EXPECT_EQ(stack.undo_size(), 1u);   // outer close: commits
    EXPECT_FALSE(stack.group_open());
}

TEST(CommandStack, ExtraCloseGroupIsNoop)
{
    CommandStack stack;
    stack.close_group();   // no-op when not in a group
    EXPECT_FALSE(stack.group_open());
    EXPECT_EQ(stack.undo_size(), 0u);
}

TEST(CommandStack, CompositeRevertRunsInReverseOrder)
{
    // Add two nodes + a link in a group. Reverting the composite
    // must remove the link first, then the nodes.
    Graph g;
    auto type = make_adder();
    CommandStack stack;

    stack.open_group();
    auto a_cmd = std::make_unique<AddNodeCommand>(type, "a", "", Point{});
    auto* a_ptr = a_cmd.get();
    stack.push(std::move(a_cmd), g);
    NodeId const a = a_ptr->node_id();

    auto b_cmd = std::make_unique<AddNodeCommand>(type, "b", "", Point{});
    auto* b_ptr = b_cmd.get();
    stack.push(std::move(b_cmd), g);
    NodeId const b = b_ptr->node_id();

    stack.push(std::make_unique<CreateLinkCommand>(PinRef{ a, "out" }, PinRef{ b, "a" }, "float"), g);
    stack.close_group();
    ASSERT_EQ(g.nodes().size(), 2u);
    ASSERT_EQ(g.links().size(), 1u);

    // Reverse-order revert: link first, then nodes -- succeeds without
    // referencing already-deleted nodes.
    stack.undo(g);
    EXPECT_TRUE(g.nodes().empty());
    EXPECT_TRUE(g.links().empty());

    stack.redo(g);
    EXPECT_EQ(g.nodes().size(), 2u);
    EXPECT_EQ(g.links().size(), 1u);
}

TEST(CommandStack, ClearMidGroupDiscardsPending)
{
    Graph g;
    auto type = make_adder();
    auto id = g.add_node(type, "n", "", {});
    CommandStack stack;

    stack.open_group();
    stack.push(std::make_unique<MoveNodeCommand>(id, Point{ 50, 50 }), g);
    EXPECT_TRUE(stack.group_open());

    stack.clear();
    EXPECT_FALSE(stack.group_open());
    EXPECT_EQ(stack.undo_size(), 0u);
}

TEST(CommandStack, GroupMergesIntoItsLastCommand)
{
    struct Edit final : Command
    {
        Edit(int& count) : reverts{ count } {}
        void apply(Graph&) override {}
        void revert(Graph&) override { ++reverts; }
        bool try_merge(Command const&) override { return true; }

        int& reverts;
    };
    Graph g;
    CommandStack stack;
    int reverts = 0;
    {
        ScopedGroup group{ stack };
        for (int i = 0; i < 3; ++i)
        {
            stack.push(std::make_unique<Edit>(reverts), g);
        }
    }
    stack.undo(g);
    EXPECT_EQ(reverts, 1);
}

TEST(CommandStack, OnlyEditsOfTheSameFieldMerge)
{
    using Stages = std::vector<std::string>;
    EXPECT_TRUE(MoveNodeCommand(1, Point{}).try_merge(MoveNodeCommand(1, Point{ 1, 1 })));
    EXPECT_TRUE(SetAttributeValueCommand(1, "k", "1").try_merge(SetAttributeValueCommand(1, "k", "12")));
    EXPECT_TRUE(SetAttributeStagesCommand(1, "out", Stages{ "a" }).try_merge(SetAttributeStagesCommand(1, "out", Stages{})));
    EXPECT_TRUE(SetAnnotationPosCommand(1, Point{}).try_merge(SetAnnotationPosCommand(1, Point{ 1, 1 })));
    EXPECT_TRUE(SetAnnotationSizeCommand(1, Point{}).try_merge(SetAnnotationSizeCommand(1, Point{ 1, 1 })));
    EXPECT_TRUE(SetAnnotationColorCommand(1, rgba{}).try_merge(SetAnnotationColorCommand(1, rgba{ 1 })));

    EXPECT_FALSE(MoveNodeCommand(1, Point{}).try_merge(MoveNodeCommand(2, Point{})));
    EXPECT_FALSE(SetAttributeValueCommand(1, "k", "1").try_merge(SetAttributeValueCommand(1, "a", "1")));
    EXPECT_FALSE(SetAnnotationPosCommand(1, Point{}).try_merge(SetAnnotationSizeCommand(1, Point{})));
    EXPECT_FALSE(RenameNodeCommand(1, "x").try_merge(RenameNodeCommand(1, "xy")));
}

TEST(CommandStack, AGroupThatChangesNothingKeepsRedo)
{
    Graph g;
    NodeId const id = g.add_node(make_adder(), "n", "", Point{});
    CommandStack stack;
    stack.push(std::make_unique<RenameNodeCommand>(id, "undone"), g);
    stack.undo(g);
    {
        ScopedGroup group{ stack };
        for (char const* text : { "t", "ty", "" })
        {
            stack.push(std::make_unique<SetNodeNoteCommand>(id, text), g);
        }
    }
    EXPECT_EQ(stack.undo_size(), 0u);
    EXPECT_TRUE(stack.can_redo());
}

TEST(CommandStack, GroupClearsRedoStack)
{
    Graph g;
    auto type = make_adder();
    CommandStack stack;

    stack.push(std::make_unique<AddNodeCommand>(type, "a", "", Point{}), g);
    stack.undo(g);
    ASSERT_TRUE(stack.can_redo());
    {
        ScopedGroup group{ stack };
        stack.push(std::make_unique<AddNodeCommand>(type, "b", "", Point{}), g);
    }
    EXPECT_FALSE(stack.can_redo());
}

TEST(CommandStack, TwoAttributesEditedInAGroupAreBothRestored)
{
    Graph g;
    auto id = g.add_node(make_adder(), "n", "", {});
    CommandStack stack;
    {
        ScopedGroup group{ stack };
        stack.push(std::make_unique<SetAttributeValueCommand>(id, "k", "2"), g);
        stack.push(std::make_unique<SetAttributeValueCommand>(id, "a", "3"), g);
    }
    EXPECT_EQ(g.find_node(id)->find_attr("k")->value, "2");
    EXPECT_EQ(g.find_node(id)->find_attr("a")->value, "3");

    stack.undo(g);
    EXPECT_EQ(g.find_node(id)->find_attr("k")->value, "1.0");
    EXPECT_EQ(g.find_node(id)->find_attr("a")->value, "");
}

TEST(ScopedGroup, OpensAndClosesAutomatically)
{
    Graph g;
    auto type = make_adder();
    auto id = g.add_node(type, "n", "", Point{ 0, 0 });
    CommandStack stack;

    {
        ScopedGroup grp(stack);
        stack.push(std::make_unique<MoveNodeCommand>(id, Point{ 10, 10 }), g);
        stack.push(std::make_unique<MoveNodeCommand>(id, Point{ 20, 20 }), g);
    }   // ScopedGroup destructs, closes group

    EXPECT_FALSE(stack.group_open());
    EXPECT_EQ(stack.undo_size(), 1u);
}

TEST(CommandStack, MaxUndoCapEvictsOldestEntries)
{
    Graph g;
    auto type = make_adder();
    auto id = g.add_node(type, "n", "", {});
    CommandStack stack;

    stack.set_max_undo(3);

    stack.push(std::make_unique<MoveNodeCommand>(id, Point{ 1, 1 }), g);
    stack.push(std::make_unique<MoveNodeCommand>(id, Point{ 2, 2 }), g);
    stack.push(std::make_unique<MoveNodeCommand>(id, Point{ 3, 3 }), g);
    stack.push(std::make_unique<MoveNodeCommand>(id, Point{ 4, 4 }), g);
    stack.push(std::make_unique<MoveNodeCommand>(id, Point{ 5, 5 }), g);

    EXPECT_EQ(stack.undo_size(), 3u);

    // Undo as far as possible -- only the last three entries are reachable.
    stack.undo(g);
    stack.undo(g);
    stack.undo(g);
    Point const after_three_undos{ 2, 2 };
    EXPECT_EQ(g.find_node(id)->pos, after_three_undos);
    EXPECT_FALSE(stack.can_undo());
}

TEST(CommandStack, MaxUndoZeroIsUnbounded)
{
    Graph g;
    auto type = make_adder();
    auto id = g.add_node(type, "n", "", {});
    CommandStack stack;

    stack.set_max_undo(0);
    for (int i = 0; i < 50; ++i)
    {
        stack.push(std::make_unique<MoveNodeCommand>(id, Point{ float(i), 0 }), g);
    }
    EXPECT_EQ(stack.undo_size(), 50u);
}

TEST(CommandStack, MixedSequenceUndoRedo)
{
    Graph g;
    auto type = make_adder();
    CommandStack stack;

    auto add1 = std::make_unique<AddNodeCommand>(type, "a", "", Point{ 0, 0 });
    AddNodeCommand* add1_ptr = add1.get();
    stack.push(std::move(add1), g);
    NodeId const a = add1_ptr->node_id();

    auto add2 = std::make_unique<AddNodeCommand>(type, "b", "", Point{ 0, 0 });
    AddNodeCommand* add2_ptr = add2.get();
    stack.push(std::move(add2), g);
    NodeId const b = add2_ptr->node_id();

    stack.push(std::make_unique<CreateLinkCommand>(PinRef{ a, "out" }, PinRef{ b, "a" }, "float"), g);
    stack.push(std::make_unique<RenameNodeCommand>(a, "alpha"), g);

    EXPECT_EQ(g.nodes().size(), 2u);
    EXPECT_EQ(g.links().size(), 1u);
    EXPECT_EQ(g.find_node(a)->name, "alpha");

    // Walk backwards through history.
    stack.undo(g);
    EXPECT_EQ(g.find_node(a)->name, "a");
    stack.undo(g);
    EXPECT_EQ(g.links().size(), 0u);
    stack.undo(g);
    EXPECT_EQ(g.nodes().size(), 1u);
    stack.undo(g);
    EXPECT_EQ(g.nodes().size(), 0u);

    // And forward again.
    stack.redo(g);
    stack.redo(g);
    stack.redo(g);
    stack.redo(g);
    EXPECT_EQ(g.nodes().size(), 2u);
    EXPECT_EQ(g.links().size(), 1u);
    EXPECT_EQ(g.find_node(a)->name, "alpha");
}
