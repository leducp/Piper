#ifndef PIPER_DIAGNOSTIC_H
#define PIPER_DIAGNOSTIC_H

#include <string>

#include "piper/link.h"
#include "piper/node.h"

namespace piper
{
    struct Diagnostic
    {
        enum class Kind
        {
            SchemaError,                // malformed entry or field; it was skipped
            DuplicateNodeId,
            DuplicateLinkId,
            DuplicateStageName,
            DuplicateProfileName,
            DuplicateTypeName,          // duplicate registry type name
            UnknownNodeType,            // node.type not in registry
            AttributeMissing,           // saved attribute not in current registry spec
            AttributeAdded,             // registry spec has attribute not in saved node
            AttributeDrift,             // saved attribute's data_type or role differs from spec
            LinkOrphanedNode,           // link references a node not in the graph
            LinkOrphanedAttribute,      // link references an attribute not on the node
            LinkTypeMismatch,           // link.data_type differs from endpoint data_types
            InputLinkedTwice,           // a second link into one input; both are kept
            OrphanProfileReference,     // profile references a node id not in the graph
            UnknownMode,                // profile assigns a mode the node does not have
            MissingMode,                // profile has no mode for a node
            UnknownStageReference,      // Node::stage or Attribute::stages references unknown stage
            // Informational: load-time repair replaced one or more
            // label colors so each name-cluster shares a single color.
            // Not an error -- emitted only when the file already
            // disagreed with the invariant.
            LabelClusterRepaired,
            // Informational: the default profile is missing or unknown; the
            // first profile became the default.
            DefaultProfileRepaired,
            // Editor lints: never emitted by the loader.
            NodeWithoutStage,           // stages are defined but the node has none
            DisconnectedNode,           // the node has pins and none is linked
            UnnamedExternal,            // external I/O without an external name is not exported
            DuplicateExternalName,      // two external inputs (or outputs) share a name
            UnwiredInput,               // a required input pin has no source
            TimestepMismatch,           // the `dt` member differs from the period the node runs at
            BuildFailed,                // the last engine build or run stopped on it
            MissingStep,                // the editor cannot run the node: no step is built in for its type
        };

        enum class Severity
        {
            Error,      // the pipeline does not build or loses data
            Warning,    // builds, but likely not what was meant
            Info,       // a note, e.g. a repair done on load
        };

        Kind        kind;
        std::string message;     // always populated; human-readable

        // Locator fields. Default to invalid_*_id / empty when not applicable.
        NodeId      node_id{invalid_node_id};
        std::string attr_name{};
        LinkId      link_id{invalid_link_id};
        std::string profile{};   // profile mode problems: the profile concerned

        Severity severity() const;
    };
}

#endif
