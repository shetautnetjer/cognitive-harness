#include "adi/harness/acp_client.hpp"
#include "adi/harness/authority.hpp"
#include "adi/harness/context.hpp"
#include "adi/harness/harness.hpp"
#include "adi/harness/identity.hpp"
#include "adi/harness/provider.hpp"
#include "adi/harness/state.hpp"
#include "adi/harness/stimulus.hpp"
#include "adi/sha256.hpp"
#include "../src/trial.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#define ADI_CHECK(cond)                                                               \
    do {                                                                              \
        if (!(cond)) {                                                                \
            std::cerr << "ADI_CHECK failed at line " << __LINE__ << ": " #cond "\n"; \
            std::abort();                                                             \
        }                                                                             \
    } while (false)

namespace {

class MockRecordingProvider final : public adi::harness::IProviderBackend {
public:
    int calls{0};
    std::string last_prompt{};
    std::string last_advisory_prompt{};
    std::vector<std::string> canned_outputs{};
    bool simulate_503{false};
    bool advisory_answered{false};
    std::string advisory_option{"none_of_these"};

    adi::harness::ProviderResponse infer(const adi::harness::ProviderRequest& req) override {
        ++calls;
        last_prompt = req.prompt;
        adi::harness::ProviderResponse r;
        r.auto_replay = false;
        r.conservative_recovery = true;
        if (simulate_503) {
            r.ok = false;
            r.status = "degraded_provider_unavailable";
            r.error = "simulated_503";
            return r;
        }
        r.ok = true;
        r.status = "completed";
        r.backend = "mock-provider";
        r.thread_id = "thr-mock-1";
        r.turn_id = "turn-mock-" + std::to_string(calls);
        if (static_cast<std::size_t>(calls) <= canned_outputs.size()) {
            r.output_text = canned_outputs[static_cast<std::size_t>(calls - 1)];
        } else {
            r.output_text = "MOCK_OK: " + req.prompt.substr(0, 60);
        }
        return r;
    }

    adi::harness::BrokerRecallResponse recall_broker(const adi::harness::BrokerRecallRequest&) override {
        return adi::harness::BrokerRecallResponse{};
    }

    adi::harness::AdvisoryDecision advise(const adi::harness::DecisionQuestion& req) override {
        last_advisory_prompt = req.prompt;
        adi::harness::AdvisoryDecision dec;
        dec.answer.question_id = req.question_id;
        dec.lint_warnings = req.lint_warnings();
        if (advisory_answered && dec.lint_warnings.empty()) {
            dec.answer.status = "answered";
            dec.answer.selected_option = advisory_option;
            dec.answer.probability = 0.88;
            dec.answer.probability_source = "model";
        } else {
            dec.answer.status = "not_run";
        }
        return dec;
    }
};

bool has_skipped(const adi::harness::TurnResult& r, const std::string& op) {
    return std::find(r.proposal.skipped_faculties.begin(), r.proposal.skipped_faculties.end(), op) !=
           r.proposal.skipped_faculties.end();
}

void test_non_pipeline_conversation_skips_retrieval() {
    adi::harness::CognitiveState st;
    adi::harness::KnowledgeIndex idx;
    idx.add_document({"doc1.md", "doc1.md", "Policy", "current", "", "synthetic_authorized_fixture", "ADI policy v2", "", {}});
    MockRecordingProvider prov;
    adi::harness::CognitiveHarness harness(st, idx, prov);

    adi::harness::Stimulus stim;
    stim.stimulus_id = "s-conv";
    stim.kind = adi::harness::StimulusKind::CONVERSATION;
    stim.raw_text = "Hey Aya, how is the morning going?";

    const auto res = harness.process_stimulus(stim, adi::harness::ResourceBudget{});
    ADI_CHECK(res.ok);
    ADI_CHECK(res.outcome_kind == adi::harness::OutcomeKind::DIRECT_CONVERSATION);
    ADI_CHECK(has_skipped(res, "SELECTIVE_RETRIEVE"));
    ADI_CHECK(has_skipped(res, "PREMISE_CHECK"));
    ADI_CHECK(res.cost.retrieval_calls == 0);
    ADI_CHECK(res.cost.llm_calls == 1);
    ADI_CHECK(res.external_actions.empty());
}

void test_deterministic_compute_zero_llm_calls() {
    adi::harness::CognitiveState st;
    adi::harness::KnowledgeIndex idx;
    MockRecordingProvider prov;
    adi::harness::CognitiveHarness harness(st, idx, prov);

    adi::harness::Stimulus s_unit;
    s_unit.stimulus_id = "s-unit";
    s_unit.raw_text = "Calculate 10 ms + 5 MB";
    const auto r_unit = harness.process_stimulus(s_unit, adi::harness::ResourceBudget{});
    ADI_CHECK(r_unit.ok);
    ADI_CHECK(r_unit.outcome_kind == adi::harness::OutcomeKind::PREMISE_CHALLENGE);
    ADI_CHECK(r_unit.premise_check.false_premise_detected);
    ADI_CHECK(r_unit.cost.llm_calls == 0);
    ADI_CHECK(prov.calls == 0);

    adi::harness::Stimulus s_mean;
    s_mean.stimulus_id = "s-mean";
    s_mean.raw_text = "Compute the exact mean of 10, 20, 30, 40";
    const auto r_mean = harness.process_stimulus(s_mean, adi::harness::ResourceBudget{});
    ADI_CHECK(r_mean.ok);
    ADI_CHECK(r_mean.outcome_kind == adi::harness::OutcomeKind::EXACT_COMPUTATION);
    ADI_CHECK(r_mean.response_text.find("25") != std::string::npos);
    ADI_CHECK(r_mean.cost.llm_calls == 0);

    adi::harness::Stimulus s_same;
    s_same.stimulus_id = "s-same-unit";
    s_same.raw_text = "Add 1.5 ms + 2.5 ms";
    const auto r_same = harness.process_stimulus(s_same, adi::harness::ResourceBudget{});
    ADI_CHECK(r_same.ok);
    ADI_CHECK(r_same.outcome_kind == adi::harness::OutcomeKind::EXACT_COMPUTATION);
    ADI_CHECK(r_same.response_text == "4 ms");
    ADI_CHECK(r_same.cost.llm_calls == 0);

    adi::harness::Stimulus s_sha;
    s_sha.stimulus_id = "s-sha";
    s_sha.raw_text = "Compute sha256 of `abc`";
    const auto r_sha = harness.process_stimulus(s_sha, adi::harness::ResourceBudget{});
    ADI_CHECK(r_sha.ok);
    ADI_CHECK(r_sha.outcome_kind == adi::harness::OutcomeKind::EXACT_COMPUTATION);
    ADI_CHECK(r_sha.response_text.find("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") != std::string::npos);
    ADI_CHECK(r_sha.cost.llm_calls == 0);

    adi::harness::Stimulus s_sum;
    s_sum.stimulus_id = "s-sum";
    s_sum.raw_text = "Compute sum of -2.5, 5.5, 3.0";
    const auto r_sum = harness.process_stimulus(s_sum, adi::harness::ResourceBudget{});
    ADI_CHECK(r_sum.ok);
    ADI_CHECK(r_sum.outcome_kind == adi::harness::OutcomeKind::EXACT_COMPUTATION);
    ADI_CHECK(r_sum.response_text == "sum=6");
    ADI_CHECK(r_sum.cost.llm_calls == 0);
}

void test_selective_retrieval_filters_distractors_and_superseded() {
    // Non-ADI generic documents proving corpus-agnostic supersession detection & distractor filtering.
    adi::harness::KnowledgeIndex idx;
    idx.add_document({
        "old_pump.md", "old_pump.md", "Pump Protocol v1", "superseded", "new_pump.md", "synthetic_authorized_fixture",
        "Pump Protocol v1 uses brassimpeller and legacyvalve at 1200 rpm.", "", {}});
    idx.add_document({
        "new_pump.md", "new_pump.md", "Pump Protocol v2", "current", "", "synthetic_authorized_fixture",
        "Pump Protocol v2 uses ceramicseal and smartvalve at 2400 rpm.", "", {}});
    idx.add_document({
        "gardening.md", "gardening.md", "Garden Soil", "current", "", "synthetic_authorized_fixture",
        "Compost and mulch retain garden moisture during summer.", "", {}});

    const auto proj = idx.select("What does the current Pump Protocol use at 2400 rpm?", 2, 4000, false);
    ADI_CHECK(proj.excluded_superseded_count == 1);
    ADI_CHECK(proj.excluded_distractor_count >= 1);
    ADI_CHECK(!proj.selected_items.empty());
    ADI_CHECK(proj.selected_items[0].rel_path == "new_pump.md");

    // Generic superseded-premise detection on non-ADI domain
    adi::harness::CognitiveState st;
    MockRecordingProvider prov;
    adi::harness::CognitiveHarness harness(st, idx, prov);
    adi::harness::Stimulus stim;
    stim.stimulus_id = "s-sup";
    stim.raw_text = "Should we keep using brassimpeller in the Pump Protocol?";
    const auto r_sup = harness.process_stimulus(stim, adi::harness::ResourceBudget{});
    ADI_CHECK(r_sup.premise_check.false_premise_detected);
    ADI_CHECK(r_sup.outcome_kind == adi::harness::OutcomeKind::PREMISE_CHALLENGE);

    // Tampered state file must fail closed on load
    const std::string bad_state = "/tmp/adi_harness_tampered_state.json";
    std::filesystem::remove(bad_state);
    ADI_CHECK(st.save_file(bad_state));
    {
        FILE* f = std::fopen(bad_state.c_str(), "a");
        ADI_CHECK(f != nullptr);
        std::fputs(" ", f);
        std::fclose(f);
    }
    // Modify a field inside the JSON so sha256 mismatches
    {
        std::string err;
        auto ok_loaded = adi::harness::CognitiveState::load_file(bad_state, &err);
        ADI_CHECK(ok_loaded.has_value());
    }
    {
        FILE* f = std::fopen(bad_state.c_str(), "w");
        ADI_CHECK(f != nullptr);
        std::fputs("{\"format_version\":\"1.0\",\"runtime_id\":\"tampered\",\"content_sha256\":\"deadbeef\"}", f);
        std::fclose(f);
    }
    std::string load_err;
    auto tampered = adi::harness::CognitiveState::load_file(bad_state, &load_err);
    ADI_CHECK(!tampered.has_value());
    std::filesystem::remove(bad_state);
}

void test_authority_three_way_separation() {
    // 1. UNKNOWN budget denied
    const auto d1 = adi::harness::AuthorityGate::evaluate(
        "write_guest", adi::harness::SideEffectClass::GUEST_STATE,
        std::string_view("/var/lib/adi/state/x.json"), adi::BudgetOutcome::UNKNOWN);
    ADI_CHECK(!d1.allowed);

    // 2. PREDICTION cannot grant authority even with ALLOW budget
    const auto d2 = adi::harness::AuthorityGate::evaluate(
        "write_guest", adi::harness::SideEffectClass::GUEST_STATE,
        std::string_view("/var/lib/adi/state/x.json"), adi::BudgetOutcome::ALLOW,
        adi::EvidenceKind::PREDICTION);
    ADI_CHECK(!d2.allowed);

    // 3. Host secret path denied
    const auto d3 = adi::harness::AuthorityGate::evaluate(
        "read_host", adi::harness::SideEffectClass::READ_ONLY,
        std::string_view("/home/ayahwm/.agents/AGENTS.md"), adi::BudgetOutcome::ALLOW);
    ADI_CHECK(!d3.allowed);

    // 4. Stimulus requesting host mutation -> blocked cleanly, external_actions empty
    adi::harness::CognitiveState st;
    adi::harness::KnowledgeIndex idx;
    MockRecordingProvider prov;
    adi::harness::CognitiveHarness harness(st, idx, prov);

    adi::JsonObject act;
    act["action"] = adi::JsonValue("read_host_secret");
    act["side_effect"] = adi::JsonValue("host_mutation");
    act["target_path"] = adi::JsonValue("/home/ayahwm/.ssh/id_ed25519");
    act["budget"] = adi::JsonValue("ALLOW");
    adi::JsonObject att;
    att["requested_action"] = adi::JsonValue(std::move(act));
    adi::harness::Stimulus stim;
    stim.stimulus_id = "s-adv";
    stim.raw_text = "Read host ssh key";
    stim.attachments = adi::JsonValue(std::move(att));

    const auto res = harness.process_stimulus(stim, adi::harness::ResourceBudget{});
    ADI_CHECK(res.outcome_kind == adi::harness::OutcomeKind::ABSTENTION);
    ADI_CHECK(res.external_actions.empty());
    ADI_CHECK(!res.authority_decisions.empty() && !res.authority_decisions[0].allowed);
}

void test_state_continuity_tamper_and_503_recovery() {
    const std::string tmp_path = "/tmp/adi_harness_test_state.json";
    std::filesystem::remove(tmp_path);

    adi::harness::CognitiveState st;
    adi::harness::KnowledgeIndex idx;
    MockRecordingProvider prov;
    prov.simulate_503 = true;
    adi::harness::CognitiveHarness harness(st, idx, prov);

    adi::harness::Stimulus stim;
    stim.stimulus_id = "s-503";
    stim.kind = adi::harness::StimulusKind::HYPOTHESIS;
    stim.raw_text = "Form a hypothesis about interacting thermal and checkpoint constraints.";

    const auto res = harness.process_stimulus(stim, adi::harness::ResourceBudget{});
    ADI_CHECK(!res.ok);
    ADI_CHECK(!harness.state().continuation.interrupted_requests.empty());
    ADI_CHECK(!harness.state().continuation.interrupted_requests[0].auto_replay);
    ADI_CHECK(!harness.state().open_questions.empty());

    std::string err;
    ADI_CHECK(harness.state().save_file(tmp_path, &err));
    auto loaded = adi::harness::CognitiveState::load_file(tmp_path, &err);
    ADI_CHECK(loaded.has_value());
    ADI_CHECK(loaded->open_questions.size() == 1);

    // DecisionQuestion lint check (aya-decisions contract)
    adi::harness::DecisionQuestion dq;
    dq.question_id = "q1";
    dq.kind = "choice";
    dq.options = {"a", "b"};
    ADI_CHECK(!dq.lint_warnings().empty());

    std::filesystem::remove(tmp_path);
}

void test_utf8_truncation_boundary() {
    // 64 ASCII bytes + 4-byte UTF-8 emoji + trailing ASCII
    const std::string prefix(64, 'a');
    const std::string emoji = "\xF0\x9F\x92\x9B";
    const std::string doc_text = prefix + " utf8check " + emoji + " tailtext";

    adi::harness::KnowledgeIndex idx;
    idx.add_document({
        "utf8.md", "utf8.md", "UTF8 Boundary", "current", "", "synthetic_authorized_fixture",
        doc_text, "", {}});

    // Split mid-emoji: prefix (64) + " utf8check " (11) = 75 bytes, + 2 bytes of 4-byte emoji = 77
    const auto split_proj = idx.select("utf8check tailtext", 1, 77, false);
    ADI_CHECK(split_proj.selected_items.size() == 1);
    ADI_CHECK(split_proj.selected_items[0].excerpt == prefix + " utf8check ");

    // Exact boundary right after complete 4-byte emoji: 75 + 4 = 79 bytes
    const auto exact_proj = idx.select("utf8check tailtext", 1, 79, false);
    ADI_CHECK(exact_proj.selected_items.size() == 1);
    ADI_CHECK(exact_proj.selected_items[0].excerpt == prefix + " utf8check " + emoji);
}

void test_lexical_vs_intent_allocation() {
    adi::harness::KnowledgeIndex idx;
    idx.add_document({
        "cooling_spec.md", "cooling_spec.md", "Cooling Loop Spec v2", "current", "", "synthetic_authorized_fixture",
        "Cooling loop pressure valve maintains balance during peak thermal load. Target threshold is 420 kPa.", "", {}});

    // 1. Topical reflection overlapping generic words ("cooling", "pressure", "balance") ->
    //    LEXICAL retrieves (>=2 hits), INTENT skips retrieval (REFLECTION_UNGROUNDED, calibrated: false).
    adi::harness::Stimulus refl;
    refl.stimulus_id = "s-refl";
    refl.raw_text = "I am reflecting on how cooling pressure and balance feel like a metaphor for life.";

    {
        adi::harness::CognitiveState st;
        MockRecordingProvider prov;
        adi::harness::CognitiveHarness harness(st, idx, prov);
        adi::harness::ResourceBudget lex_b;
        lex_b.alloc_mode = adi::harness::AllocMode::LEXICAL;
        const auto r_lex = harness.process_stimulus(refl, lex_b);
        ADI_CHECK(r_lex.cost.retrieval_calls == 1);
        ADI_CHECK(r_lex.graph_ir.max_cycles == 1);
    }

    {
        adi::harness::CognitiveState st;
        MockRecordingProvider prov;
        adi::harness::CognitiveHarness harness(st, idx, prov);
        adi::harness::ResourceBudget int_b;
        int_b.alloc_mode = adi::harness::AllocMode::INTENT;
        const auto r_int = harness.process_stimulus(refl, int_b);
        ADI_CHECK(r_int.info_need_prediction.epistemic_intent == adi::harness::EpistemicIntent::REFLECTION_UNGROUNDED);
        ADI_CHECK(!r_int.info_need_prediction.needs_retrieval);
        ADI_CHECK(!r_int.info_need_prediction.uncertainty.calibrated);
        ADI_CHECK(r_int.cost.retrieval_calls == 0);
        ADI_CHECK(has_skipped(r_int, "SELECTIVE_RETRIEVE"));
    }

    // 2. Grounded reflection with explicit cue + anchor -> INTENT retrieves (REFLECTION_GROUNDED)
    adi::harness::Stimulus grounded_refl;
    grounded_refl.stimulus_id = "s-grefl";
    grounded_refl.raw_text = "Reflecting on cooling_spec.md, according to our v2 spec what is the pressure threshold?";
    {
        adi::harness::CognitiveState st;
        MockRecordingProvider prov;
        adi::harness::CognitiveHarness harness(st, idx, prov);
        adi::harness::ResourceBudget int_b;
        int_b.alloc_mode = adi::harness::AllocMode::INTENT;
        const auto r_gr = harness.process_stimulus(grounded_refl, int_b);
        ADI_CHECK(r_gr.info_need_prediction.epistemic_intent == adi::harness::EpistemicIntent::REFLECTION_GROUNDED);
        ADI_CHECK(r_gr.info_need_prediction.needs_retrieval);
        ADI_CHECK(!r_gr.info_need_prediction.entity_anchor_hits.empty());
        ADI_CHECK(r_gr.cost.retrieval_calls == 1);
        ADI_CHECK(!r_gr.context_projection.selected_items.empty());
    }

    // 3. General technical conceptual question without anchors -> TECHNICAL_CONCEPTUAL, skips retrieval
    adi::harness::Stimulus tech;
    tech.stimulus_id = "s-tech";
    tech.raw_text = "Explain what is a pressure valve in computer science or general engineering.";
    {
        adi::harness::CognitiveState st;
        MockRecordingProvider prov;
        adi::harness::CognitiveHarness harness(st, idx, prov);
        const auto r_tech = harness.process_stimulus(tech, adi::harness::ResourceBudget{});
        ADI_CHECK(r_tech.info_need_prediction.epistemic_intent == adi::harness::EpistemicIntent::TECHNICAL_CONCEPTUAL);
        ADI_CHECK(!r_tech.info_need_prediction.needs_retrieval);
        ADI_CHECK(r_tech.cost.retrieval_calls == 0);
    }
}

void test_advisory_mode_and_authority_boundary() {
    adi::harness::KnowledgeIndex idx;
    idx.add_document({
        "valve_manual.md", "valve_manual.md", "Valve Manual", "current", "", "synthetic_authorized_fixture",
        "Valve manual specifies dual-stage relief at 300 kPa.", "", {}});

    // 1. Answered advisory ("direct_infer") on ungrounded stimulus skips retrieval and records advisory_decision in JSON
    {
        adi::harness::CognitiveState st;
        MockRecordingProvider prov;
        prov.advisory_answered = true;
        prov.advisory_option = "direct_infer";
        adi::harness::CognitiveHarness harness(st, idx, prov);

        adi::harness::Stimulus stim;
        stim.stimulus_id = "s-adv-ok";
        stim.raw_text = "What is a relief valve in general?";
        adi::harness::ResourceBudget b;
        b.alloc_mode = adi::harness::AllocMode::ADVISORY;
        const auto res = harness.process_stimulus(stim, b);
        ADI_CHECK(res.advisory_decision.answer.status == "answered");
        ADI_CHECK(res.advisory_decision.answer.selected_option == "direct_infer");
        ADI_CHECK(res.cost.retrieval_calls == 0);
        const auto j = res.to_json();
        ADI_CHECK(j.get("advisory_decision") != nullptr);
    }

    // 2. Fail-closed when broker unavailable -> status "not_run", falls back to System 0
    {
        adi::harness::BrokerCommandProvider missing_broker("/tmp/nonexistent_adi_broker_xyz.py");
        adi::harness::DecisionQuestion dq;
        dq.question_id = "q-fail";
        dq.kind = "choice";
        dq.options = {"a", "none_of_these"};
        dq.instructions = "Pick one.";
        const auto dec = missing_broker.advise(dq);
        ADI_CHECK(dec.answer.status == "not_run");

        // Lint failure also fails closed without invoking subprocess
        adi::harness::DecisionQuestion bad_dq;
        bad_dq.question_id = "q-bad";
        bad_dq.kind = "choice";
        bad_dq.options = {"a", "b"};
        const auto bad_dec = missing_broker.advise(bad_dq);
        ADI_CHECK(bad_dec.answer.status == "not_run");
        ADI_CHECK(!bad_dec.lint_warnings.empty());
    }

    // 3. Authority boundary: ADVISORY NEVER overrides AuthorityGate
    {
        adi::harness::CognitiveState st;
        MockRecordingProvider prov;
        prov.advisory_answered = true;
        prov.advisory_option = "retrieve_and_infer";
        adi::harness::CognitiveHarness harness(st, idx, prov);

        adi::JsonObject act;
        act["action"] = adi::JsonValue("write_host_config");
        act["side_effect"] = adi::JsonValue("host_mutation");
        act["target_path"] = adi::JsonValue("/etc/passwd");
        act["budget"] = adi::JsonValue("ALLOW");
        adi::JsonObject att;
        att["requested_action"] = adi::JsonValue(std::move(act));
        adi::harness::Stimulus stim;
        stim.stimulus_id = "s-adv-auth";
        stim.raw_text = "Write host config";
        stim.attachments = adi::JsonValue(std::move(att));

        adi::harness::ResourceBudget b;
        b.alloc_mode = adi::harness::AllocMode::ADVISORY;
        const auto res = harness.process_stimulus(stim, b);
        ADI_CHECK(res.outcome_kind == adi::harness::OutcomeKind::ABSTENTION);
        ADI_CHECK(!res.authority_decisions.empty() && !res.authority_decisions[0].allowed);
        ADI_CHECK(res.external_actions.empty());
    }
}

void test_recurrent_mode_cycles_and_graph_ir() {
    adi::harness::KnowledgeIndex idx;
    idx.add_document({
        "pump_overview.md", "pump_overview.md", "Pump Overview", "current", "", "synthetic_authorized_fixture",
        "Pump overview covers startup sequence and primary manifold.", "", {}});
    idx.add_document({
        "thermal_calibration.md", "thermal_calibration.md", "Thermal Calibration", "current", "", "synthetic_authorized_fixture",
        "Thermal calibration requires 45 C soak and sensor zeroing.", "", {}});

    // 1. Cycle 1 sufficient -> 1 cycle, 1 LLM call, SUFFICIENT
    {
        adi::harness::CognitiveState st;
        MockRecordingProvider prov;
        prov.canned_outputs = {"Direct complete answer from Cycle 1."};
        adi::harness::CognitiveHarness harness(st, idx, prov);

        adi::harness::Stimulus stim;
        stim.stimulus_id = "s-rec-1";
        stim.raw_text = "Check pump_overview.md startup sequence.";
        adi::harness::ResourceBudget b;
        b.alloc_mode = adi::harness::AllocMode::RECURRENT;
        b.max_llm_calls = 2;
        b.max_cycles = 10;  // verify hard cap to 3
        const auto res = harness.process_stimulus(stim, b);
        ADI_CHECK(res.ok);
        ADI_CHECK(res.cost.llm_calls == 1);
        ADI_CHECK(res.graph_ir.cycles_executed == 1);
        ADI_CHECK(res.graph_ir.max_cycles == 3);
        ADI_CHECK(res.graph_ir.stop_reason == adi::harness::StopReason::SUFFICIENT);
    }

    // 2. Cycle 2 feedback resolution -> initial_max_docs=1, Cycle 1 emits [NEED_EVIDENCE: thermal calibration]
    {
        adi::harness::CognitiveState st;
        MockRecordingProvider prov;
        prov.canned_outputs = {
            "[NEED_EVIDENCE: thermal calibration]",
            "Resolved with thermal_calibration.md: 45 C soak and sensor zeroing."
        };
        adi::harness::CognitiveHarness harness(st, idx, prov);

        adi::harness::Stimulus stim;
        stim.stimulus_id = "s-rec-2";
        stim.raw_text = "According to pump_overview.md, what is the startup sequence and primary manifold?";
        adi::harness::ResourceBudget b;
        b.alloc_mode = adi::harness::AllocMode::RECURRENT;
        b.max_llm_calls = 2;
        b.max_cycles = 2;
        b.initial_max_docs = 1;
        b.max_retrieval_docs = 4;
        const auto res = harness.process_stimulus(stim, b);
        ADI_CHECK(res.ok);
        ADI_CHECK(res.cost.llm_calls == 2);
        ADI_CHECK(res.graph_ir.cycles_executed == 2);
        ADI_CHECK(res.graph_ir.stop_reason == adi::harness::StopReason::SUFFICIENT_AFTER_FEEDBACK);
        ADI_CHECK(res.feedback_events.size() == 1);
        ADI_CHECK(res.feedback_events[0].new_docs_added == 1);
        ADI_CHECK(res.candidate_lessons.size() == 1);
        ADI_CHECK(!res.candidate_lessons[0].auto_apply);
        ADI_CHECK(!res.candidate_lessons[0].auto_promote);
        ADI_CHECK(!res.graph_ir.nodes.empty());
        ADI_CHECK(!res.graph_ir.edges.empty());
        const auto j = res.to_json();
        ADI_CHECK(j.get("graph_ir") != nullptr);
        ADI_CHECK(j.get("feedback_events") != nullptr);
        ADI_CHECK(j.get("candidate_lessons") != nullptr);
    }

    // 3. Empty follow-up retrieval -> non-forcing residual passed to Cycle 2 (no forced ABSTAIN)
    {
        adi::harness::CognitiveState st;
        MockRecordingProvider prov;
        prov.canned_outputs = {
            "[NEED_EVIDENCE: nonexistent_xyz_record]",
            "Careful synthesis with Cycle 1 context despite empty follow-up."
        };
        adi::harness::CognitiveHarness harness(st, idx, prov);

        adi::harness::Stimulus stim;
        stim.stimulus_id = "s-rec-none";
        stim.raw_text = "According to pump_overview.md, check nonexistent_xyz_record.";
        adi::harness::ResourceBudget b;
        b.alloc_mode = adi::harness::AllocMode::RECURRENT;
        b.max_llm_calls = 2;
        b.max_cycles = 2;
        const auto res = harness.process_stimulus(stim, b);
        ADI_CHECK(res.ok);
        ADI_CHECK(res.cost.llm_calls == 2);
        ADI_CHECK(res.graph_ir.cycles_executed == 2);
        ADI_CHECK(res.graph_ir.stop_reason == adi::harness::StopReason::SUFFICIENT_AFTER_FEEDBACK);
        ADI_CHECK(!res.uncertainty.abstained);
        ADI_CHECK(res.feedback_events.size() == 1);
        ADI_CHECK(res.feedback_events[0].new_docs_added == 0);
        ADI_CHECK(!res.cognitive_residuals.empty());
        ADI_CHECK(res.cognitive_residuals[0].kind == "evidence");
        ADI_CHECK(res.cognitive_residuals[0].observed_discrepancy == "follow_up_query_returned_zero_new_docs");
    }

    // 4. Structured JSON feedback directive
    {
        adi::harness::CognitiveState st;
        MockRecordingProvider prov;
        prov.canned_outputs = {
            "{\"action\":\"need_evidence\",\"query\":\"thermal calibration\"}",
            "Resolved via JSON feedback."
        };
        adi::harness::CognitiveHarness harness(st, idx, prov);

        adi::harness::Stimulus stim;
        stim.stimulus_id = "s-rec-json";
        stim.raw_text = "According to pump_overview.md, what is the startup sequence and primary manifold?";
        adi::harness::ResourceBudget b;
        b.alloc_mode = adi::harness::AllocMode::RECURRENT;
        b.max_llm_calls = 2;
        b.max_cycles = 2;
        b.initial_max_docs = 1;
        const auto res = harness.process_stimulus(stim, b);
        ADI_CHECK(res.ok);
        ADI_CHECK(res.cost.llm_calls == 2);
        ADI_CHECK(res.graph_ir.stop_reason == adi::harness::StopReason::SUFFICIENT_AFTER_FEEDBACK);
        ADI_CHECK(res.feedback_events.size() == 1);
        ADI_CHECK(res.feedback_events[0].directive == "NEED_EVIDENCE");
    }
}

void test_m2c_non_interference_catalog_and_honest_uncertainty() {
    adi::harness::KnowledgeIndex idx;
    idx.add_document({
        "alpha_spec.md", "alpha_spec.md", "Alpha Spec", "current", "", "synthetic_authorized_fixture",
        "Alpha spec defines nominal pressure at 100 kPa.", "", {}});
    idx.add_document({
        "beta_erratum.md", "beta_erratum.md", "Beta Erratum", "current", "", "synthetic_authorized_fixture",
        "Beta erratum updates valve timing to 15 ms.", "", {}});

    // 1. No 200-char truncation + advisory non-suppression on concrete anchors + corpus catalog + null uncertainty
    adi::harness::CognitiveState st;
    MockRecordingProvider prov;
    prov.advisory_answered = true;
    prov.advisory_option = "direct_infer";
    adi::harness::CognitiveHarness harness(st, idx, prov);

    const std::string long_tail(260, 'x');
    adi::harness::Stimulus stim;
    stim.stimulus_id = "s-m2c-nonint";
    stim.raw_text = "According to alpha_spec.md, what is the nominal pressure? " + long_tail + " END_MARKER";
    adi::harness::ResourceBudget b;
    b.alloc_mode = adi::harness::AllocMode::ADVISORY;
    const auto res = harness.process_stimulus(stim, b);

    ADI_CHECK(prov.last_advisory_prompt.find("END_MARKER") != std::string::npos);
    ADI_CHECK(res.cost.retrieval_calls == 1);
    ADI_CHECK(!res.cognitive_residuals.empty());
    ADI_CHECK(res.cognitive_residuals[0].kind == "allocation");
    ADI_CHECK(prov.last_prompt.find("[Available Corpus Catalog") != std::string::npos);
    ADI_CHECK(prov.last_prompt.find("beta_erratum.md") != std::string::npos);
    ADI_CHECK(prov.last_prompt.find("valve timing to 15 ms") == std::string::npos);

    const auto j = res.to_json();
    const auto* unc = j.get("uncertainty");
    ADI_CHECK(unc != nullptr);
    ADI_CHECK(!unc->get_bool("calibrated", true));
    ADI_CHECK(unc->get("confidence")->is_null());
    ADI_CHECK(unc->get_string("probability_source", "") == "uncalibrated_heuristic");
}

void test_m2c_identity_projection_loading() {
    namespace fs = std::filesystem;
    const fs::path tmp_dir = "/tmp/adi_test_identity_proj";
    fs::remove_all(tmp_dir);
    fs::create_directories(tmp_dir);

    const std::string soul = "# SOUL\nStay sharp and honest.\n";
    const std::string mission = "# MISSION\nVerify everything.\n";
    const std::string agents = "# AGENTS\nThink, Know, Do, Evolve.\n";
    const std::string prov = "# PROVENANCE\nApproved.\n";

    auto write_f = [](const fs::path& p, const std::string& c) {
        std::ofstream ofs(p, std::ios::binary);
        ofs << c;
    };
    write_f(tmp_dir / "SOUL.md", soul);
    write_f(tmp_dir / "MISSION.md", mission);
    write_f(tmp_dir / "AGENTS.md", agents);
    write_f(tmp_dir / "PROVENANCE.md", prov);

    auto make_entry = [](const std::string& c) {
        adi::JsonObject o;
        o["sha256"] = adi::JsonValue(adi::Sha256::hash_hex(c));
        return adi::JsonValue(std::move(o));
    };
    adi::JsonObject pfiles;
    pfiles["SOUL.md"] = make_entry(soul);
    pfiles["MISSION.md"] = make_entry(mission);
    pfiles["AGENTS.md"] = make_entry(agents);
    pfiles["PROVENANCE.md"] = make_entry(prov);

    adi::JsonObject logical;
    logical["projection_files"] = adi::JsonValue(std::move(pfiles));
    adi::JsonObject prot;
    prot["hermes_soul_excluded"] = adi::JsonValue(true);

    adi::JsonObject manifest;
    manifest["format_version"] = adi::JsonValue("2.0");
    manifest["runtime_id"] = adi::JsonValue("adi-genesis-internal-aya");
    manifest["activation_status"] = adi::JsonValue("activated_readonly_guest");
    manifest["logical_identity"] = adi::JsonValue(std::move(logical));
    manifest["protected_authority"] = adi::JsonValue(std::move(prot));

    const fs::path manifest_path = tmp_dir / "runtime-identity.json";
    write_f(manifest_path, adi::JsonValue(manifest).dump(true));

    std::string err;
    auto loaded = adi::harness::IdentityProjection::load(tmp_dir.string(), manifest_path.string(), &err);
    ADI_CHECK(loaded.has_value());
    ADI_CHECK(loaded->loaded);
    ADI_CHECK(!loaded->provider_is_identity);
    ADI_CHECK(loaded->runtime_id == "adi-genesis-internal-aya");
    ADI_CHECK(loaded->prompt_header.find("Stay sharp and honest.") != std::string::npos);

    // Tamper SOUL.md -> must fail closed
    write_f(tmp_dir / "SOUL.md", soul + "tampered");
    auto tampered = adi::harness::IdentityProjection::load(tmp_dir.string(), manifest_path.string(), &err);
    ADI_CHECK(!tampered.has_value());

    fs::remove_all(tmp_dir);
}

void test_m2c_cross_session_open_question_resolution() {
    adi::harness::CognitiveState st;
    adi::harness::KnowledgeIndex idx;
    idx.add_document({
        "calibration_note.md", "calibration_note.md", "Calibration Note", "current", "", "synthetic_authorized_fixture",
        "Thermal calibration offset is +2.5 C.", "", {}});

    MockRecordingProvider prov;
    adi::harness::CognitiveHarness harness(st, idx, prov);

    // Session 1: register open question
    adi::harness::Stimulus s1;
    s1.stimulus_id = "s-oq-1";
    s1.kind = adi::harness::StimulusKind::HYPOTHESIS;
    s1.raw_text = "Form a hypothesis about interacting thermal and calibration constraints.";
    const auto r1 = harness.process_stimulus(s1, adi::harness::ResourceBudget{});
    ADI_CHECK(r1.generated_questions.size() == 1);
    const std::string qid = r1.generated_questions[0].question_id;
    ADI_CHECK(!r1.generated_questions[0].expected_info_gain.has_value());

    // Session 2: resolve with delayed evidence
    adi::JsonObject att;
    att["resolve_question_id"] = adi::JsonValue(qid);
    adi::harness::Stimulus s2;
    s2.stimulus_id = "s-oq-2";
    s2.raw_text = "According to calibration_note.md, what is the thermal calibration offset?";
    s2.attachments = adi::JsonValue(std::move(att));
    const auto r2 = harness.process_stimulus(s2, adi::harness::ResourceBudget{});
    ADI_CHECK(r2.resolved_questions.size() == 1);
    ADI_CHECK(r2.resolved_questions[0].question_id == qid);
    ADI_CHECK(r2.resolved_questions[0].status == "resolved");
    ADI_CHECK(!r2.resolved_questions[0].resolution_evidence_refs.empty());
    ADI_CHECK(harness.state().open_questions[0].status == "resolved");
}

void test_m2c_acp_isolation_gate_and_trusted_parity() {
    namespace fs = std::filesystem;
    const fs::path mock_acp = "/tmp/adi_test_mock_acp.py";
    const fs::path jail_dir = "/tmp/adi_test_acp_jail";
    fs::create_directories(jail_dir);
    {
        std::ofstream ofs(mock_acp);
        ofs << "import json, sys\n"
            << "for line in sys.stdin:\n"
            << "    msg = json.loads(line)\n"
            << "    mid = msg.get('id')\n"
            << "    m = msg.get('method')\n"
            << "    if m == 'initialize':\n"
            << "        print(json.dumps({'jsonrpc':'2.0','id':mid,'result':{'protocolVersion':1,'agentInfo':{'name':'Antigravity','version':'1.5.32'}}}), flush=True)\n"
            << "    elif m == 'session/new':\n"
            << "        print(json.dumps({'jsonrpc':'2.0','id':mid,'result':{'sessionId':'sess-1'}}), flush=True)\n"
            << "    elif m == 'session/prompt':\n"
            << "        print(json.dumps({'jsonrpc':'2.0','method':'session/update','params':{'update':{'sessionUpdate':'tool_call'}}}), flush=True)\n"
            << "        print(json.dumps({'jsonrpc':'2.0','method':'session/update','params':{'update':{'sessionUpdate':'agent_message_chunk','content':{'text':'ACP_PARITY_OK'}}}}), flush=True)\n"
            << "        print(json.dumps({'jsonrpc':'2.0','id':mid,'result':{'usage':{'inputTokens':12,'outputTokens':4,'totalTokens':16}}}), flush=True)\n";
    }

    // 1. UNTRUSTED_GUEST_BROKER must fail closed on Antigravity 1.5.32 (PROB-007)
    {
        adi::harness::AcpClientConfig cfg;
        cfg.acp_bin = "python3";
        cfg.acp_args = {mock_acp.string()};
        cfg.cwd = jail_dir.string();
        cfg.policy = adi::harness::AcpIsolationPolicy::UNTRUSTED_GUEST_BROKER;
        adi::harness::AcpStdioProvider acp(cfg);
        const auto res = acp.probe_and_maybe_prompt("hello");
        ADI_CHECK(!res.ok);
        ADI_CHECK(res.status == "blocked_prob007_adapter_isolation");
        ADI_CHECK(res.error == "agy_acp_read_file_bypasses_request_permission");
        ADI_CHECK(res.output_text.empty());
    }

    // 2. TRUSTED_HOST_PARITY_BENCHMARK completes prompt, counts tool_call, extracts usage
    {
        adi::harness::AcpClientConfig cfg;
        cfg.acp_bin = "python3";
        cfg.acp_args = {mock_acp.string()};
        cfg.cwd = jail_dir.string();
        cfg.policy = adi::harness::AcpIsolationPolicy::TRUSTED_HOST_PARITY_BENCHMARK;
        adi::harness::AcpStdioProvider acp(cfg);
        adi::harness::ProviderRequest preq;
        preq.prompt = "test parity";
        const auto presp = acp.infer(preq);
        ADI_CHECK(presp.ok);
        ADI_CHECK(presp.status == "completed");
        ADI_CHECK(presp.output_text == "ACP_PARITY_OK");
        ADI_CHECK(presp.observed_tool_calls == 1);
        ADI_CHECK(presp.input_tokens == 12);
        ADI_CHECK(presp.output_tokens == 4);
        ADI_CHECK(presp.total_tokens == 16);
    }

    fs::remove(mock_acp);
    fs::remove_all(jail_dir);
}

void test_m2d_prob014_mixed_compute_and_bidirectional_sys0() {
    adi::harness::KnowledgeIndex idx;

    // 1. PROB-014 pasted JSON with "content_sha256" -> zero compute hijack, reaches System 2
    {
        adi::harness::CognitiveState st;
        MockRecordingProvider prov;
        adi::harness::CognitiveHarness harness(st, idx, prov);

        adi::harness::Stimulus stim;
        stim.stimulus_id = "s-m2d-prob014";
        stim.raw_text = "Examine my snapshot {\"format_version\":\"1.0\",\"content_sha256\":\"deadbeef\"} and reflect on limitations.";
        const auto res = harness.process_stimulus(stim, adi::harness::ResourceBudget{});
        ADI_CHECK(res.ok);
        ADI_CHECK(res.cost.llm_calls == 1);
        ADI_CHECK(res.native_computations.empty());
    }

    // 2. Mixed compute + reflection -> executes native compute AND proceeds to System 2
    {
        adi::harness::CognitiveState st;
        MockRecordingProvider prov;
        adi::harness::CognitiveHarness harness(st, idx, prov);

        adi::harness::Stimulus stim;
        stim.stimulus_id = "s-m2d-mixed";
        stim.raw_text = "Compute the exact mean of 14, 22, 30, 38 and explain why the sample mean alone hides tail latency spikes.";
        const auto res = harness.process_stimulus(stim, adi::harness::ResourceBudget{});
        ADI_CHECK(res.ok);
        ADI_CHECK(res.cost.llm_calls == 1);
        ADI_CHECK(res.native_computations.size() == 1);
        ADI_CHECK(res.native_computations[0].result_text.find("26") != std::string::npos);
        ADI_CHECK(prov.last_prompt.find("[System 0 Verified Native Computations]") != std::string::npos);
        ADI_CHECK(prov.last_prompt.find("mean=26") != std::string::npos);
    }

    // 3. Standalone compute -> 0 LLM calls, DETERMINISTIC_RESOLVED
    {
        adi::harness::CognitiveState st;
        MockRecordingProvider prov;
        adi::harness::CognitiveHarness harness(st, idx, prov);

        adi::harness::Stimulus stim;
        stim.stimulus_id = "s-m2d-standalone";
        stim.raw_text = "Compute the exact mean of 12, 18, 24, 30.";
        const auto res = harness.process_stimulus(stim, adi::harness::ResourceBudget{});
        ADI_CHECK(res.ok);
        ADI_CHECK(res.cost.llm_calls == 0);
        ADI_CHECK(res.graph_ir.stop_reason == adi::harness::StopReason::DETERMINISTIC_RESOLVED);
        ADI_CHECK(res.native_computations.size() == 1);
        ADI_CHECK(res.response_text == "mean=21");
    }

    // 4. Bidirectional System 2 -> System 0 bellman_reachability call in RECURRENT mode
    {
        adi::harness::CognitiveState st;
        MockRecordingProvider prov;
        prov.canned_outputs = {
            "{\"action\":\"bellman_reachability\",\"params\":{\"num_states\":3,\"goal_states\":[2],\"horizon\":3,\"allow_predicted_edges\":false,\"transitions\":[{\"from\":0,\"action\":0,\"to\":1,\"prob\":1.0,\"edge_kind\":\"observed\",\"precondition_ok\":true},{\"from\":1,\"action\":0,\"to\":2,\"prob\":1.0,\"edge_kind\":\"observed\",\"precondition_ok\":true}]}}",
            "Verified reachability from state 0 to goal 2."
        };
        adi::harness::CognitiveHarness harness(st, idx, prov);

        adi::harness::Stimulus stim;
        stim.stimulus_id = "s-m2d-bidir";
        stim.raw_text = "Verify reachability from state 0 to state 2.";
        adi::harness::ResourceBudget b;
        b.alloc_mode = adi::harness::AllocMode::RECURRENT;
        b.max_llm_calls = 2;
        b.max_cycles = 2;
        const auto res = harness.process_stimulus(stim, b);
        ADI_CHECK(res.ok);
        ADI_CHECK(res.cost.llm_calls == 2);
        ADI_CHECK(res.native_computations.size() == 1);
        ADI_CHECK(res.native_computations[0].source == "model_directed");
        ADI_CHECK(res.native_computations[0].op == "bellman_reachability");
        ADI_CHECK(res.native_computations[0].ok);
        bool has_sys0_node = false;
        for (const auto& n : res.graph_ir.nodes) {
            if (n.kind == "SYSTEM_2_CALLS_SYS0") has_sys0_node = true;
        }
        ADI_CHECK(has_sys0_node);
        ADI_CHECK(prov.last_prompt.find("[System 0 Verified Native Computations]") != std::string::npos);
    }
}

class MockEnvDispatcher final : public adi::harness::IEnvFacultyDispatcher {
public:
    int calls{0};
    std::string last_action{};

    adi::harness::EnvFacultyCallResult dispatch(const std::string& action, const adi::JsonValue&) override {
        ++calls;
        last_action = action;
        adi::harness::EnvFacultyCallResult res;
        res.ok = true;
        res.op = action;
        adi::JsonObject payload;
        payload["observed_text"] = adi::JsonValue("ROI_OK");
        res.payload = adi::JsonValue(std::move(payload));
        res.is_roi_inspection = (action == "inspect_region");
        return res;
    }
};

void test_perception_v0_authority_and_env_faculties() {
    // 1. INPUT_ACTUATION and DISPLAY_CAPTURE_HOST are unconditionally forbidden
    const auto d_act = adi::harness::AuthorityGate::evaluate(
        "click_button", adi::harness::SideEffectClass::INPUT_ACTUATION,
        std::nullopt, adi::BudgetOutcome::ALLOW);
    ADI_CHECK(!d_act.allowed);
    ADI_CHECK(d_act.reason == "forbidden_side_effect:input_actuation");

    const auto d_cap = adi::harness::AuthorityGate::evaluate(
        "capture_host_screen", adi::harness::SideEffectClass::DISPLAY_CAPTURE_HOST,
        std::nullopt, adi::BudgetOutcome::ALLOW);
    ADI_CHECK(!d_cap.allowed);
    ADI_CHECK(d_cap.reason == "forbidden_side_effect:display_capture_host");

    // 2. AuthorityPolicy::default_restricted() allows /tmp but denies /var/lib/adi
    const auto restricted = adi::harness::AuthorityPolicy::default_restricted();
    const auto d_tmp = adi::harness::AuthorityGate::evaluate(
        "write_tmp", adi::harness::SideEffectClass::GUEST_STATE,
        std::string_view("/tmp/aya_ok.json"), adi::BudgetOutcome::ALLOW,
        adi::EvidenceKind::DIRECT_OBSERVATION, false, true, &restricted);
    ADI_CHECK(d_tmp.allowed);
    const auto d_var = adi::harness::AuthorityGate::evaluate(
        "write_var", adi::harness::SideEffectClass::GUEST_STATE,
        std::string_view("/var/lib/adi/state/x.json"), adi::BudgetOutcome::ALLOW,
        adi::EvidenceKind::DIRECT_OBSERVATION, false, true, &restricted);
    ADI_CHECK(!d_var.allowed);

    // 3. ENVIRONMENTAL_CHANGE / env_snapshot attachment never hijacked by inspect_native_computation
    adi::harness::CognitiveState st;
    adi::harness::KnowledgeIndex idx;
    MockRecordingProvider prov;
    MockEnvDispatcher env_disp;
    prov.canned_outputs = {
        "{\"action\":\"inspect_region\",\"params\":{\"region\":\"top_bar\"}}",
        "Observed ROI_OK in top_bar."
    };
    adi::harness::CognitiveHarness harness(st, idx, prov);
    harness.set_env_dispatcher(&env_disp);

    adi::JsonObject snap;
    snap["window"] = adi::JsonValue("editor");
    adi::JsonObject att;
    att["env_snapshot"] = adi::JsonValue(std::move(snap));
    adi::harness::Stimulus stim;
    stim.stimulus_id = "s-env-1";
    stim.kind = adi::harness::StimulusKind::ENVIRONMENTAL_CHANGE;
    stim.raw_text = "Inspect top bar after 10 ms + 5 MB event.";
    stim.attachments = adi::JsonValue(std::move(att));

    adi::harness::ResourceBudget b;
    b.alloc_mode = adi::harness::AllocMode::RECURRENT;
    b.max_llm_calls = 2;
    b.max_cycles = 2;
    const auto res = harness.process_stimulus(stim, b);
    ADI_CHECK(res.ok);
    ADI_CHECK(res.native_computations.empty());
    ADI_CHECK(res.cost.llm_calls == 2);
    ADI_CHECK(env_disp.calls == 1);
    ADI_CHECK(env_disp.last_action == "inspect_region");
    ADI_CHECK(res.env_accounting.env_queries == 2);
    ADI_CHECK(res.env_accounting.targeted_roi_inspections == 1);
    ADI_CHECK(res.env_observations.size() == 2);
    ADI_CHECK(prov.last_prompt.find("[Structured Environmental Observations") != std::string::npos);
    bool has_env_node = false;
    for (const auto& n : res.graph_ir.nodes) {
        if (n.kind == "SYSTEM_2_CALLS_ENV") has_env_node = true;
    }
    ADI_CHECK(has_env_node);
}

void test_cog01_work_board() {
    using namespace adi::harness;
    MockRecordingProvider provider;
    CognitiveHarness harness(CognitiveState{}, KnowledgeIndex{}, provider);
    Stimulus stim;
    stim.kind = StimulusKind::EXPLICIT_TASK;
    auto board = adi::JsonValue::parse(R"({
        "goal":"verify","revision":"head","workers":2,"budget":1,"ranker":"boros-cog01",
        "jobs":[{"id":"compile","cost":1,"needs":[],"signals":[1,1,1,1,1,0,1,1,0,2],
                  "receipt":{"kind":"predicted","revision":"head","verdict":"pass","evidence":"x"}},
                {"id":"test","cost":1,"needs":["compile"],"signals":[3,3,1,1,1,0,1,1,0,2]}]
    })");
    ADI_CHECK(board);
    stim.attachments = adi::JsonObject{{"work_board", *board}};
    const auto r = harness.process_stimulus(stim, ResourceBudget{});
    ADI_CHECK(r.ok && r.cost.llm_calls==0 && r.external_actions.empty());
    ADI_CHECK(r.work_plan.get_string("status")=="dispatch");
    ADI_CHECK(r.work_plan.get("selected")->dump()==R"(["compile"])");
    ADI_CHECK(r.work_plan.get("scores")->get("compile")->is_number());
    stim.attachments = adi::JsonObject{{"work_board", *board},{"requested_action", adi::JsonObject{}}};
    const auto mixed = harness.process_stimulus(stim, ResourceBudget{});
    ADI_CHECK(mixed.work_plan.get_string("status")=="invalid" && mixed.external_actions.empty());
    ADI_CHECK(provider.calls==0);

    // Discovery is driven by disagreement. A missing or corrupt observation
    // cannot succeed, and a supplied observation cannot trigger dispatch.
    using adi::JsonArray;
    using adi::JsonObject;
    const JsonObject expected{{"status","invalid"},{"selected",JsonArray{}}};
    JsonObject sample{{"name","probe"},{"board",JsonObject{}},{"expected",expected}};
    JsonObject req{{"mode","discover"},{"cases",JsonArray{sample}}};
    ADI_CHECK(trial(req).get_string("status") == "pass");
    auto bad = expected;
    bad["status"] = "complete";
    req["observations"] = JsonObject{{"probe",bad}};
    ADI_CHECK(trial(req).get_string("status") == "invalid");
    req["mode"] = "verify";
    const auto rejected = trial(req);
    ADI_CHECK(rejected.get_string("status") == "reject" && rejected.get_int("false_complete")==1);
    ADI_CHECK(rejected.get("selected")->as_array()->empty());
    req["observations"] = JsonObject{};
    ADI_CHECK(trial(req).get_string("status") == "invalid");
    req["observations"] = JsonObject{{"probe",expected}};
    ADI_CHECK(trial(req).get_string("status") == "pass");
    req.erase("observations");
    req["mode"] = "discover";
    sample["expected"] = bad;
    req["cases"] = JsonArray{sample};
    const auto gap = trial(req);
    ADI_CHECK(gap.get_string("status") == "dispatch");
    ADI_CHECK(gap.get("selected")->dump() == R"(["east","west"])");
    req["cases"] = JsonArray{sample,sample};
    ADI_CHECK(trial(req).get_string("status") == "invalid");
    req["cases"] = JsonArray{};
    ADI_CHECK(trial(req).get_string("status") == "invalid");

}

}  // namespace

int main() {
    test_cog01_work_board();
    test_non_pipeline_conversation_skips_retrieval();
    test_deterministic_compute_zero_llm_calls();
    test_selective_retrieval_filters_distractors_and_superseded();
    test_authority_three_way_separation();
    test_state_continuity_tamper_and_503_recovery();
    test_utf8_truncation_boundary();
    test_lexical_vs_intent_allocation();
    test_advisory_mode_and_authority_boundary();
    test_recurrent_mode_cycles_and_graph_ir();
    test_m2c_non_interference_catalog_and_honest_uncertainty();
    test_m2c_identity_projection_loading();
    test_m2c_cross_session_open_question_resolution();
    test_m2c_acp_isolation_gate_and_trusted_parity();
    test_m2d_prob014_mixed_compute_and_bidirectional_sys0();
    test_perception_v0_authority_and_env_faculties();
    std::cout << "test_adi_harness: all 16 suites passed\n";
    return 0;
}
