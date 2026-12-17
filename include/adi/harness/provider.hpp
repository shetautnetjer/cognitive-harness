#pragma once

#include "adi/harness/state.hpp"
#include "adi/json.hpp"
#include "adi/types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace adi::harness {

struct ProviderRequest {
    std::string request_id{};
    std::string thread_id{};
    std::string prompt{};
    RunGeneration run_generation{1};
    AttemptGeneration attempt_generation{1};
    Epoch epoch{1};
    std::uint64_t timeout_ms{60000};
};

struct ProviderResponse {
    bool ok{false};
    std::string status{"provider_not_configured"};  // "completed" | "degraded_provider_unavailable" | "interrupted_unknown_terminal_state" | "error" | "provider_not_configured"
    std::string backend{};
    std::string thread_id{};
    std::string turn_id{};
    std::string output_text{};
    std::string error{};
    bool auto_replay{false};
    bool conservative_recovery{true};
    std::uint64_t denied_approvals_count{0};
    std::uint64_t observed_tool_calls{0};
    std::uint64_t input_tokens{0};
    std::uint64_t output_tokens{0};
    std::uint64_t cached_read_tokens{0};
    std::uint64_t thought_tokens{0};
    std::uint64_t total_tokens{0};
    double elapsed_ms{0.0};

    [[nodiscard]] JsonValue to_json() const;
};

struct BrokerRecallRequest {
    std::string query{};
    std::string type{};
    std::uint64_t top{3};
};

struct BrokerRecallResponse {
    bool ok{false};
    std::string status{"denied"};
    std::string source_kind{"host_brokered_brain_readonly"};
    bool read_only{true};
    bool people_scope_excluded{true};
    std::string error{};
    std::vector<JsonValue> hits{};
};

struct AdvisoryDecision {
    DecisionAnswer answer{};
    std::vector<std::string> lint_warnings{};
    std::string error{};
    double elapsed_ms{0.0};
    bool authority_override_attempted{false};

    [[nodiscard]] JsonValue to_json() const;
};

class IProviderBackend {
public:
    virtual ~IProviderBackend() = default;
    [[nodiscard]] virtual ProviderResponse infer(const ProviderRequest& req) = 0;
    [[nodiscard]] virtual BrokerRecallResponse recall_broker(const BrokerRecallRequest& req) = 0;
    [[nodiscard]] virtual AdvisoryDecision advise(const DecisionQuestion& req) {
        AdvisoryDecision dec;
        dec.answer.question_id = req.question_id;
        dec.answer.status = "not_run";
        dec.lint_warnings = req.lint_warnings();
        return dec;
    }
};

// Offline provider that never fabricates completions.
class NullProvider final : public IProviderBackend {
public:
    [[nodiscard]] ProviderResponse infer(const ProviderRequest& req) override;
    [[nodiscard]] BrokerRecallResponse recall_broker(const BrokerRecallRequest& req) override;
};

// Guest-side file-IPC provider (/var/lib/adi/ipc/requests -> /var/lib/adi/ipc/responses).
class GuestIpcProvider final : public IProviderBackend {
public:
    explicit GuestIpcProvider(std::string ipc_root = "/var/lib/adi/ipc");

    [[nodiscard]] ProviderResponse infer(const ProviderRequest& req) override;
    [[nodiscard]] BrokerRecallResponse recall_broker(const BrokerRecallRequest& req) override;

private:
    std::string ipc_root_;
};

// Host-side broker subprocess provider invoking `python3 <broker_script> process-request`.
class BrokerCommandProvider final : public IProviderBackend {
public:
    explicit BrokerCommandProvider(std::string broker_script = "/home/ayahwm/Work/OS/ADI/host/adi_broker.py");

    [[nodiscard]] ProviderResponse infer(const ProviderRequest& req) override;
    [[nodiscard]] BrokerRecallResponse recall_broker(const BrokerRecallRequest& req) override;
    [[nodiscard]] AdvisoryDecision advise(const DecisionQuestion& req) override;

private:
    std::string broker_script_;
};

}  // namespace adi::harness
