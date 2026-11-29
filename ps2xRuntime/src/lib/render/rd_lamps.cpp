// FEAT-LAMP
#include "rd_lamps.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>

extern void ps2xSafeLog(const char *fmt, ...);

namespace
{
std::mutex g_lampsMutex;
std::vector<RdLamp> g_lamps;
int g_selected = -1;
bool g_unsaved = false;
std::string g_stage;
std::string g_filePath;
bool g_fileExists = false;
std::filesystem::file_time_type g_fileMtime{};

std::filesystem::path getLampsDir()
{
    const char *envDir = std::getenv("PS2X_ENH_DIR");
    if (envDir && envDir[0] != '\0')
        return std::filesystem::path(envDir);
    return std::filesystem::path("enhanced/levels");
}

std::string trimStr(const std::string &s)
{
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a])))
        ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])))
        --b;
    return s.substr(a, b - a);
}

void loadLampsLocked(const std::filesystem::path &path)
{
    g_lamps.clear();
    g_filePath = path.string();

    std::error_code ec;
    g_fileExists = !path.empty() && std::filesystem::exists(path, ec);
    g_fileMtime = g_fileExists ? std::filesystem::last_write_time(path, ec) : std::filesystem::file_time_type{};

    if (g_fileExists)
    {
        std::ifstream f(path);
        std::string line;
        while (std::getline(f, line) && g_lamps.size() < kRdMaxLamps)
        {
            std::string t = trimStr(line);
            if (t.empty() || t[0] == '#' || t[0] == ';')
                continue;
            const size_t eq = t.find('=');
            if (eq == std::string::npos)
                continue;
            const std::string key = trimStr(t.substr(0, eq));
            if (key != "lamp")
                continue;
            const std::string val = trimStr(t.substr(eq + 1));
            RdLamp l;
            if (std::sscanf(val.c_str(), "%f,%f,%f,%f,%f,%f,%f,%f",
                            &l.pos[0], &l.pos[1], &l.pos[2],
                            &l.color[0], &l.color[1], &l.color[2],
                            &l.intensity, &l.radius) == 8)
            {
                g_lamps.push_back(l);
            }
        }
    }

    g_selected = g_lamps.empty() ? -1 : 0;
    g_unsaved = false;
    ps2xSafeLog("[lamp] loaded n=%zu file=%s\n", g_lamps.size(), g_filePath.c_str());
}
} // namespace

void ps2xLampsTick(const std::string &stageName)
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    const std::filesystem::path path = stageName.empty() ? std::filesystem::path()
                                                         : (getLampsDir() / (stageName + ".lights.ini"));
    if (stageName != g_stage)
    {
        g_stage = stageName;
        loadLampsLocked(path);
        return;
    }
    if (path.empty())
        return;

    std::error_code ec;
    const bool ex = std::filesystem::exists(path, ec);
    const auto mt = ex ? std::filesystem::last_write_time(path, ec) : std::filesystem::file_time_type{};
    if (ex != g_fileExists || mt != g_fileMtime)
        loadLampsLocked(path);
}

RdLampSnapshot ps2xLampsSnapshot()
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    RdLampSnapshot out;
    out.lamps = g_lamps;
    out.selected = g_selected;
    out.unsaved = g_unsaved;
    out.stage = g_stage;
    out.filePath = g_filePath;
    return out;
}

int ps2xLampsAddAt(const float pos[3])
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (g_lamps.size() >= kRdMaxLamps)
        return -1;
    RdLamp l;
    l.pos[0] = pos[0];
    l.pos[1] = pos[1];
    l.pos[2] = pos[2];
    g_lamps.push_back(l);
    g_selected = static_cast<int>(g_lamps.size()) - 1;
    g_unsaved = true;
    ps2xSafeLog("[lamp] add n=%zu\n", g_lamps.size());
    return g_selected;
}

bool ps2xLampsSelect(int index)
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < 0 || index >= static_cast<int>(g_lamps.size()))
        return false;
    g_selected = index;
    return true;
}

bool ps2xLampsUpdate(int index, const RdLamp &lamp)
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < 0 || index >= static_cast<int>(g_lamps.size()))
        return false;
    g_lamps[index] = lamp;
    g_unsaved = true;
    return true;
}

bool ps2xLampsDelete(int index)
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (index < 0 || index >= static_cast<int>(g_lamps.size()))
        return false;
    g_lamps.erase(g_lamps.begin() + index);
    if (g_lamps.empty())
        g_selected = -1;
    else if (g_selected >= static_cast<int>(g_lamps.size()))
        g_selected = static_cast<int>(g_lamps.size()) - 1;
    g_unsaved = true;
    return true;
}

bool ps2xLampsSave()
{
    std::lock_guard<std::mutex> lock(g_lampsMutex);
    if (g_stage.empty())
        return false;

    const std::filesystem::path dir = getLampsDir();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const std::filesystem::path path = dir / (g_stage + ".lights.ini");

    std::ofstream f(path, std::ios::trunc);
    if (!f.is_open())
        return false;

    f << "# Lamps for " << g_stage << "\n";
    for (const RdLamp &l : g_lamps)
    {
        char buf[256];
        std::snprintf(buf, sizeof(buf), "lamp=%.3f,%.3f,%.3f,%.4f,%.4f,%.4f,%.4f,%.3f\n",
                      l.pos[0], l.pos[1], l.pos[2],
                      l.color[0], l.color[1], l.color[2],
                      l.intensity, l.radius);
        f << buf;
    }
    f.flush();
    if (!f)
        return false;

    g_filePath = path.string();
    g_fileExists = std::filesystem::exists(path, ec);
    g_fileMtime = g_fileExists ? std::filesystem::last_write_time(path, ec) : std::filesystem::file_time_type{};
    g_unsaved = false;
    ps2xSafeLog("[lamp] saved n=%zu file=%s\n", g_lamps.size(), g_filePath.c_str());
    return true;
}
