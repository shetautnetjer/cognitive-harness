#pragma once

#include "adi/harness/provider.hpp"
#include "adi/json.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace adi::harness {

enum class AcpIsolationPolicy : std::uint8_t {
    UNTRUSTED_GUEST_BROKER = 0,
    TRUSTED_HOST_PARITY_BENCHMARK = 1,
};

struct AcpClientConfig {
    std::string acp_bin{"agy"};
    std::vector<std::string> acp_args{"acp"};
    std::string cwd{"/tmp/adi-acp-empty-jail"};
    AcpIsolationPolicy policy{AcpIsolationPolicy::UNTRUSTED_GUEST_BROKER};
    std::string system_prompt_append{};
    std::uint64_t timeout_ms{60000};
};

struct AcpProbeResult {
    bool ok{false};
    std::string status{};
    std::string agent_name{};
    std::string agent_version{};
    std::string error{};
    std::string output_text{};
    std::uint64_t observed_tool_calls{0};
    std::uint64_t input_tokens{0};
    std::uint64_t output_tokens{0};
    std::uint64_t cached_read_tokens{0};
    std::uint64_t thought_tokens{0};
    std::uint64_t total_tokens{0};
    double elapsed_ms{0.0};

    [[nodiscard]] JsonValue to_json() const;
};

class AcpStdioProvider final : public IProviderBackend {
public:
    explicit AcpStdioProvider(AcpClientConfig config);

    [[nodiscard]] AcpProbeResult probe_and_maybe_prompt(const std::string& prompt_text);
    [[nodiscard]] ProviderResponse infer(const ProviderRequest& req) override;
    [[nodiscard]] BrokerRecallResponse recall_broker(const BrokerRecallRequest& req) override;

private:
    AcpClientConfig config_;
};

}  // namespace adi::harness
