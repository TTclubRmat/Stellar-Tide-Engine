// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "vendor/json.hpp"
#include <mutex>
#include <thread>
#include <set>
#include <optional>

namespace uspi {
using Json = nlohmann::json;
using Lock = std::lock_guard<std::mutex>;
std::mutex output;
void send(const Json& message) {
    Lock l(output);
    std::cout << message.dump(-1, ' ', false, Json::error_handler_t::replace) << '\n' << std::flush;
}
void reply(const Json& id, const Json& result) {
    if (!id.is_null())
        send({{"jsonrpc", "2.0"}, {"id", id}, {"result", result}});
}
void error(const Json& id, int code, const std::string& message) {
    send({{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", message}}}});
}
void require(bool valid, const char* message) {
    if (!valid)
        throw std::invalid_argument(message);
}
int number(const Json& x, int lo, int hi) {
    require(x.is_number_integer() && x >= lo && x <= hi, "integer_range");
    return x.get<int>();
}
int size(const Json& b) {
    int n = number(b.at("width"), 3, 10);
    require(b.at("height").is_number_integer() && b.at("height") == n, "size");
    return n;
}
struct Position {
    Grid g;
    std::vector<int> tiles;
    Board start;
    explicit Position(const Json& b) : g(size(b)) {
        const auto& a = b.at("tiles");
        require(a.is_array() && a.size() == g.m, "size");
        for (auto& x : a)
            tiles.push_back(number(x, 0, g.m - 1));
        start = g.parse(tiles);
        require(g.solvable(start), "unsolvable");
    }
    void validate(const std::string& path) const {
        auto s = start;
        try {
            g.replay(s, path);
        } catch (const std::logic_error&) {
            throw std::invalid_argument("invalid_path");
        }
        require(!g.md(s), "incomplete_path");
    }
};

struct Job : Position {
    Json id;
    int maxPaths, ms, gpu = -1;
    fs::path dir;
    std::mutex guard;
    int lower;
    uint64_t states = 0;
    std::vector<std::string> paths;
    Clock::time_point began;
    Job(const Json& request, const Json& p)
        : Position(p.at("board")), id(request), maxPaths(number(p.value("maxSolutions", Json(1)), 1, 16)),
          ms(number(p.value("timeLimitMs", Json(0)), 0, 2147483647)), lower(g.lower(start)) {
        if (p.contains("timeLimitMs"))
            require(ms > 0, "time_limit");
        if (p.contains("incumbent")) {
            std::string route = p.at("incumbent").get<std::string>();
            validate(route);
            paths.push_back(route);
        }
        if (!lower)
            paths = {""};
    }
    Json snapshot(const std::string& reason) {
        Json upper = paths.empty() ? Json(nullptr) : Json(paths.front().size());
        return {{"reason", reason},
                {"lowerBound", lower},
                {"upperBound", upper},
                {"optimal", upper == lower},
                {"paths", paths},
                {"gpuStates", states},
                {"elapsedMs",
                 std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - began).count()}};
    }
    void notify() {
        auto data = snapshot("searching");
        data["requestId"] = id;
        send({{"jsonrpc", "2.0"}, {"method", "progress"}, {"params", std::move(data)}});
    }
    void offer(const std::string& path, int bound = 0, uint64_t work = 0) {
        Lock lock(guard);
        states += work;
        bool changed = bound > lower;
        lower = std::max(lower, bound);
        if (!path.empty() && (paths.empty() || path.size() <= paths[0].size())) {
            validate(path);
            if (!paths.empty() && path.size() < paths[0].size())
                paths.clear();
            if (paths.size() < maxPaths && std::find(paths.begin(), paths.end(), path) == paths.end()) {
                paths.push_back(path);
                changed = true;
            }
        }
        if (!paths.empty() && paths[0].size() < lower)
            throw std::logic_error("inconsistent_bounds");
        if (changed)
            notify();
    }
    // Only traverse the shortest-path DAG for 3x3. On larger boards,
    // enumerate with an admissible bound and a separate node budget.
    void alternatives(const Engine& exact) {
        if (paths.empty() || paths[0].size() != lower || paths.size() >= maxPaths || !lower)
            return;
        int budget = 200000;
        std::string path;
        auto visit = [&](auto&& visit, Board b, int previous, int h) -> void {
            if (budget <= 0 || paths.size() >= maxPaths)
                return;
            if (!(--budget & 255))
                checkpoint();
            int left = lower - int(path.size());
            if (h > left)
                return;
            if (!left) {
                if (!h)
                    offer(path);
                return;
            }
            if (g.n == 3) {
                std::vector<int> v(b.a.begin(), b.a.begin() + 9);
                if (std::get<1>(exact.prove(v, 0, "")) != left)
                    return;
            }
            for (int d = 0; d < 4; d++) {
                int q = g.next[b.b][d];
                if (q < 0 || q == previous)
                    continue;
                int t = b.a[q];
                Board next = b;
                g.step(next, d);
                path += dirs[d];
                visit(visit, next, b.b, h + g.dist[b.b][t] - g.dist[q][t]);
                path.pop_back();
            }
        };
        visit(visit, start, -1, g.md(start));
    }
    void run() {
        notify();
        if (!lower)
            return;
        checkpoint();
        if (paths.empty())
            offer(construct(g, start));
        checkpoint();
        if (lower == paths[0].size() && maxPaths == 1)
            return;
        Engine exact(g.n, g.n == 4 ? "slide4.db" : "");
        if (lower < paths[0].size()) {
            auto [path, h, nodes] = exact.prove(tiles, 1024, paths[0]);
            offer(path, h);
        }
        if (lower < paths[0].size()) {
            checkpoint();
            for (auto& [key, len] : layout(version(dir))) {
                checkpoint();
                readWeights(dir / key, len);
            }
            Solver solver(g.n, gpu, dir);
            solver.solve(
                tiles, [&](const std::string& p, int lb, uint64_t work) { offer(p, lb, work); }, paths[0]);
            checkpoint();
            if (lower < paths[0].size()) {
                auto polish = [&](const std::string& p) { offer(p); };
                shorten(g, start, paths[0], 36, 6000, 4, polish);
                if (ms && lower < paths[0].size()) {
                    for (int span : {48, 64, 80}) {
                        checkpoint();
                        if (lower == paths[0].size())
                            break;
                        shorten(g, start, paths[0], span, 60000, 2, polish);
                    }
                    // Spend any remaining time tightening the proven lower bound.
                    if (lower < paths[0].size()) {
                        auto [path, h, nodes] = exact.prove(tiles, UINT64_MAX, paths[0]);
                        offer(path, h);
                    }
                }
            }
        }
        alternatives(exact);
    }
};
struct Session {
    int version;
    std::string label, defaultModel;
    bool initialized = false;
    Json devices, models;
    std::atomic<bool> busy = false;
    Json current;
    std::thread worker;
    explicit Session(int v)
        : version(v), label(v == 55 ? "5.5" : "5.4"), defaultModel(v == 55 ? "v5_5_001" : "v5_4_001") {}
    void discover() {
        devices = Json::array({{{"id", "cpu"}, {"type", "cpu"}, {"name", "CPU"}}});
        models = Json::array();
        std::ostringstream buffer;
        catalog(buffer);
        std::istringstream in(buffer.str());
        std::string line;
        while (std::getline(in, line)) {
            auto item = Json::parse(line);
            if (item["kind"] == "gpu") {
                devices.push_back({{"id", "gpu:" + item["id"].get<std::string>()},
                                   {"type", "gpu"},
                                   {"name", item["title"]},
                                   {"minWidth", 5},
                                   {"minHeight", 5}});
            } else if (item["version"] == version) {
                models.push_back(
                    {{"id", item["id"]}, {"name", item["title"]}, {"format", "stmodel-" + label}});
            }
        }
    }
    Json init(const Json& p) {
        require(p.at("protocolVersion") == "1.0", "protocol_version");
        discover();
        initialized = true;
        return {{"protocolVersion", "1.0"},
                {"name", "Stellar Tide Engine " + label},
                {"version", label},
                {"capabilities",
                 {{"minWidth", 3},
                  {"minHeight", 3},
                  {"maxWidth", 10},
                  {"maxHeight", 10},
                  {"rectangular", false},
                  {"timeLimit", true},
                  {"maxSolutions", 16},
                  {"progress", true},
                  {"shuffle", true},
                  {"validate", true},
                  {"modelImport", true},
                  {"modelFolder", true},
                  {"modelExport", true}}},
                {"devices", devices},
                {"models", models},
                {"defaultModel", defaultModel}};
    }
    fs::path model(const std::string& id) {
        for (const auto& x : models)
            if (x["id"] == id)
                return modelPath(id);
        throw std::invalid_argument("model_id");
    }
    void start(const Json& id, const Json& p) {
        if (worker.joinable())
            worker.join();
        auto job = std::make_shared<Job>(id, p);
        job->dir = model(p.value("modelId", defaultModel));
        auto device = p.value("deviceId", std::string("cpu"));
        if (device != "cpu") {
            require(job->g.n >= 5, "device_id");
            for (auto& d : devices)
                if (d["id"] == device)
                    job->gpu = std::stoi(device.substr(4));
            require(job->gpu >= 0, "device_id");
        }
        current = id;
        stopping = false;
        busy = true;
        job->began = Clock::now();
        deadline = job->ms ? job->began + std::chrono::milliseconds(job->ms) : Clock::time_point::max();
        worker = std::thread([this, job] {
            try {
                try {
                    job->run();
                } catch (const Interrupted&) {
                }
                auto result = job->snapshot(stopping                   ? "stopped"
                                            : Clock::now() >= deadline ? "timeout"
                                                                       : "completed");
                busy = false;
                reply(job->id, result);
            } catch (const std::exception& e) {
                busy = false;
                error(job->id, -32010, e.what());
            }
        });
    }
    void handle(const std::string& line) {
        auto r = Json::parse(line, nullptr, false);
        if (r.is_discarded()) {
            error(nullptr, -32700, "Parse error");
            return;
        }
        if (!r.is_object() || !r.contains("jsonrpc") || r["jsonrpc"] != "2.0" || !r.contains("method") ||
            !r["method"].is_string() ||
            (r.contains("id") && !r["id"].is_number_integer() && (!r["id"].is_string() || r["id"] == ""))) {
            error(nullptr, -32600, "Invalid Request");
            return;
        }
        Json id = r.contains("id") ? r["id"] : Json(nullptr);
        auto fail = [&](int code, const std::string& message) {
            if (!id.is_null())
                error(id, code, message);
        };
        try {
            std::string method = r.at("method");
            Json p = r.value("params", Json::object());
            require(p.is_object(), "params");
            if (method == "stop") {
                bool accepted = busy && p.at("requestId") == current;
                if (accepted)
                    stopping = true;
                reply(id, {{"accepted", accepted}});
                return;
            }
            if (id.is_null())
                return;
            if (busy) {
                fail(-32001, "busy");
                return;
            }
            if (method == "initialize") {
                reply(id, init(p));
                return;
            }
            if (!initialized) {
                fail(-32002, "initialize_required");
                return;
            }
            if (method == "solve") {
                start(id, p);
                return;
            }
            if (method == "board.validate") {
                Position pos(p.at("board"));
                if (p.contains("path"))
                    pos.validate(p.at("path").get<std::string>());
                reply(id, {{"valid", true}});
                return;
            }
            if (method == "board.shuffle") {
                Grid g(size(p));
                std::vector<int> a(g.m);
                std::iota(a.begin(), a.end(), 0);
                std::mt19937 rnd(std::random_device{}());
                do {
                    std::shuffle(a.begin(), a.end(), rnd);
                } while (!g.solvable(g.parse(a)) || !g.md(g.parse(a)));
                reply(id, {{"width", g.n}, {"height", g.n}, {"tiles", a}});
                return;
            }
            if (method == "model.import" || method == "model.export") {
                auto file = fs::u8path(p.at("path").get<std::string>());
                require(file.is_absolute(), "absolute_path");
                if (method == "model.export") {
                    pack(model(p.at("modelId").get<std::string>()), file);
                    reply(id, {{"saved", true}});
                } else {
                    auto key = install(file, version);
                    discover();
                    reply(id, {{"modelId", key}, {"models", models}});
                }
                return;
            }
            fail(-32601, "Method not found");
        } catch (const Json::exception&) {
            fail(-32602, "params");
        } catch (const std::invalid_argument& e) {
            fail(-32602, e.what());
        } catch (const std::exception& e) {
            fail(-32010, e.what());
        }
    }
    void loop() {
        std::string line;
        while (std::getline(std::cin, line))
            handle(line);
        if (worker.joinable())
            worker.join();
    }
};
} // namespace uspi
