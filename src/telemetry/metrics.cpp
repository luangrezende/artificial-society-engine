#include "telemetry/metrics.hpp"

#include <algorithm>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#else
#include <dlfcn.h>
#include <sys/resource.h>
#include <sys/utsname.h>
#include <fstream>
#include <unistd.h>
#endif

namespace ase {

void LatencyStats::add(double ms) {
    std::lock_guard lk(mu_);
    if (samples_.size() < window_) samples_.push_back(ms);
    else samples_[next_] = ms;
    next_ = (next_ + 1) % window_;
    ++count_;
    sum_ += ms;
    max_ = std::max(max_, ms);
}

LatencyStats::Summary LatencyStats::summary() const {
    std::vector<double> v;
    Summary s;
    {
        std::lock_guard lk(mu_);
        v = samples_;
        s.count = count_;
        s.mean = count_ ? sum_ / static_cast<double>(count_) : 0;
        s.max = max_;
    }
    if (v.empty()) return s;
    std::sort(v.begin(), v.end());
    auto at = [&](double p) { return v[std::min(v.size() - 1, static_cast<std::size_t>(p * static_cast<double>(v.size() - 1) + 0.5))]; };
    s.p50 = at(0.50);
    s.p95 = at(0.95);
    s.p99 = at(0.99);
    return s;
}

void LatencyStats::reset() {
    std::lock_guard lk(mu_);
    samples_.clear();
    next_ = 0;
    count_ = 0;
    sum_ = max_ = 0;
}

const char* to_string(Subsystem s) {
    static constexpr const char* names[] = {"needs", "perception", "cognition", "actions", "economy", "memory", "persistence"};
    return names[static_cast<std::size_t>(s)];
}

ProcessStats process_stats() {
    ProcessStats p;
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) p.rss_mb = static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
    FILETIME c, e, k, u;
    if (GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) {
        auto to_s = [](FILETIME f) { return static_cast<double>((static_cast<std::uint64_t>(f.dwHighDateTime) << 32) | f.dwLowDateTime) / 1e7; };
        p.cpu_seconds = to_s(k) + to_s(u);
    }
#else
    std::ifstream f("/proc/self/status");
    std::string key;
    while (f >> key) {
        if (key == "VmRSS:") { double kb; f >> kb; p.rss_mb = kb / 1024.0; break; }
    }
    rusage ru{};
    if (getrusage(RUSAGE_SELF, &ru) == 0)
        p.cpu_seconds = ru.ru_utime.tv_sec + ru.ru_stime.tv_sec + (ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1e6;
#endif
    return p;
}

namespace {

struct NvmlMemory { unsigned long long total, free, used; };
struct NvmlUtil { unsigned int gpu, memory; };
using NvmlInit = int (*)();
using NvmlGetHandle = int (*)(unsigned int, void**);
using NvmlGetMemory = int (*)(void*, NvmlMemory*);
using NvmlGetUtil = int (*)(void*, NvmlUtil*);
using NvmlGetName = int (*)(void*, char*, unsigned int);

struct Nvml {
    bool ok = false;
    void* device = nullptr;
    NvmlGetMemory mem = nullptr;
    NvmlGetUtil util = nullptr;
    std::string name;

    Nvml() {
#ifdef _WIN32
        HMODULE lib = LoadLibraryA("nvml.dll");
        if (!lib) return;
        auto sym = [&](const char* n) { return reinterpret_cast<void*>(GetProcAddress(lib, n)); };
#else
        void* lib = dlopen("libnvidia-ml.so.1", RTLD_NOW);
        if (!lib) return;
        auto sym = [&](const char* n) { return dlsym(lib, n); };
#endif
        auto init = reinterpret_cast<NvmlInit>(sym("nvmlInit_v2"));
        auto handle = reinterpret_cast<NvmlGetHandle>(sym("nvmlDeviceGetHandleByIndex_v2"));
        mem = reinterpret_cast<NvmlGetMemory>(sym("nvmlDeviceGetMemoryInfo"));
        util = reinterpret_cast<NvmlGetUtil>(sym("nvmlDeviceGetUtilizationRates"));
        auto get_name = reinterpret_cast<NvmlGetName>(sym("nvmlDeviceGetName"));
        if (!init || !handle || !mem || !util || init() != 0 || handle(0, &device) != 0) return;
        char buf[96] = {};
        if (get_name && get_name(device, buf, sizeof(buf)) == 0) name = buf;
        ok = true;
    }
};

}  // namespace

GpuStats gpu_stats() {
    static Nvml nvml;
    GpuStats g;
    if (!nvml.ok) return g;
    NvmlMemory m{};
    NvmlUtil u{};
    if (nvml.mem(nvml.device, &m) != 0) return g;
    nvml.util(nvml.device, &u);
    g.available = true;
    g.used_mb = static_cast<double>(m.used) / (1024.0 * 1024.0);
    g.total_mb = static_cast<double>(m.total) / (1024.0 * 1024.0);
    g.utilization = u.gpu;
    g.name = nvml.name;
    return g;
}

SystemInfo system_info() {
    SystemInfo s;
    s.logical_cores = std::thread::hardware_concurrency();
#ifdef _WIN32
    char buf[256] = {};
    DWORD size = sizeof(buf);
    if (RegGetValueA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "ProcessorNameString",
                     RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS)
        s.cpu = buf;
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) s.ram_gb = static_cast<double>(ms.ullTotalPhys) / (1024.0 * 1024.0 * 1024.0);
    s.os = "Windows";
#else
    std::ifstream f("/proc/cpuinfo");
    std::string line;
    while (std::getline(f, line))
        if (line.rfind("model name", 0) == 0) { s.cpu = line.substr(line.find(':') + 2); break; }
    s.ram_gb = static_cast<double>(sysconf(_SC_PHYS_PAGES)) * sysconf(_SC_PAGE_SIZE) / (1024.0 * 1024.0 * 1024.0);
    utsname u{};
    if (uname(&u) == 0) s.os = std::string(u.sysname) + " " + u.release;
#endif
    while (!s.cpu.empty() && s.cpu.back() == ' ') s.cpu.pop_back();
    return s;
}

}  // namespace ase
