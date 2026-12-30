// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <d3d11.h>
#include <d3dkmthk.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include "model.h"

using Microsoft::WRL::ComPtr;
inline void ok(HRESULT h) {
    if (FAILED(h))
        throw std::runtime_error("gpu_failure_" + std::to_string(unsigned(h)));
}
inline ComPtr<IDXGIFactory1> factory() {
    ComPtr<IDXGIFactory1> f;
    ok(CreateDXGIFactory1(IID_PPV_ARGS(&f)));
    return f;
}
inline bool displayOnly(LUID id) {
    D3DKMT_OPENADAPTERFROMLUID open{};
    open.AdapterLuid = id;
    if (D3DKMTOpenAdapterFromLuid(&open))
        return false;
    D3DKMT_ADAPTERTYPE type{};
    D3DKMT_QUERYADAPTERINFO query{open.hAdapter, KMTQAITYPE_ADAPTERTYPE, &type, sizeof(type)};
    bool skip = !D3DKMTQueryAdapterInfo(&query) && !type.RenderSupported;
    D3DKMT_CLOSEADAPTER close{open.hAdapter};
    D3DKMTCloseAdapter(&close);
    return skip;
}
inline void catalog(std::ostream& out = std::cout) {
    for (auto& d : fs::directory_iterator("Models")) {
        std::string id = utf8(d.path().filename().wstring());
        if (!d.is_directory() ||
            id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") !=
                std::string::npos ||
            id.size() > 64)
            continue;
        auto dir = modelPath(id);
        if (!fs::exists(dir / "guide5.bin") && !fs::exists(dir / "nnue5.bin"))
            continue;
        int v = version(dir);
        out << "{\"kind\":\"model\",\"id\":" << quote(id) << ",\"title\":" << quote(title(id))
            << ",\"version\":" << v << "}\n";
    }
    auto f = factory();
    std::vector<LUID> devices;
    for (UINT i = 0;; i++) {
        ComPtr<IDXGIAdapter1> a;
        auto hr = f->EnumAdapters1(i, &a);
        if (hr == DXGI_ERROR_NOT_FOUND)
            break;
        ok(hr);
        DXGI_ADAPTER_DESC1 info{};
        ok(a->GetDesc1(&info));
        if ((info.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) || displayOnly(info.AdapterLuid))
            continue;
        if (std::any_of(devices.begin(), devices.end(), [&](LUID d) {
                return d.HighPart == info.AdapterLuid.HighPart && d.LowPart == info.AdapterLuid.LowPart;
            }))
            continue;
        devices.push_back(info.AdapterLuid);
        D3D_FEATURE_LEVEL level;
        if (FAILED(D3D11CreateDevice(a.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0,
                                     D3D11_SDK_VERSION, nullptr, &level, nullptr)) ||
            level < D3D_FEATURE_LEVEL_11_0)
            continue;
        out << "{\"kind\":\"gpu\",\"id\":\"" << i << "\",\"title\":" << quote(utf8(info.Description))
            << "}\n";
    }
}
namespace fourth {
// Evaluate every legal child on the selected adapter in one dispatch per depth.
// The CPU still owns duplicate detection, trace reconstruction and certification.
#include "build/net5.h"
#include "build/net6.h"
#include "build/net7.h"
#include "build/net8.h"
#include "build/net9.h"
#include "build/net10.h"
inline thread_local int adapterIndex = 0;
inline thread_local uint64_t evalCount = 0;
class DeviceNet {
    const Grid& g;
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11Buffer> input, output, readback, weights;
    ComPtr<ID3D11ShaderResourceView> inp, param;
    ComPtr<ID3D11UnorderedAccessView> dest;
    ComPtr<ID3D11ComputeShader> kernel;
    std::vector<float> values, old, pending;
    std::vector<unsigned> map;
    unsigned capacity = 0, rows = 0;
    unsigned* data = nullptr;
    std::vector<float> parameters(const std::string& file) {
        if (g.n == 5)
            return readWeights(file, 744452);
        auto embed = readWeights(file + "." + std::to_string(g.n) + ".lut", g.m * g.m * 32 * 4);
        std::vector<float> lut(g.m * g.m * 9 * 96);
        for (int c : {64, 32}) {
            auto w = readWeights(file + (c == 64 ? "" : ".inv"), (294 * c + 5) * 4);
            float* start = lut.data() + (c == 64 ? 0 : g.m * g.m * 9 * 64);
            for (int p = 0; p < g.m * g.m; p++) {
                if (!(p & 63))
                    slide::checkpoint();
                for (int k = 0; k < 9; k++) {
                    float* line = start + (p * 9 + k) * c;
                    for (int f = 0; f < 32; f++) {
                        float a = embed[p * 32 + f];
                        for (int j = 0; j < c; j++)
                            line[j] += a * w[(k * 32 + f) * c + j];
                    }
                }
            }
            lut.insert(lut.end(), w.begin() + 288 * c, w.end());
        }
        return lut;
    }
    void reserve(unsigned n) {
        if (n <= capacity)
            return;
        capacity = n;
        D3D11_BUFFER_DESC b{};
        b.ByteWidth = 4 * n * (2 * g.m + 5);
        b.Usage = D3D11_USAGE_DYNAMIC;
        b.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        b.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        b.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        b.StructureByteStride = 4;
        ok(dev->CreateBuffer(&b, nullptr, input.ReleaseAndGetAddressOf()));
        ok(dev->CreateShaderResourceView(input.Get(), nullptr, inp.ReleaseAndGetAddressOf()));
        b.ByteWidth = n * 20;
        b.Usage = D3D11_USAGE_DEFAULT;
        b.CPUAccessFlags = 0;
        b.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
        ok(dev->CreateBuffer(&b, nullptr, output.ReleaseAndGetAddressOf()));
        ok(dev->CreateUnorderedAccessView(output.Get(), nullptr, dest.ReleaseAndGetAddressOf()));
        b.Usage = D3D11_USAGE_STAGING;
        b.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        b.BindFlags = b.MiscFlags = b.StructureByteStride = 0;
        ok(dev->CreateBuffer(&b, nullptr, readback.ReleaseAndGetAddressOf()));
        ctx->CSSetUnorderedAccessViews(0, 1, dest.GetAddressOf(), nullptr);
        values.resize(n * 5);
    }
    void begin() {
        rows = 0;
        D3D11_MAPPED_SUBRESOURCE m{};
        ok(ctx->Map(input.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m));
        data = (unsigned*)m.pData;
    }
    void put(const Board& b) {
        auto out = data + (rows++) * (2 * g.m + 5);
        out[0] = b.b;
        for (int d = 0; d < 4; d++) {
            int p = g.next[b.b][d];
            out[1 + d] = p < 0 ? g.m - 1 : b.a[p] - 1;
        }
        for (int i = 0; i < g.m; i++) {
            int t = b.a[i];
            out[5 + i] = i * g.m + t;
            out[5 + g.m + (t ? t - 1 : g.m - 1)] = t ? i * g.m + t : g.m * g.m;
        }
    }
    void predict() {
        ctx->Unmap(input.Get(), 0);
        if (!rows)
            return;
        ctx->CSSetShaderResources(1, 1, inp.GetAddressOf());
        ctx->Dispatch(rows, 1, 1);
        ctx->CopyResource(readback.Get(), output.Get());
        D3D11_MAPPED_SUBRESOURCE m{};
        ok(ctx->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &m));
        memcpy(values.data(), m.pData, rows * 20);
        ctx->Unmap(readback.Get(), 0);
        evalCount += rows;
    }
    static void logits(const float* x, float* p) {
        float m = *std::max_element(x, x + 4);
        float z = 0;
        for (int d = 0; d < 4; d++)
            z += std::exp(x[d] - m);
        for (int d = 0; d < 4; d++)
            p[d] = (x[d] - m) - std::log(z);
    }

  public:
    DeviceNet(const Grid& grid, const std::string& file) : g(grid) {
        ComPtr<IDXGIAdapter1> a;
        ok(factory()->EnumAdapters1(adapterIndex, &a));
        D3D_FEATURE_LEVEL level;
        ok(D3D11CreateDevice(a.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                             &dev, &level, &ctx));
        switch (g.n) {
        case 5:
            ok(dev->CreateComputeShader(net5, sizeof(net5), nullptr, &kernel));
            break;
        case 6:
            ok(dev->CreateComputeShader(net6, sizeof(net6), nullptr, &kernel));
            break;
        case 7:
            ok(dev->CreateComputeShader(net7, sizeof(net7), nullptr, &kernel));
            break;
        case 8:
            ok(dev->CreateComputeShader(net8, sizeof(net8), nullptr, &kernel));
            break;
        case 9:
            ok(dev->CreateComputeShader(net9, sizeof(net9), nullptr, &kernel));
            break;
        case 10:
            ok(dev->CreateComputeShader(net10, sizeof(net10), nullptr, &kernel));
            break;
        }
        ctx->CSSetShader(kernel.Get(), nullptr, 0);
        auto lut = parameters(file);
        D3D11_BUFFER_DESC b{};
        b.ByteWidth = UINT(4 * lut.size());
        b.Usage = D3D11_USAGE_IMMUTABLE;
        b.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        b.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        b.StructureByteStride = 4;
        D3D11_SUBRESOURCE_DATA d{lut.data()};
        ok(dev->CreateBuffer(&b, &d, &weights));
        ok(dev->CreateShaderResourceView(weights.Get(), nullptr, &param));
        ctx->CSSetShaderResources(0, 1, param.GetAddressOf());
    }
    float init(const Board& s, int width, float* p) {
        reserve(width * 4);
        old.resize(width);
        pending.resize(width);
        map.resize(width * 4);
        begin();
        put(s);
        predict();
        logits(values.data() + 1, p);
        return old[0] = values[0];
    }
    template <class Layer> void evaluate(const Layer& layer, int count) {
        begin();
        for (int i = 0; i < count; i++) {
            auto& node = layer[i];
            for (int d = 0; d < 4; d++) {
                int next = g.next[node.board.b][d];
                if (next < 0 || next == node.prev)
                    continue;
                Board b = node.board;
                g.step(b, d);
                map[4 * i + d] = rows * 5;
                put(b);
            }
        }
        predict();
    }
    float delta(int row, int, int d, int) const { return values[map[4 * row + d]] - old[row]; }
    void keep(int row, int id, int, int, int, float* p) {
        auto* q = values.data() + map[id];
        pending[row] = *q;
        logits(q + 1, p);
    }
    void advance() { old.swap(pending); }
};
} // namespace fourth
