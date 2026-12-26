#ifndef PIPER_ENGINE_DIAGNOSTIC_H
#define PIPER_ENGINE_DIAGNOSTIC_H

#include <string>

#include "piper/link.h"
#include "piper/node.h"

namespace piper::engine
{
    struct BuildDiagnostic
    {
        enum class Kind
        {
            UnknownStepFactory,    // no factory for the type, or it returned null or threw
            UnresolvedInput,       // undeclared pin, input with no source or several, or broken label cluster
            TypeMismatchAtLink,    // producer pin type != consumer pin type
            CycleDetected,         // per-stage subgraph has a cycle
            UnknownStageOnPin,     // pin lists a stage that the graph does not own
            NodeNeverScheduled,    // active_stages is empty
            StepDeclareIoFailed,   // declare_io() returned an error or threw
            ExternalIoConflict,    // declaration or type mismatch, or duplicate external name
            ModeChangeFailed,      // on_mode_change() returned an error or threw for one of the node's modes
            InvalidProfile,        // default profile missing, or a node without a mode in a profile
        };

        Kind          kind{Kind::UnresolvedInput};
        std::string   message;
        piper::NodeId node_id{piper::invalid_node_id};
        std::string   attr_name{};
        piper::LinkId link_id{piper::invalid_link_id};
    };
}

#endif
