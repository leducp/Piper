#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>

#include <argparse/argparse.hpp>

#include "piper/builtin_nodes.h"
#include "piper/file.h"
#include "piper/migrate/v1_reader.h"
#include "piper/registry.h"
#include "piper/serialize_v2.h"

namespace fs = std::filesystem;

namespace
{
    fs::path default_output(fs::path const& input)
    {
        fs::path out = input;
        out.replace_extension(".piper");
        return out;
    }

    char const* kind_str(piper::Diagnostic::Kind k)
    {
        switch (k)
        {
            case piper::Diagnostic::Kind::SchemaError:           { return "schema-error"; }
            case piper::Diagnostic::Kind::DuplicateNodeId:       { return "duplicate-node-id"; }
            case piper::Diagnostic::Kind::DuplicateLinkId:       { return "duplicate-link-id"; }
            case piper::Diagnostic::Kind::DuplicateStageName:    { return "duplicate-stage-name"; }
            case piper::Diagnostic::Kind::DuplicateProfileName:  { return "duplicate-profile-name"; }
            case piper::Diagnostic::Kind::DuplicateTypeName:     { return "duplicate-type-name"; }
            case piper::Diagnostic::Kind::UnknownNodeType:       { return "unknown-node-type"; }
            case piper::Diagnostic::Kind::AttributeMissing:      { return "attribute-missing"; }
            case piper::Diagnostic::Kind::AttributeAdded:        { return "attribute-added"; }
            case piper::Diagnostic::Kind::AttributeDrift:        { return "attribute-drift"; }
            case piper::Diagnostic::Kind::LinkOrphanedNode:      { return "link-orphaned-node"; }
            case piper::Diagnostic::Kind::LinkOrphanedAttribute: { return "link-orphaned-attribute"; }
            case piper::Diagnostic::Kind::LinkTypeMismatch:      { return "link-type-mismatch"; }
            case piper::Diagnostic::Kind::OrphanProfileReference: { return "orphan-profile-reference"; }
            case piper::Diagnostic::Kind::UnknownMode:           { return "unknown-mode"; }
            case piper::Diagnostic::Kind::MissingMode:           { return "missing-mode"; }
            case piper::Diagnostic::Kind::LabelClusterRepaired:  { return "label-cluster-repaired"; }
            case piper::Diagnostic::Kind::DefaultProfileRepaired: { return "default-profile-repaired"; }
            case piper::Diagnostic::Kind::UnknownStageReference: { return "unknown-stage-reference"; }
            case piper::Diagnostic::Kind::NodeWithoutStage:      { return "node-without-stage"; }
            case piper::Diagnostic::Kind::DisconnectedNode:      { return "disconnected-node"; }
            case piper::Diagnostic::Kind::UnnamedExternal:       { return "unnamed-external"; }
            case piper::Diagnostic::Kind::DuplicateExternalName: { return "duplicate-external-name"; }
            case piper::Diagnostic::Kind::UnwiredInput:          { return "unwired-input"; }
            case piper::Diagnostic::Kind::TimestepMismatch:      { return "timestep-mismatch"; }
            case piper::Diagnostic::Kind::BuildFailed:           { return "build-failed"; }
            case piper::Diagnostic::Kind::MissingStep:           { return "missing-step"; }
        }
        return "unknown";
    }
}

int main(int argc, char* argv[])
{
    argparse::ArgumentParser cli("piper-migrate", PIPER_VERSION);
    cli.add_description("Convert V1 Piper JSON to the current "
                        ".piper file format.");

    cli.add_argument("input")
        .help("input V1 JSON file");

    cli.add_argument("-o", "--output")
        .help("output .piper file (defaults to input with .piper extension)")
        .default_value(std::string{});

    cli.add_argument("--dry-run")
        .help("parse and report only; do not write the output file")
        .flag();

    cli.add_argument("--strict")
        .help("upgrade reader warnings into errors")
        .flag();

    try
    {
        cli.parse_args(argc, argv);
    }
    catch (std::exception const& e)
    {
        std::fprintf(stderr, "piper-migrate: %s\n", e.what());
        std::fprintf(stderr, "%s", cli.help().str().c_str());
        return 2;
    }

    fs::path const input{ cli.get<std::string>("input") };
    fs::path output;
    {
        std::string const raw = cli.get<std::string>("--output");
        if (raw.empty())
        {
            output = default_output(input);
        }
        else
        {
            output = raw;
        }
    }
    std::error_code ec;
    if (fs::equivalent(input, output, ec))
    {
        std::fprintf(stderr, "piper-migrate: the output would overwrite the input %s; choose another with -o\n",
                     input.string().c_str());
        return 1;
    }
    bool const dry_run = cli.get<bool>("--dry-run");
    bool const strict  = cli.get<bool>("--strict");

    piper::NodeRegistry registry;
    piper::register_builtin_nodes(registry);

    piper::migrate::Options opts;
    opts.strict = strict;

    try
    {
        piper::result<std::string> const v1_json = piper::read_file(input);
        if (not v1_json)
        {
            std::fprintf(stderr, "piper-migrate: cannot read %s: %s\n",
                         input.string().c_str(), v1_json.error().message().c_str());
            return 1;
        }
        auto bundle = piper::migrate::read_v1(*v1_json, registry, opts);

        std::size_t total_diags     = bundle.diagnostics.size();
        std::size_t critical_diags  = 0;
        auto const  is_critical = [](piper::Diagnostic::Kind k)
        {
            // Unknown node types lose data: the node and all its
            // attributes/links are dropped. Refuse to write a partial
            // V2 file rather than silently emit something the engine
            // cannot reconstruct.
            return k == piper::Diagnostic::Kind::UnknownNodeType;
        };

        for (auto const& d : bundle.diagnostics)
        {
            std::fprintf(stderr, "warning [%s]: %s\n",
                         kind_str(d.kind), d.message.c_str());
            if (is_critical(d.kind))
            {
                ++critical_diags;
            }
        }
        for (auto const& p : bundle.pipelines)
        {
            for (auto const& d : p.diagnostics)
            {
                std::fprintf(stderr, "warning [%s] (%s): %s\n",
                             kind_str(d.kind), p.name.c_str(), d.message.c_str());
                ++total_diags;
                if (is_critical(d.kind))
                {
                    ++critical_diags;
                }
            }
        }

        if (critical_diags > 0)
        {
            std::fprintf(stderr,
                         "piper-migrate: %zu critical diagnostic(s) -- aborting (no output written)\n",
                         critical_diags);
            return 1;
        }
        if (strict and total_diags > 0)
        {
            std::fprintf(stderr,
                         "piper-migrate: --strict and %zu diagnostic(s) -- aborting (no output written)\n",
                         total_diags);
            return 2;
        }

        if (bundle.pipelines.empty())
        {
            std::fprintf(stderr, "piper-migrate: %s holds no V1 pipeline (no output written)\n",
                         input.string().c_str());
            return 1;
        }

        if (dry_run)
        {
            std::fprintf(stdout, "piper-migrate: dry-run, %zu pipeline(s), %zu diagnostic(s)\n",
                         bundle.pipelines.size(), total_diags);
            return 0;
        }

        std::vector<piper::v2::PipelineRef> refs;
        refs.reserve(bundle.pipelines.size());
        for (auto const& p : bundle.pipelines)
        {
            refs.push_back({ p.name, &p.graph });
        }
        std::string const v2_json = piper::v2::serialize_bundle(refs);
        if (std::error_code const error = piper::write_file(output, v2_json))
        {
            std::fprintf(stderr, "piper-migrate: cannot write %s: %s\n",
                         output.string().c_str(), error.message().c_str());
            return 1;
        }
        std::fprintf(stdout, "piper-migrate: wrote %s (%zu pipeline(s))\n",
                     output.string().c_str(), bundle.pipelines.size());
        return 0;
    }
    catch (std::exception const& e)
    {
        std::fprintf(stderr, "piper-migrate: %s\n", e.what());
        return 1;
    }
}
