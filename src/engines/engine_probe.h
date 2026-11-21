#pragma once

#include <functional>
#include <string>
#include <vector>

// What an engine says about itself in its `uci` reply.
struct EngineProbe {
    bool ok = false;
    std::string name;
    std::vector<std::string> options;
    std::string error;
};

// Reads a complete `uci` reply: the `id name` and `option name` lines, up to `uciok`.
EngineProbe parse_uci_reply(const std::string& reply);

// Launches the engine at `path`, runs the uci handshake and quits it. The work runs on its own
// thread, and `done` is called from that thread. An engine that does not answer within five
// seconds is killed.
void probe_engine_async(const std::string& path, std::function<void(EngineProbe)> done);
