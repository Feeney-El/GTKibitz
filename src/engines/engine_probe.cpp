#include "engine_probe.h"

#include "chess_logic_rs.h"

#include <chrono>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>

namespace {
constexpr auto kProbeTimeout = std::chrono::seconds(5);

// Shared by the probe thread and its watchdog. The watchdog only kills while the probe is still
// running, so the engine is never killed after it has been destroyed.
struct ProbeState {
    std::mutex mutex;
    ChessEngine* engine = nullptr;
    bool finished = false;
};
}

EngineProbe parse_uci_reply(const std::string& reply) {
    EngineProbe probe;
    std::istringstream in(reply);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("id name ", 0) == 0) {
            probe.name = line.substr(8);
        } else if (line.rfind("option name ", 0) == 0) {
            const std::string rest = line.substr(12);
            const auto type = rest.find(" type ");
            probe.options.push_back(type == std::string::npos ? rest : rest.substr(0, type));
        } else if (line.rfind("uciok", 0) == 0) {
            probe.ok = true;
        }
    }
    if (!probe.ok) probe.error = "The file did not answer uci.";
    return probe;
}

void probe_engine_async(const std::string& path, std::function<void(EngineProbe)> done) {
    auto state = std::make_shared<ProbeState>();

    std::thread([path, done, state]() {
        EngineProbe result;
        ChessEngine* engine = chess_engine_launch(path.c_str());
        if (!engine) {
            result.error = "The file could not be started.";
            done(result);
            return;
        }
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->engine = engine;
        }

        std::thread([state]() {
            std::this_thread::sleep_for(kProbeTimeout);
            std::lock_guard<std::mutex> lock(state->mutex);
            if (!state->finished && state->engine) chess_engine_kill(state->engine);
        }).detach();

        chess_engine_send(engine, "uci");
        char* raw = chess_engine_read_all_until(engine, "uciok");
        const std::string reply = raw ? raw : "";
        if (raw) chess_engine_free_string(raw);
        result = parse_uci_reply(reply);

        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->finished = true;
            state->engine = nullptr;
        }
        chess_engine_terminate(engine);
        chess_engine_destroy(engine);
        done(result);
    }).detach();
}
