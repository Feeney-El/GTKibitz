#pragma once

#include <functional>
#include <string>
#include <vector>

enum class UciOptionType { Check, Spin, Combo, Button, String };

// One `option name ... type ...` declaration from an engine's `uci` reply.
struct UciOption {
    std::string name;
    UciOptionType type = UciOptionType::String;
    std::string default_value;
    long long min_value = 0;
    long long max_value = 0;
    std::vector<std::string> vars;
};

// What an engine says about itself in its `uci` reply.
struct EngineProbe {
    bool ok = false;
    std::string name;
    std::vector<std::string> options;
    std::vector<UciOption> option_defs;
    std::string error;
};

// Reads a complete `uci` reply: the `id name` and `option name` lines, up to `uciok`.
EngineProbe parse_uci_reply(const std::string& reply);

// Launches the engine at `path`, runs the uci handshake and quits it. The work runs on its own
// thread, and `done` is called from that thread. An engine that does not answer within five
// seconds is killed.
void probe_engine_async(const std::string& path, std::function<void(EngineProbe)> done);
