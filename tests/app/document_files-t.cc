#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "app_folder.h"
#include "piper/app/autosave.h"
#include "piper/app/document.h"
#include "piper/builtin_nodes.h"
#include "piper/file.h"
#include "piper/registry.h"
#include "piper/serialize_v2.h"
#include "piper/theme.h"

using namespace piper;
using namespace piper::studio;
namespace fs = std::filesystem;

namespace piper_document_files_test
{
    // The tabs of the studio, without its window.
    struct DocumentFiles : ::testing::Test
    {
        AppFolder    folder;
        Theme        theme;
        NodeRegistry registry;
        Documents    documents;

        void SetUp() override
        {
            ImGui::CreateContext();
            register_builtin_nodes(registry);
        }
        void TearDown() override
        {
            documents.clear();
            ImGui::DestroyContext();
        }

        // In a file of its own, or at `index` of `file`.
        Document& add_tab(std::string const& name, std::shared_ptr<PipelineFile> file = nullptr, std::size_t index = 0)
        {
            Document& doc = *documents.emplace_back(std::make_unique<Document>(theme, registry));
            if (file != nullptr)
            {
                doc.file       = file;
                doc.file_index = index;
                file->pipelines.resize(std::max(file->pipelines.size(), index + 1));
            }
            doc.pipeline_name = name;
            rename_node(doc, name + " node");
            return doc;
        }

        void rename_node(Document& doc, std::string const& name)
        {
            for (Node const& node : std::vector<Node>(doc.graph.nodes()))
            {
                doc.graph.remove_node(node.id);
            }
            doc.graph.add_node(*registry.find("low_pass<float>"), name, "", Point{});
            doc.dirty = true;
        }

        std::size_t autosaves()
        {
            std::size_t count = 0;
            for (auto const& entry : fs::directory_iterator(autosave_dir()))
            {
                if (entry.path().extension() == ".piper")
                {
                    ++count;
                }
            }
            return count;
        }

        std::vector<std::string> node_names(std::string const& path)
        {
            return names_in(path, registry);
        }
    };

    using Names = std::vector<std::string>;

    TEST_F(DocumentFiles, SaveAsMovesTheWholeFile)
    {
        std::string const from = folder.path("from.piper");
        std::string const to   = folder.path("to.piper");
        Document& a = add_tab("A");
        Document& c = add_tab("C", a.file, 2);
        add_tab("B", a.file, 1);
        ASSERT_FALSE(save_document(documents, a, from));
        documents.pop_back();
        EXPECT_EQ(node_names(from), (Names{ "A: A node", "B: B node", "C: C node" }));

        rename_node(a, "edited");
        rename_node(c, "edited too");
        ASSERT_FALSE(save_document(documents, c, to));
        EXPECT_EQ(node_names(to), (Names{ "A: edited", "B: B node", "C: edited too" }));
        EXPECT_EQ(node_names(from), (Names{ "A: A node", "B: B node", "C: C node" }));
        EXPECT_EQ(a.file->path, to);
        EXPECT_FALSE(a.dirty);
        EXPECT_FALSE(c.dirty);
    }

    TEST_F(DocumentFiles, SaveAsOntoAnotherOpenFileIsRefused)
    {
        std::string const path = folder.path("a.piper");
        Document& a = add_tab("A");
        Document& b = add_tab("B");
        ASSERT_FALSE(save_document(documents, a, path));
        std::string const same = (fs::path(path).parent_path() / "." / "a.piper").string();
        EXPECT_EQ(save_document(documents, b, same), std::errc::device_or_resource_busy);
        EXPECT_EQ(node_names(path), Names{ "A: A node" });
        EXPECT_TRUE(b.dirty);
        EXPECT_TRUE(b.file->path.empty());
    }

    TEST_F(DocumentFiles, FullDiskIsReportedAndLeavesTheFile)
    {
        if (not fs::exists("/dev/full"))
        {
            GTEST_SKIP() << "no /dev/full";
        }
        std::string const path = folder.path("a.piper");
        Document& a = add_tab("A");
        ASSERT_FALSE(save_document(documents, a, path));
        ASSERT_FALSE(autosave_write(a));
        rename_node(a, "edited");
        fs::create_symlink("/dev/full", path + ".tmp");
        // Otherwise the file is now /dev/full, which never ends.
        ASSERT_TRUE(save_document(documents, a, path));
        EXPECT_TRUE(a.dirty);
        EXPECT_TRUE(fs::exists(a.autosave_path));
        EXPECT_EQ(node_names(path), Names{ "A: A node" });
    }

    TEST_F(DocumentFiles, SavingRemovesTheAutosavesOfEveryTab)
    {
        Document& a = add_tab("A");
        Document& b = add_tab("B", a.file, 1);
        ASSERT_FALSE(autosave_write(a));
        ASSERT_FALSE(autosave_write(b));
        EXPECT_EQ(autosaves(), 2u);
        ASSERT_FALSE(save_document(documents, a, folder.path("a.piper")));
        EXPECT_TRUE(fs::is_empty(autosave_dir()));
    }

    TEST_F(DocumentFiles, AutosavesNeverShareAFile)
    {
        // Same session id, as in two editors or two sessions.
        Document& a = add_tab("A");
        Document& b = add_tab("B");
        a.session_id = 1;
        b.session_id = 1;
        ASSERT_FALSE(autosave_write(a));
        std::string const pending = a.autosave_path;
        ASSERT_FALSE(autosave_write(b));
        EXPECT_EQ(node_names(pending), Names{ "A: A node" });
        EXPECT_EQ(autosaves(), 2u);

        ASSERT_FALSE(autosave_write(a));
        EXPECT_EQ(a.autosave_path, pending);
    }
}
