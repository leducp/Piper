#include <algorithm>
#include <deque>
#include <map>
#include <set>
#include <unordered_set>

#include "piper/engine/engine.h"

#include "piper/attribute.h"
#include "piper/link.h"

namespace piper::engine
{
    void Engine::find_active_stages(piper::Graph const& graph, BuildResult& result)
    {
        for (auto const& node : graph.nodes())
        {
            auto block_it = blocks_.find(node.id);
            if (block_it == blocks_.end())
            {
                continue;
            }
            auto& block = block_it->second;

            std::unordered_set<uint16_t> active;

            auto absorb_stage = [&](std::string const& s, std::string const& attr_name)
            {
                if (s.empty())
                {
                    return;
                }
                auto idx = stage_index(s);
                if (idx == stage_data_.size())
                {
                    // An undeclared pin stage silently zeroes pin_active for
                    // every stage, dropping the edge from all ordering graphs
                    // and disarming cycle detection -- fail the build instead.
                    fail(result, { BuildDiagnostic::Kind::UnknownStageOnPin,
                                   "stage '" + s + "' is not declared on the graph",
                                   node.id, attr_name });
                    return;
                }
                active.insert(static_cast<uint16_t>(idx));
            };

            absorb_stage(node.stage, std::string{});

            for (auto const& attr : node.attrs)
            {
                if (piper::is_pin(attr.role))
                {
                    for (auto const& s : attr.stages)
                    {
                        absorb_stage(s, attr.name);
                    }
                }
            }

            if (active.empty())
            {
                result.diagnostics.push_back({ BuildDiagnostic::Kind::NodeNeverScheduled,
                                               "node has no active stage", node.id });
            }

            block.active_stage_indices.assign(active.begin(), active.end());
            std::sort(block.active_stage_indices.begin(), block.active_stage_indices.end());

            // A scheduled step reading a declared, non-optional input
            // that no link wired dereferences an error on first read
            // -- fail the build so no host (studio or embedder) ticks
            // into a crash.
            if (not active.empty())
            {
                for (auto const& [in_name, slot] : block.input_slots)
                {
                    if (slot.optional or block.inputs.count(in_name) != 0)
                    {
                        continue;
                    }
                    fail(result, { BuildDiagnostic::Kind::UnresolvedInput,
                                   "required input '" + in_name + "' has no wired source",
                                   node.id, in_name });
                }
            }
        }
    }

    void Engine::order_steps(std::vector<piper::Link> const& links, BuildResult& result)
    {
        // A link orders a stage only when BOTH of its pins are active
        // there -- a pin with explicit stages is active on those, else it
        // inherits its node's home stage. Filtering by node membership
        // alone would drag e.g. a write-staged back-link between two
        // read+write nodes into the read stage and report a false cycle
        // (see tests/engine/cross_stage_link-t.cc).
        auto pin_active = [this](piper::PinRef const& pin, uint64_t stage_id)
        {
            auto const& pin_stages = blocks_.at(pin.node).pin_stages;
            auto const it = pin_stages.find(pin.attr);
            return it != pin_stages.end()
                and std::find(it->second.begin(), it->second.end(), stage_id) != it->second.end();
        };

        // Use ordered containers so the resulting tick order is
        // deterministic across runs and platforms.
        for (uint16_t s = 0; s < stage_data_.size(); ++s)
        {
            std::set<piper::NodeId> in_subgraph;
            for (auto const& [id, block] : blocks_)
            {
                auto const& v = block.active_stage_indices;
                if (std::binary_search(v.begin(), v.end(), s))
                {
                    in_subgraph.insert(id);
                }
            }

            std::map<piper::NodeId, std::vector<piper::NodeId>> succ;
            std::map<piper::NodeId, std::size_t>                in_degree;
            for (auto id : in_subgraph)
            {
                in_degree[id] = 0;
            }
            for (auto const& link : links)
            {
                if (in_subgraph.count(link.from.node) == 0
                    or in_subgraph.count(link.to.node) == 0)
                {
                    continue;
                }
                if (not pin_active(link.from, stage_data_[s].id)
                    or not pin_active(link.to, stage_data_[s].id))
                {
                    continue;
                }
                succ[link.from.node].push_back(link.to.node);
                ++in_degree[link.to.node];
            }
            // Sort successor lists so peers with equal precedence are
            // dequeued in NodeId order, not in the user's link-creation
            // order.
            for (auto& [_, v] : succ)
            {
                std::sort(v.begin(), v.end());
            }

            std::deque<piper::NodeId> ready;
            for (auto const& [id, deg] : in_degree)
            {
                if (deg == 0)
                {
                    ready.push_back(id);
                }
            }

            std::vector<piper::NodeId> order;
            order.reserve(in_subgraph.size());
            while (not ready.empty())
            {
                auto id = ready.front();
                ready.pop_front();
                order.push_back(id);
                auto sit = succ.find(id);
                if (sit == succ.end())
                {
                    continue;
                }
                for (auto next : sit->second)
                {
                    auto& d = in_degree[next];
                    --d;
                    if (d == 0)
                    {
                        ready.push_back(next);
                    }
                }
            }

            if (order.size() != in_subgraph.size())
            {
                std::set<piper::NodeId> remaining(in_subgraph.begin(), in_subgraph.end());
                for (auto id : order)
                {
                    remaining.erase(id);
                }
                // Prefer a real link (one carried by graph.links()) as the
                // witness. Synthetic links bypassing label clusters carry
                // invalid_link_id and would surface a non-actionable
                // Problems-panel row.
                piper::LinkId witness = piper::invalid_link_id;
                for (auto const& link : links)
                {
                    if (link.id == piper::invalid_link_id) { continue; }
                    if (remaining.count(link.from.node) != 0
                        and remaining.count(link.to.node) != 0)
                    {
                        witness = link.id;
                        break;
                    }
                }
                // If only synthetic links close the cycle, fall back to a
                // remaining node so the diagnostic can at least navigate.
                piper::NodeId witness_node = piper::invalid_node_id;
                if (witness == piper::invalid_link_id and not remaining.empty())
                {
                    witness_node = *remaining.begin();
                }
                fail(result, { BuildDiagnostic::Kind::CycleDetected,
                               "cycle detected in stage '" + stage_names_[s] + "'",
                               witness_node, std::string{}, witness });
            }

            for (auto id : order)
            {
                per_stage_order_[s].push_back(&blocks_.at(id));
            }
        }
    }
}
