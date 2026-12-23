#include <gtest/gtest.h>

#include "piper/errors.h"

using namespace piper;

TEST(GraphErrors, CompareEqualToTheStandardConditions)
{
    for (GraphError e : { GraphError::UnknownNode, GraphError::UnknownAttribute, GraphError::UnknownMode,
                          GraphError::UnknownProfile, GraphError::UnknownLink, GraphError::UnknownStage,
                          GraphError::UnknownAnnotation, GraphError::UnknownLabel })
    {
        EXPECT_EQ(make_error_code(e), std::errc::no_such_file_or_directory);
    }
    for (GraphError e : { GraphError::InvalidModeName, GraphError::InvalidModeList, GraphError::InvalidId })
    {
        EXPECT_EQ(make_error_code(e), std::errc::invalid_argument);
    }
    for (GraphError e : { GraphError::DuplicateMode, GraphError::DuplicateId, GraphError::DuplicateStage,
                          GraphError::DuplicateProfile, GraphError::DuplicateType })
    {
        EXPECT_EQ(make_error_code(e), std::errc::file_exists);
    }
    EXPECT_EQ(make_error_code(GraphError::LastMode),        std::errc::operation_not_permitted);
    EXPECT_EQ(make_error_code(GraphError::DefaultProfile),  std::errc::operation_not_permitted);
    EXPECT_NE(make_error_code(GraphError::UnknownNode),     std::errc::invalid_argument);
}

TEST(GraphErrors, KeepTheirOwnMessage)
{
    result<int> const missing = std::unexpected(make_error_code(GraphError::UnknownNode));
    EXPECT_EQ(missing.error(), GraphError::UnknownNode);
    EXPECT_EQ(missing.error().message(), "unknown node");
    EXPECT_EQ(result<int>{ not_found() }.error(), std::errc::no_such_file_or_directory);
}
