#include "adi/harness/authority.hpp"
#include "adi/harness/context.hpp"
#include "adi/harness/harness.hpp"
#include "adi/harness/provider.hpp"
#include "adi/harness/state.hpp"
#include "adi/harness/stimulus.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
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

    // 1. Answered advisory ("direct_infer") skips retrieval and records advisory_decision in JSON
    {
        adi::harness::CognitiveState st;
        MockRecordingProvider prov;
        prov.advisory_answered = true;
        prov.advisory_option = "direct_infer";
        adi::harness::CognitiveHarness harness(st, idx, prov);

        adi::harness::Stimulus stim;
        stim.stimulus_id = "s-adv-ok";
        stim.raw_text = "According to valve_manual.md what is the relief pressure?";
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

    // 3. NO_NEW_EVIDENCE stop -> Cycle 1 emits [NEED_EVIDENCE: nonexistent_xyz_record] -> 1 LLM call
    {
        adi::harness::CognitiveState st;
        MockRecordingProvider prov;
        prov.canned_outputs = {"[NEED_EVIDENCE: nonexistent_xyz_record]"};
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
        ADI_CHECK(res.cost.llm_calls == 1);
        ADI_CHECK(res.graph_ir.cycles_executed == 1);
        ADI_CHECK(res.graph_ir.stop_reason == adi::harness::StopReason::NO_NEW_EVIDENCE);
        ADI_CHECK(res.outcome_kind == adi::harness::OutcomeKind::ABSTENTION);
        ADI_CHECK(res.uncertainty.abstained);
        ADI_CHECK(res.uncertainty.reason == "no_new_evidence");
        ADI_CHECK(res.response_text.find("ABSTAIN") != std::string::npos);
        ADI_CHECK(res.feedback_events.size() == 1);
        ADI_CHECK(res.feedback_events[0].new_docs_added == 0);
    }
}

}  // namespace

int main() {
    test_non_pipeline_conversation_skips_retrieval();
    test_deterministic_compute_zero_llm_calls();
    test_selective_retrieval_filters_distractors_and_superseded();
    test_authority_three_way_separation();
    test_state_continuity_tamper_and_503_recovery();
    test_utf8_truncation_boundary();
    test_lexical_vs_intent_allocation();
    test_advisory_mode_and_authority_boundary();
    test_recurrent_mode_cycles_and_graph_ir();
    std::cout << "test_adi_harness: all 9 suites passed\n";
    return 0;
}
