#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "piper/command_stack.h"
#include "piper/commands/modes.h"
#include "piper/commands/nodes.h"
#include "piper/graph.h"

#include "test_helpers.h"

using namespace piper;
using piper::fixtures::make_adder;

TEST(ProfileCommands, AddProfileRoundTrip)
{
    Graph g;
    Profile run;
    run.name = "run";
    CommandStack stack;

    stack.push(std::make_unique<AddProfileCommand>(run), g);
    ASSERT_EQ(g.profiles().size(), 2u);
    EXPECT_EQ(g.profiles().back().name, "run");

    stack.undo(g);
    ASSERT_EQ(g.profiles().size(), 1u);
    EXPECT_EQ(g.profiles().back().name, "default");

    stack.redo(g);
    ASSERT_EQ(g.profiles().size(), 2u);
    EXPECT_EQ(g.profiles().back().name, "run");
}

TEST(ProfileCommands, RemoveProfileRestoresFullEntry)
{
    Graph g;
    NodeType nt = make_adder();
    auto a = g.add_node(nt, "a", "", Point{});
    auto b = g.add_node(nt, "b", "", Point{});

    Profile mp;
    mp.name        = "fast";
    mp.per_node[a] = "enable";
    mp.per_node[b] = "disable";
    g.add_profile(mp);

    CommandStack stack;
    stack.push(std::make_unique<RemoveProfileCommand>("fast"), g);
    ASSERT_EQ(g.profiles().size(), 1u);

    stack.undo(g);
    ASSERT_EQ(g.profiles().size(), 2u);
    auto const& restored = g.profiles().back();
    EXPECT_EQ(restored.name, "fast");
    ASSERT_EQ(restored.per_node.size(), 2u);
    EXPECT_EQ(restored.per_node.at(a), "enable");
    EXPECT_EQ(restored.per_node.at(b), "disable");
}

TEST(ProfileCommands, RemoveDefaultProfileIsRefused)
{
    Graph g;
    CommandStack stack;
    stack.push(std::make_unique<RemoveProfileCommand>("default"), g);
    ASSERT_EQ(g.profiles().size(), 1u);
    EXPECT_EQ(g.default_profile_name(), "default");

    stack.undo(g);
    ASSERT_EQ(g.profiles().size(), 1u);
}

TEST(ProfileCommands, SetDefaultProfileRestoresPrevious)
{
    Graph g;
    Profile run;
    run.name = "run";
    g.add_profile(run);

    CommandStack stack;
    stack.push(std::make_unique<SetDefaultProfileCommand>("run"), g);
    EXPECT_EQ(g.default_profile_name(), "run");

    stack.push(std::make_unique<SetDefaultProfileCommand>("nope"), g);
    EXPECT_EQ(g.default_profile_name(), "run");

    stack.undo(g);
    EXPECT_EQ(g.default_profile_name(), "run");
    stack.undo(g);
    EXPECT_EQ(g.default_profile_name(), "default");
}

TEST(ProfileCommands, SetNodeModeRestoresPrevious)
{
    Graph g;
    NodeType nt = make_adder();
    auto a = g.add_node(nt, "a", "", Point{});

    Profile mp;
    mp.name        = "p";
    mp.per_node[a] = "enable";
    g.add_profile(mp);

    CommandStack stack;
    stack.push(std::make_unique<SetNodeModeCommand>("p", a, "disable"), g);
    EXPECT_EQ(g.profiles().back().per_node.at(a), "disable");

    stack.undo(g);
    EXPECT_EQ(g.profiles().back().per_node.at(a), "enable");

    stack.redo(g);
    EXPECT_EQ(g.profiles().back().per_node.at(a), "disable");
}

TEST(ProfileCommands, SetNodeModeEmptyErases)
{
    Graph g;
    NodeType nt = make_adder();
    auto a = g.add_node(nt, "a", "", Point{});

    Profile mp;
    mp.name        = "p";
    mp.per_node[a] = "neutral";
    g.add_profile(mp);

    CommandStack stack;
    stack.push(std::make_unique<SetNodeModeCommand>("p", a, ""), g);
    EXPECT_EQ(g.profiles().back().per_node.count(a), 0u);

    stack.undo(g);
    EXPECT_EQ(g.profiles().back().per_node.at(a), "neutral");
}

TEST(ProfileCommands, AddNodeSetsFirstModeInEveryProfile)
{
    Graph g;
    for (char const* name : { "run", "safe" })
    {
        Profile mp;
        mp.name = name;
        g.add_profile(mp);
    }
    NodeType nt = make_adder();
    nt.modes    = { "tight", "loose" };

    CommandStack stack;
    auto cmd = std::make_unique<AddNodeCommand>(nt, "pid", "", Point{});
    AddNodeCommand* raw = cmd.get();
    stack.push(std::move(cmd), g);
    NodeId const id = raw->node_id();

    EXPECT_EQ(g.profiles()[0].per_node.at(id), "tight");
    EXPECT_EQ(g.profiles()[1].per_node.at(id), "tight");

    stack.push(std::make_unique<SetNodeModeCommand>("safe", id, "disable"), g);
    stack.undo(g);
    stack.undo(g);
    EXPECT_EQ(g.profiles()[0].per_node.count(id), 0u);
    EXPECT_EQ(g.profiles()[1].per_node.count(id), 0u);

    stack.redo(g);
    EXPECT_EQ(g.profiles()[1].per_node.at(id), "tight");
}

TEST(ProfileCommands, DeleteNodeRemovesAndRestoresModes)
{
    Graph g;
    auto const id = g.add_node(make_adder(), "a", "", Point{});
    Profile mp;
    mp.name         = "run";
    mp.per_node[id] = "disable";
    g.add_profile(mp);

    CommandStack stack;
    stack.push(std::make_unique<DeleteNodeCommand>(id), g);
    EXPECT_TRUE(g.profiles()[0].per_node.empty());
    EXPECT_TRUE(g.profiles()[1].per_node.empty());

    stack.undo(g);
    EXPECT_EQ(g.profiles()[0].per_node.at(id), "enable");
    EXPECT_EQ(g.profiles()[1].per_node.at(id), "disable");
}

TEST(ModeCommands, SetNodeModesRestoresTheList)
{
    using Modes = std::vector<std::string>;
    Graph g;
    auto const id = g.add_node(make_adder(), "a", "", Point{});
    CommandStack stack;

    stack.push(std::make_unique<SetNodeModesCommand>(id, Modes{ "tight", "loose" }), g);
    EXPECT_EQ(g.find_node(id)->modes, (Modes{ "tight", "loose" }));

    stack.undo(g);
    EXPECT_EQ(g.find_node(id)->modes, Modes{ "enable" });

    stack.redo(g);
    EXPECT_EQ(g.find_node(id)->modes, (Modes{ "tight", "loose" }));
}

TEST(ModeCommands, RemoveNodeModeRestoresPositionAndOverloads)
{
    Graph g;
    NodeType nt = make_adder();
    auto const id = g.add_node(nt, "a", "", Point{});
    g.add_node_mode(id, "tight", std::size_t(-1));
    g.add_node_mode(id, "loose", std::size_t(-1));
    g.set_mode_overload(id, "k", "tight", "5");

    CommandStack stack;
    stack.push(std::make_unique<RemoveNodeModeCommand>(id, "tight"), g);
    EXPECT_EQ(g.find_node(id)->modes, (std::vector<std::string>{ "enable", "loose" }));
    EXPECT_TRUE(g.find_node(id)->find_attr("k")->mode_overloads.empty());

    stack.undo(g);
    EXPECT_EQ(g.find_node(id)->modes, (std::vector<std::string>{ "enable", "tight", "loose" }));
    EXPECT_EQ(g.find_node(id)->find_attr("k")->mode_overloads.at("tight"), "5");
}

TEST(ModeCommands, RenameAndAddNodeModeUndo)
{
    Graph g;
    auto const id = g.add_node(make_adder(), "a", "", Point{});
    Profile p;
    p.name         = "run";
    p.per_node[id] = "enable";
    g.add_profile(p);

    CommandStack stack;
    stack.push(std::make_unique<RenameNodeModeCommand>(id, "enable", "tight"), g);
    stack.push(std::make_unique<AddNodeModeCommand>(id, "loose"), g);
    EXPECT_EQ(g.find_node(id)->modes, (std::vector<std::string>{ "tight", "loose" }));
    EXPECT_EQ(g.profiles().back().per_node.at(id), "tight");

    stack.undo(g);
    stack.undo(g);
    EXPECT_EQ(g.find_node(id)->modes, (std::vector<std::string>{ "enable" }));
    EXPECT_EQ(g.profiles().back().per_node.at(id), "enable");
}

TEST(ModeCommands, SetModeOverloadRestoresPreviousOrNone)
{
    Graph g;
    auto const id = g.add_node(make_adder(), "a", "", Point{});

    CommandStack stack;
    stack.push(std::make_unique<SetModeOverloadCommand>(id, "k", "enable", std::string{ "2" }), g);
    stack.push(std::make_unique<SetModeOverloadCommand>(id, "k", "enable", std::string{ "3" }), g);
    stack.push(std::make_unique<SetModeOverloadCommand>(id, "k", "enable", std::nullopt), g);
    EXPECT_TRUE(g.find_node(id)->find_attr("k")->mode_overloads.empty());

    stack.undo(g);
    EXPECT_EQ(g.find_node(id)->find_attr("k")->mode_overloads.at("enable"), "3");
    stack.undo(g);
    EXPECT_EQ(g.find_node(id)->find_attr("k")->mode_overloads.at("enable"), "2");
    stack.undo(g);
    EXPECT_TRUE(g.find_node(id)->find_attr("k")->mode_overloads.empty());
}

TEST(ModeCommands, UndoRenameKeepsEntriesThatAlreadyUsedTheNewName)
{
    Graph g;
    auto const id = g.add_node(make_adder(), "a", "", Point{});
    g.add_node_mode(id, "tight", std::size_t(-1));
    Profile p;
    p.name         = "run";
    p.per_node[id] = "tight";
    g.add_profile(p);

    CommandStack stack;
    stack.push(std::make_unique<RemoveNodeModeCommand>(id, "tight"), g);
    stack.push(std::make_unique<RenameNodeModeCommand>(id, "enable", "tight"), g);
    stack.undo(g);
    stack.undo(g);

    EXPECT_EQ(g.find_node(id)->modes, (std::vector<std::string>{ "enable", "tight" }));
    EXPECT_EQ(g.profiles().back().per_node.at(id), "tight");
}

TEST(ProfileCommands, UndoOfARefusedAddKeepsTheProfile)
{
    Graph g;
    Profile run;
    run.name = "run";
    g.add_profile(run);
    CommandStack stack;
    stack.push(std::make_unique<AddProfileCommand>(run), g);
    stack.undo(g);
    EXPECT_EQ(g.profiles().size(), 2u);
}

TEST(ModeCommands, UndoKeepsTheValuesStoredUnderTheNameOfAMode)
{
    Graph g;
    NodeId const id = g.add_node(make_adder(), "a", "", Point{});
    auto const overloads = [&] { return g.find_node(id)->find_attr("k")->mode_overloads; };
    g.set_mode_overload(id, "k", "tight", "2");
    auto const before = overloads();

    CommandStack stack;
    stack.push(std::make_unique<AddNodeModeCommand>(id, "tight"), g);
    stack.undo(g);
    EXPECT_EQ(overloads(), before);

    // With and without a value for the mode renamed.
    stack.push(std::make_unique<RenameNodeModeCommand>(id, "enable", "tight"), g);
    stack.undo(g);
    EXPECT_EQ(overloads(), before);

    g.set_mode_overload(id, "k", "enable", "1");
    auto const both = overloads();
    stack.push(std::make_unique<RenameNodeModeCommand>(id, "enable", "tight"), g);
    EXPECT_EQ(overloads().at("tight"), "1");
    stack.undo(g);
    EXPECT_EQ(overloads(), both);
    stack.redo(g);
    stack.undo(g);
    EXPECT_EQ(overloads(), both);
}
