// SPDX-License-Identifier: AGPL-3.0-only
#define NOMINMAX
#include "native_core.h"
#include "nextgen/cpu.h"
#include "gpu.h"
using namespace fourth;
struct Solver {
    int n, gpu, ver;
    Grid grid;

    std::unique_ptr<NextCpu> modern;
    std::unique_ptr<CpuSearch> classic;
    std::string file;
    Solver(int size, int adapter, const fs::path& dir) : n(size), gpu(adapter), ver(version(dir)), grid(n) {
        if (n < 5)
            return;
        if (ver == 55)
            modern = std::make_unique<NextCpu>(dir, n, false);
        else
            classic = std::make_unique<CpuSearch>(dir.string(), n, false);
        file = (dir / (ver == 55 ? (n == 5   ? "guide5.bin"
                                    : n == 6 ? "control6.bin"
                                             : "keptL.bin")
                                 : (n == 5   ? "nnue5.bin"
                                    : n == 6 ? "grid6.bin"
                                             : "shared.bin")))
                   .string();
    }

    template <class Report> void solve(const std::vector<int>& a, Report publish, std::string incumbent) {
        auto b = grid.parse(a);
        checkpoint();
        Engine exact(n, "");
        auto cycle = exact.cycle(a);
        if (!cycle.empty()) {
            publish(cycle, 0, 0);
            if (cycle.size() < incumbent.size())
                incumbent = cycle;
        }
        auto proof = std::async(std::launch::async, [&] {
            auto [path, h, used] = exact.prove(a, 148976, incumbent);
            publish(path, h, 0);
        });
        std::future<void> extra;
        if (gpu >= 0)
            extra = std::async(std::launch::async, [&] {
                checkpoint();
                adapterIndex = gpu;
                NativeBeam<DeviceNet> device(grid, file);
                evalCount = 0;
                constexpr int widths[] = {1280, 176, 128, 96, 72, 56};
                Params p{widths[n - 5], 1.08f, .54f, .88f, .26f, 1.2f, .32f, false, 71};
                auto route = device.solve(b, p, std::min(4 * grid.md(b) + 200, int(incumbent.size())));
                publish(route, 0, evalCount);
            });
        CpuSearch* cpu = modern ? static_cast<CpuSearch*>(modern.get()) : classic.get();
        auto [path, method] = cpu->route(a, cycle, [&](const std::string& s) { publish(s, 0, 0); });
        publish(path, 0, 0);
        proof.get();
        if (extra.valid())
            extra.get();
    }
};

#include "uspi.h"

int wmain() {
    try {
        wchar_t path[32768], ver[8]{};
        if (!GetModuleFileNameW(nullptr, path, 32768) || !LoadStringW(nullptr, 101, ver, 8))
            throw std::runtime_error("engine_version");
        fs::current_path(fs::path(path).parent_path());
        std::cin.tie(nullptr);
        uspi::Session(_wtoi(ver)).loop();
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << std::endl;
        return 1;
    }
}
