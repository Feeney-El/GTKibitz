#include "engine_probe.h"

#include "chess_logic_rs.h"

#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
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

std::string trim(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

bool parse_ll(const std::string& text, long long& out) {
    try {
        size_t pos = 0;
        const long long val = std::stoll(text, &pos);
        if (pos == 0) return false;
        out = val;
        return true;
    } catch (...) {
        return false;
    }
}

// Parses a UCI `option name <id> type <t> ...` line (receiving the text after `"option name "`).
std::optional<UciOption> parse_uci_option(const std::string& rest) {
    const auto type_pos = rest.find(" type ");
    if (type_pos == std::string::npos) return std::nullopt;

    UciOption opt;
    opt.name = trim(rest.substr(0, type_pos));
    if (opt.name.empty()) return std::nullopt;

    const std::string after_type = trim(rest.substr(type_pos + 6));
    const auto sp = after_type.find_first_of(" \t");
    const std::string type_str = (sp == std::string::npos) ? after_type : after_type.substr(0, sp);
    const std::string tail = (sp == std::string::npos) ? "" : trim(after_type.substr(sp + 1));

    if (type_str == "check") {
        opt.type = UciOptionType::Check;
        opt.default_value = "false";
        std::istringstream iss(tail);
        std::string tok;
        while (iss >> tok) {
            if (tok == "default" && (iss >> tok)) {
                opt.default_value = (tok == "true") ? "true" : "false";
            }
        }
        return opt;
    }

    if (type_str == "spin") {
        opt.type = UciOptionType::Spin;
        bool has_default = false;
        bool has_min = false;
        bool has_max = false;
        std::istringstream iss(tail);
        std::string tok;
        while (iss >> tok) {
            if (tok == "default" && (iss >> tok)) {
                long long v = 0;
                if (parse_ll(tok, v)) {
                    opt.default_value = std::to_string(v);
                    has_default = true;
                }
            } else if (tok == "min" && (iss >> tok)) {
                long long v = 0;
                if (parse_ll(tok, v)) {
                    opt.min_value = v;
                    has_min = true;
                }
            } else if (tok == "max" && (iss >> tok)) {
                long long v = 0;
                if (parse_ll(tok, v)) {
                    opt.max_value = v;
                    has_max = true;
                }
            }
        }
        if (!has_min && !has_max) {
            opt.min_value = 0;
            opt.max_value = 1000000;
        } else if (has_min && !has_max) {
            opt.max_value = opt.min_value + 1000000;
        } else if (!has_min && has_max) {
            opt.min_value = std::min(0LL, opt.max_value);
        }
        if (opt.max_value < opt.min_value) std::swap(opt.min_value, opt.max_value);
        if (!has_default) opt.default_value = std::to_string(opt.min_value);
        return opt;
    }

    if (type_str == "button") {
        opt.type = UciOptionType::Button;
        return opt;
    }

    if (type_str == "string") {
        opt.type = UciOptionType::String;
        if (tail == "default" || tail == "default <empty>") {
            opt.default_value.clear();
        } else if (tail.rfind("default ", 0) == 0) {
            const std::string val = trim(tail.substr(8));
            opt.default_value = (val == "<empty>") ? "" : val;
        }
        return opt;
    }

    if (type_str == "combo") {
        opt.type = UciOptionType::Combo;
        // Combo fields are delimited by `default` and `var` keywords, while values themselves may
        // contain spaces.
        std::istringstream iss(tail);
        std::string tok;
        std::string section;
        std::string accum;
        auto flush = [&]() {
            const std::string val = trim(accum);
            if (section == "default") {
                opt.default_value = val;
            } else if (section == "var" && !val.empty()) {
                opt.vars.push_back(val);
            }
            accum.clear();
        };
        while (iss >> tok) {
            if (tok == "default" || tok == "var") {
                flush();
                section = tok;
            } else if (!section.empty()) {
                if (!accum.empty()) accum.push_back(' ');
                accum += tok;
            }
        }
        flush();
        if (opt.default_value.empty() && !opt.vars.empty()) {
            opt.default_value = opt.vars.front();
        }
        return opt;
    }

    return std::nullopt;
}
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
            if (auto def = parse_uci_option(rest)) {
                probe.option_defs.push_back(std::move(*def));
            }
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
