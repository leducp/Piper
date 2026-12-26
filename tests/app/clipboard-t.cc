#include "window_test.h"

#include <memory>
#include <string>

#include "piper/commands.h"

using namespace piper;
using namespace piper::studio;

namespace piper::studio
{
    struct ClipboardTest : MainWindowTest
    {
        NodeId add_external(char const* type, std::string const& external_name)
        {
            NodeId const id = add_node(type, "one", Point{ 0.0f, 0.0f });
            doc().edit(std::make_unique<SetAttributeValueCommand>(id, "value", external_name));
            return id;
        }

        void copy_and_paste(NodeId id, ImGuiKey copy = ImGuiKey_C)
        {
            select({ id });
            move(on_empty_canvas());
            key(ImGuiMod_Ctrl | copy);
            key(ImGuiMod_Ctrl | ImGuiKey_V);
        }

        std::string external_name(Node const& node) { return node.find_attr("value")->value; }
    };
}

TEST_F(ClipboardTest, CutAndPasteKeepTheNoteAndTheExternalName)
{
    for (char const* type : { "external_input<float>", "external_output<float>" })
    {
        NodeId const id = add_external(type, "speed");
        doc().edit(std::make_unique<SetNodeNoteCommand>(id, "a note"));
        copy_and_paste(id, ImGuiKey_X);
        ASSERT_NE(doc().graph.nodes().back().id, id);
        EXPECT_EQ(doc().graph.nodes().back().note, "a note");
        EXPECT_EQ(external_name(doc().graph.nodes().back()), "speed") << type;
    }
    // One of each direction: the name is free for both.
    EXPECT_EQ(doc().graph.nodes().size(), 2u);
}

TEST_F(ClipboardTest, AnExternalNameInUseIsLeftEmptyAndLogged)
{
    NodeId const id = add_external("external_output<float>", "speed");
    copy_and_paste(id);
    ASSERT_EQ(doc().graph.nodes().size(), 2u);
    EXPECT_EQ(external_name(doc().graph.nodes()[0]), "speed");
    EXPECT_EQ(external_name(doc().graph.nodes()[1]), "");
    EXPECT_TRUE(logged("'speed' is already used"));

    key(ImGuiMod_Ctrl | ImGuiKey_T);
    ASSERT_TRUE(doc().graph.nodes().empty());
    move(on_empty_canvas());
    key(ImGuiMod_Ctrl | ImGuiKey_V);
    ASSERT_EQ(doc().graph.nodes().size(), 1u);
    EXPECT_EQ(external_name(doc().graph.nodes()[0]), "speed");
}

TEST_F(ClipboardTest, PastingAnUnknownTypeIsLogged)
{
    Node foreign;
    foreign.id   = 1;
    foreign.type = "from_another_pack";
    foreign.name = "foreign";
    ASSERT_FALSE(doc().graph.insert_node(foreign));
    doc().edited();
    copy_and_paste(foreign.id);
    EXPECT_EQ(doc().graph.nodes().size(), 1u);
    EXPECT_TRUE(logged("from_another_pack"));
}
