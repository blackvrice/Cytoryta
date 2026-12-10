#pragma once
// 벤치마크 공용 도구. 측정 방식은 Genesyra bench/BenchUtil.hpp 와 같다: 같은 측정을 repeats 번 반복해 중앙값을 쓴다.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace cybench {

struct Result {
    std::string implementation; // "cytoryta" | "genesyra"
    std::string scenario;
    std::string params;
    std::string metric;
    double value = 0;
};

struct Context {
    bool quick = false;
    int repeats = 5;
    std::vector<Result> results;
};

inline Context parseArgs(int argc, char** argv, std::string* jsonOut) {
    Context ctx;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--quick") == 0) {
            ctx.quick = true;
            ctx.repeats = 1;
        } else if (std::strcmp(argv[i], "--repeats") == 0 && i + 1 < argc) {
            ctx.repeats = std::max(1, std::atoi(argv[++i]));
        } else if (std::strcmp(argv[i], "--json") == 0 && i + 1 < argc) {
            *jsonOut = argv[++i];
        }
    }
    return ctx;
}

inline std::vector<double> measure(int repeats, const std::function<void()>& fn) {
    std::vector<double> ns;
    ns.reserve(static_cast<std::size_t>(repeats));
    for (int i = 0; i < repeats; ++i) {
        const auto t0 = std::chrono::steady_clock::now();
        fn();
        const auto t1 = std::chrono::steady_clock::now();
        ns.push_back(static_cast<double>(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()));
    }
    return ns;
}

inline double median(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    const std::size_t n = v.size();
    return n == 0 ? 0.0 : (n % 2 == 1 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0);
}

template <class T>
inline void doNotOptimize(const T& value) {
#if defined(_MSC_VER) && !defined(__clang__)
    static volatile const void* sink;
    sink = &value;
#else
    asm volatile("" : : "r,m"(value) : "memory");
#endif
}

inline void writeJson(const Context& ctx, const std::string& path) {
    if (path.empty()) {
        return;
    }
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (f == nullptr) {
        std::fprintf(stderr, "cannot write %s\n", path.c_str());
        return;
    }
    std::fprintf(f, "[\n");
    for (std::size_t i = 0; i < ctx.results.size(); ++i) {
        const Result& r = ctx.results[i];
        std::fprintf(f, "  {\"implementation\": \"%s\", \"scenario\": \"%s\", \"params\": \"%s\", \"metric\": \"%s\", \"value\": %.4f}%s\n",
                     r.implementation.c_str(), r.scenario.c_str(), r.params.c_str(), r.metric.c_str(), r.value,
                     i + 1 == ctx.results.size() ? "" : ",");
    }
    std::fprintf(f, "]\n");
    std::fclose(f);
}

} // namespace cybench
