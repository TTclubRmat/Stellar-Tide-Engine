// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <filesystem>
#include <map>
#include <sstream>
#include <iomanip>
#include <fstream>
#include <windows.h>
namespace fs = std::filesystem;
std::string utf8(const std::wstring& w) {
    std::string out(WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr), 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, out.data(), int(out.size()), nullptr, nullptr);
    out.pop_back();
    return out;
}
std::string quote(const std::string& s) {
    std::string result = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\')
            result += '\\';
        result += c < 32 ? ' ' : c;
    }
    return result + '\"';
}
using Layout = std::map<std::string, unsigned>;
Layout layout(int v) {
    Layout q;
    auto grid = [&](std::string key, int ch, int lo, int hi) {
        q[key] = 75284;
        q[key + ".inv"] = 4 * (294 * ch + 5);
        for (int n = lo; n <= hi; n++)
            q[key + "." + std::to_string(n) + ".lut"] = 128 * n * n * n * n;
    };
    q["reverse5.bin"] = 770052;
    if (v == 54) {
        q["nnue5.bin"] = q["second5.bin"] = 744452;
        q["return5.bin"] = 770052;
        grid("grid6.bin", 32, 6, 6);
        grid("teacher6.bin", 32, 6, 6);
        grid("shared.bin", 32, 7, 10);
        grid("dual.bin", 64, 1, 0);
    } else if (v == 55) {
        q["guide5.bin"] = q["kept5.bin"] = q["control5.bin"] = 744452;
        grid("wide6.bin", 64, 6, 6);
        grid("control6.bin", 32, 6, 6);
        grid("fresh6.bin", 32, 6, 6);
        grid("keptL.bin", 32, 7, 10);
        grid("kept6.bin", 32, 6, 6);
        grid("controlL.bin", 32, 7, 10);
    } else
        throw std::runtime_error("model_format");
    return q;
}
int version(const fs::path& dir) {
    if (fs::is_regular_file(dir / "guide5.bin"))
        return 55;
    if (fs::is_regular_file(dir / "nnue5.bin"))
        return 54;
    throw std::runtime_error("model_format");
}
void checkWeights(const std::vector<float>& data) {
    for (float x : data)
        if ((std::bit_cast<unsigned>(x) & 0x7fffffff) > std::bit_cast<unsigned>(10000.f))
            throw std::runtime_error("model_value");
}
std::vector<float> readWeights(const fs::path& f, unsigned bytes) {
    if (!fs::exists(f) || fs::file_size(f) != bytes)
        throw std::runtime_error("model_size");
    std::vector<float> a(bytes / 4);
    if (!std::ifstream(f, std::ios::binary).read((char*)a.data(), bytes))
        throw std::runtime_error("model_read");
    checkWeights(a);
    return a;
}
fs::path modelPath(const std::string& id) {
    if (id.empty() || id.size() > 64 ||
        id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") !=
            std::string::npos)
        throw std::runtime_error("model_id");
    return fs::path("Models") / id / "cpu";
}
std::string title(const std::string& id) {
    if (id == "v5_5_001")
        return "5.5";
    if (id == "v5_4_001")
        return "5.4";
    std::string s;
    std::ifstream f(modelPath(id).parent_path() / "name.txt");
    if (!std::getline(f, s) || s.empty())
        return id;
    return s;
}
// Data-only STPM packages. Binary sections have fixed order and lengths, no paths.
void pack(fs::path dir, const fs::path& to) {
    if (fs::is_directory(dir / "cpu"))
        dir /= "cpu";
    int v = version(dir);
    std::ostringstream buffer;
    buffer.write("STPM0001", 8);
    buffer.put(char(v));
    for (auto& [key, n] : layout(v)) {
        auto a = readWeights(dir / key, n);
        buffer.write((char*)a.data(), n);
    }
    auto data = buffer.str();
    if (fs::exists(to))
        throw std::runtime_error("file_exists");
    std::ofstream out(to, std::ios::binary);
    if (!(out.write(data.data(), data.size()).flush()))
        throw std::runtime_error("write_failed");
}
std::string install(fs::path path, int expected) {
    std::map<std::string, std::vector<float>> data;
    if (fs::is_directory(path)) {
        auto dir = fs::is_directory(path / "cpu") ? path / "cpu" : path;
        if (version(dir) != expected)
            throw std::runtime_error("model_format");
        for (auto& [key, n] : layout(expected))
            data[key] = readWeights(dir / key, n);
        if (path.filename() == "cpu")
            path = path.parent_path();
    } else {
        std::ifstream in(path, std::ios::binary);
        char sig[8];
        if (!in.read(sig, 8) || memcmp(sig, "STPM0001", 8) || in.get() != expected)
            throw std::runtime_error("model_format");
        for (auto& [key, n] : layout(expected)) {
            auto& a = data[key];
            a.resize(n / 4);
            if (!in.read((char*)a.data(), n))
                throw std::runtime_error("model_size");
            checkWeights(a);
        }
        if (in.peek() != EOF)
            throw std::runtime_error("model_size");
    }
    std::string id = "local_" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
    auto out = modelPath(id);
    if (!fs::create_directories(out))
        throw std::runtime_error("write_failed");
    for (auto& [key, a] : data) {
        std::ofstream f(out / key, std::ios::binary);
        if (!f.write((char*)a.data(), a.size() * 4).flush())
            throw std::runtime_error("write_failed");
    }
    if (!(std::ofstream(out.parent_path() / "name.txt")
          << utf8((fs::is_directory(path) ? path.filename() : path.stem()).wstring()))
             .flush())
        throw std::runtime_error("write_failed");
    return id;
}
