#include "piper/diagnostic.h"

namespace piper
{
    Diagnostic::Severity Diagnostic::severity() const
    {
        switch (kind)
        {
            case Kind::AttributeMissing:
            case Kind::AttributeDrift:
            case Kind::OrphanProfileReference:
            case Kind::NodeWithoutStage:
            case Kind::DisconnectedNode:
            case Kind::UnnamedExternal:
            case Kind::TimestepMismatch:
            {
                return Severity::Warning;
            }
            case Kind::AttributeAdded:
            case Kind::LabelClusterRepaired:
            case Kind::DefaultProfileRepaired:
            case Kind::MissingStep:
            {
                return Severity::Info;
            }
            case Kind::SchemaError:
            case Kind::DuplicateNodeId:
            case Kind::DuplicateLinkId:
            case Kind::DuplicateStageName:
            case Kind::DuplicateProfileName:
            case Kind::DuplicateTypeName:
            case Kind::UnknownNodeType:
            case Kind::LinkOrphanedNode:
            case Kind::LinkOrphanedAttribute:
            case Kind::LinkTypeMismatch:
            case Kind::InputLinkedTwice:
            case Kind::UnknownMode:
            case Kind::MissingMode:
            case Kind::UnknownStageReference:
            case Kind::DuplicateExternalName:
            case Kind::UnwiredInput:
            case Kind::BuildFailed:
            {
                return Severity::Error;
            }
        }
        return Severity::Error;
    }
}
