#include "ps2x_discord.h"

#if !defined(_WIN32)

void ps2xDiscordStart() {}
void ps2xDiscordStop() {}
void ps2xDiscordSetStage(const char *) {}

#else

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{
constexpr uint32_t kOpHandshake = 0;
constexpr uint32_t kOpFrame = 1;
constexpr uint32_t kOpClose = 2;
constexpr uint32_t kOpPing = 3;
constexpr uint32_t kOpPong = 4;

constexpr int kRetryIntervalSec = 15;
constexpr int kRateLimitSec = 15;
constexpr uint32_t kMaxFrameBytes = 64u * 1024u;

struct DiscordConfig
{
    bool enabled = false;
    std::string clientId;
    std::string largeImage = "logo";
    std::string largeText = "Ape Escape 3";
    std::string details = "Playing";
    std::string state;
    std::map<std::string, std::string> stageNames;
};

struct DiscordService
{
    std::mutex mu;
    std::condition_variable cv;
    std::thread worker;
    bool running = false;
    bool stopRequested = false;
    bool dirty = false;
    bool loggedConnected = false;
    bool loggedOff = false;

    DiscordConfig cfg;
    int64_t startTimestamp = 0;
    std::string dynamicState;
    bool hasDynamicState = false;
    uint64_t nonceCounter = 0;
};

DiscordService &svc()
{
    static DiscordService s;
    return s;
}

std::string trim(const std::string &s)
{
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos)
        return {};
    const size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string toLower(std::string s)
{
    for (char &c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool parseBool(const std::string &v)
{
    const std::string l = toLower(trim(v));
    return l == "1" || l == "true" || l == "yes" || l == "on";
}

std::string jsonEscape(const std::string &in, size_t maxBytes = 128)
{
    std::string out;
    out.reserve(in.size() + 8);
    size_t count = 0;
    for (unsigned char c : in)
    {
        if (count >= maxBytes)
            break;
        switch (c)
        {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (c < 0x20)
                continue;
            out.push_back(static_cast<char>(c));
            break;
        }
        ++count;
    }
    return out;
}

void logOffOnce(DiscordService &s, const char *reason)
{
    if (!s.loggedOff)
    {
        s.loggedOff = true;
        std::fprintf(stderr, "[discord] off: %s\n", reason);
        std::fflush(stderr);
    }
}

void logConnectedOnce(DiscordService &s)
{
    if (!s.loggedConnected)
    {
        s.loggedConnected = true;
        std::fprintf(stderr, "[discord] connected\n");
        std::fflush(stderr);
    }
}

bool loadConfig(DiscordConfig &out, std::string &offReason)
{
    std::ifstream in("discord.ini");
    if (!in)
    {
        offReason = "discord.ini not found";
        return false;
    }

    std::string line;
    std::string section;
    bool firstLine = true;
    while (std::getline(in, line))
    {
        if (firstLine)
        {
            firstLine = false;
            if (line.size() >= 3 &&
                static_cast<unsigned char>(line[0]) == 0xEF &&
                static_cast<unsigned char>(line[1]) == 0xBB &&
                static_cast<unsigned char>(line[2]) == 0xBF)
            {
                line.erase(0, 3);
            }
        }
        line = trim(line);
        if (line.empty() || line[0] == '#' || line[0] == ';')
            continue;
        if (line[0] == '[')
        {
            const size_t close = line.find(']');
            section = toLower(trim(line.substr(1, close == std::string::npos ? std::string::npos : close - 1)));
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos)
            continue;

        const std::string rawKey = trim(line.substr(0, eq));
        const std::string val = trim(line.substr(eq + 1));
        if (section.empty() || section == "discord")
        {
            const std::string key = toLower(rawKey);
            if (key == "enabled")
                out.enabled = parseBool(val);
            else if (key == "client_id")
                out.clientId = val;
            else if (key == "large_image")
                out.largeImage = val;
            else if (key == "large_text")
                out.largeText = val;
            else if (key == "details")
                out.details = val;
            else if (key == "state")
                out.state = val;
        }
        else if (section == "names")
        {
            if (!rawKey.empty() && !val.empty())
                out.stageNames[toLower(rawKey)] = val;
        }
    }

    if (!out.enabled)
    {
        offReason = "disabled in discord.ini";
        return false;
    }
    if (out.clientId.empty())
    {
        offReason = "empty client_id";
        return false;
    }
    return true;
}

bool writeAll(HANDLE pipe, const void *data, size_t size)
{
    const uint8_t *ptr = static_cast<const uint8_t *>(data);
    size_t remaining = size;
    while (remaining > 0)
    {
        DWORD written = 0;
        if (!WriteFile(pipe, ptr, static_cast<DWORD>(remaining), &written, nullptr) || written == 0)
            return false;
        ptr += written;
        remaining -= written;
    }
    return true;
}

bool sendFrame(HANDLE pipe, uint32_t opcode, const std::string &payload)
{
    if (pipe == INVALID_HANDLE_VALUE)
        return false;
    if (payload.size() > kMaxFrameBytes)
        return false;

    uint32_t header[2];
    header[0] = opcode;
    header[1] = static_cast<uint32_t>(payload.size());
    if (!writeAll(pipe, header, sizeof(header)))
        return false;
    if (!payload.empty() && !writeAll(pipe, payload.data(), payload.size()))
        return false;
    return true;
}

bool readExactNonBlocking(HANDLE pipe, void *dst, size_t size, int timeoutMs, const std::atomic<bool> *stopFlag)
{
    uint8_t *ptr = static_cast<uint8_t *>(dst);
    size_t remaining = size;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);

    while (remaining > 0)
    {
        if (stopFlag && stopFlag->load(std::memory_order_acquire))
            return false;

        DWORD avail = 0;
        if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &avail, nullptr))
            return false;

        if (avail == 0)
        {
            if (std::chrono::steady_clock::now() >= deadline)
                return false;
            Sleep(25);
            continue;
        }

        const DWORD toRead = static_cast<DWORD>((avail < remaining) ? avail : remaining);
        DWORD got = 0;
        if (!ReadFile(pipe, ptr, toRead, &got, nullptr) || got == 0)
            return false;
        ptr += got;
        remaining -= got;
    }
    return true;
}

bool readFrame(HANDLE pipe, uint32_t &opcode, std::string &payload, int timeoutMs, const std::atomic<bool> *stopFlag)
{
    uint32_t header[2] = {0, 0};
    if (!readExactNonBlocking(pipe, header, sizeof(header), timeoutMs, stopFlag))
        return false;
    opcode = header[0];
    const uint32_t len = header[1];
    if (len > kMaxFrameBytes)
        return false;
    payload.resize(len);
    if (len > 0 && !readExactNonBlocking(pipe, payload.data(), len, timeoutMs, stopFlag))
        return false;
    return true;
}

HANDLE connectDiscordPipe(const std::string &clientId, const std::atomic<bool> &stopFlag)
{
    const std::string handshake =
        std::string("{\"v\":1,\"client_id\":\"") + jsonEscape(clientId, 64) + "\"}";

    for (int i = 0; i < 10; ++i)
    {
        if (stopFlag.load(std::memory_order_acquire))
            return INVALID_HANDLE_VALUE;

        char pipeName[64];
        std::snprintf(pipeName, sizeof(pipeName), "\\\\.\\pipe\\discord-ipc-%d", i);
        HANDLE pipe = CreateFileA(
            pipeName,
            GENERIC_READ | GENERIC_WRITE,
            0,
            nullptr,
            OPEN_EXISTING,
            0,
            nullptr);
        if (pipe == INVALID_HANDLE_VALUE)
            continue;

        if (!sendFrame(pipe, kOpHandshake, handshake))
        {
            CloseHandle(pipe);
            continue;
        }

        uint32_t op = 0;
        std::string resp;
        if (!readFrame(pipe, op, resp, 2000, &stopFlag) || op != kOpFrame)
        {
            CloseHandle(pipe);
            continue;
        }
        return pipe;
    }
    return INVALID_HANDLE_VALUE;
}

// Drain any queued frames from Discord; returns false if the pipe disconnected.
bool pumpIncoming(HANDLE pipe, const std::atomic<bool> &stopFlag)
{
    for (;;)
    {
        DWORD avail = 0;
        if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &avail, nullptr))
            return false;
        if (avail < 8)
            return true;

        uint32_t op = 0;
        std::string payload;
        if (!readFrame(pipe, op, payload, 500, &stopFlag))
            return false;

        if (op == kOpClose)
            return false;
        if (op == kOpPing)
        {
            if (!sendFrame(pipe, kOpPong, payload))
                return false;
        }
    }
}

std::string buildSetActivityJson(
    const DiscordConfig &cfg,
    int64_t startTimestamp,
    const std::string &activeState,
    uint64_t nonce)
{
    const DWORD pid = GetCurrentProcessId();
    std::string json;
    json.reserve(512);
    json += "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":";
    json += std::to_string(pid);
    json += ",\"activity\":{";

    bool needComma = false;
    if (cfg.details.size() >= 2)
    {
        json += "\"details\":\"";
        json += jsonEscape(cfg.details);
        json += "\"";
        needComma = true;
    }

    if (activeState.size() >= 2)
    {
        if (needComma)
            json += ",";
        json += "\"state\":\"";
        json += jsonEscape(activeState);
        json += "\"";
        needComma = true;
    }

    if (needComma)
        json += ",";
    json += "\"timestamps\":{\"start\":";
    json += std::to_string(startTimestamp);
    json += "}";

    if (!cfg.largeImage.empty())
    {
        json += ",\"assets\":{\"large_image\":\"";
        json += jsonEscape(cfg.largeImage);
        json += "\"";
        if (cfg.largeText.size() >= 2)
        {
            json += ",\"large_text\":\"";
            json += jsonEscape(cfg.largeText);
            json += "\"";
        }
        json += "}";
    }

    json += "}},\"nonce\":\"ps2x-";
    json += std::to_string(nonce);
    json += "\"}";
    return json;
}

std::string buildClearActivityJson(uint64_t nonce)
{
    const DWORD pid = GetCurrentProcessId();
    return std::string("{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":") +
           std::to_string(pid) +
           ",\"activity\":null},\"nonce\":\"ps2x-" +
           std::to_string(nonce) + "\"}";
}

std::atomic<bool> g_stopAtomic{false};

void workerLoop()
{
    DiscordService &s = svc();
    HANDLE pipe = INVALID_HANDLE_VALUE;
    bool hasSentOnce = false;
    auto lastSend = std::chrono::steady_clock::time_point{};

    for (;;)
    {
        DiscordConfig cfgCopy;
        std::string activeState;
        int64_t startTs = 0;
        bool shouldSend = false;

        {
            std::unique_lock<std::mutex> lk(s.mu);
            if (s.stopRequested)
                break;
            cfgCopy = s.cfg;
            activeState = s.hasDynamicState ? s.dynamicState : s.cfg.state;
            startTs = s.startTimestamp;
            shouldSend = s.dirty;
        }

        if (pipe == INVALID_HANDLE_VALUE)
        {
            pipe = connectDiscordPipe(cfgCopy.clientId, g_stopAtomic);
            if (pipe != INVALID_HANDLE_VALUE)
            {
                logConnectedOnce(s);
                hasSentOnce = false;
                shouldSend = true;
                std::lock_guard<std::mutex> lk(s.mu);
                s.dirty = true;
            }
        }

        if (pipe != INVALID_HANDLE_VALUE)
        {
            if (!pumpIncoming(pipe, g_stopAtomic))
            {
                CloseHandle(pipe);
                pipe = INVALID_HANDLE_VALUE;
            }
        }

        if (pipe != INVALID_HANDLE_VALUE && shouldSend)
        {
            const auto now = std::chrono::steady_clock::now();
            const bool rateOk = !hasSentOnce ||
                                std::chrono::duration_cast<std::chrono::seconds>(now - lastSend).count() >= kRateLimitSec;
            if (rateOk)
            {
                uint64_t nonce = 0;
                {
                    std::lock_guard<std::mutex> lk(s.mu);
                    nonce = ++s.nonceCounter;
                    activeState = s.hasDynamicState ? s.dynamicState : s.cfg.state;
                    s.dirty = false;
                }

                const std::string payload = buildSetActivityJson(cfgCopy, startTs, activeState, nonce);
                if (sendFrame(pipe, kOpFrame, payload))
                {
                    hasSentOnce = true;
                    lastSend = now;
                    // Best-effort drain of the reply without blocking.
                    if (!pumpIncoming(pipe, g_stopAtomic))
                    {
                        CloseHandle(pipe);
                        pipe = INVALID_HANDLE_VALUE;
                    }
                }
                else
                {
                    CloseHandle(pipe);
                    pipe = INVALID_HANDLE_VALUE;
                }
            }
        }

        // Wait up to 15 seconds, waking early on stop or (when rate limit allows) on dirty state.
        std::unique_lock<std::mutex> lk(s.mu);
        if (s.stopRequested)
            break;

        auto waitDuration = std::chrono::seconds(kRetryIntervalSec);
        if (pipe != INVALID_HANDLE_VALUE && s.dirty && hasSentOnce)
        {
            const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::steady_clock::now() - lastSend);
            const auto rem = std::chrono::seconds(kRateLimitSec) - elapsed;
            if (rem.count() > 0)
                waitDuration = rem;
            else
                waitDuration = std::chrono::seconds(0);
        }

        if (waitDuration.count() > 0)
        {
            const bool isConnected = (pipe != INVALID_HANDLE_VALUE);
            s.cv.wait_for(lk, waitDuration, [&]() {
                if (s.stopRequested)
                    return true;
                if (isConnected && s.dirty)
                {
                    if (!hasSentOnce)
                        return true;
                    const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                        std::chrono::steady_clock::now() - lastSend);
                    return elapsed.count() >= kRateLimitSec;
                }
                return false;
            });
        }
    }

    if (pipe != INVALID_HANDLE_VALUE)
    {
        uint64_t nonce = 0;
        {
            std::lock_guard<std::mutex> lk(s.mu);
            nonce = ++s.nonceCounter;
        }
        sendFrame(pipe, kOpFrame, buildClearActivityJson(nonce));
        sendFrame(pipe, kOpClose, "{}");
        CloseHandle(pipe);
        pipe = INVALID_HANDLE_VALUE;
    }
}
} // namespace

void ps2xDiscordStart()
{
    DiscordService &s = svc();
    std::lock_guard<std::mutex> lk(s.mu);
    if (s.running)
        return;

    DiscordConfig cfg;
    std::string offReason;
    if (!loadConfig(cfg, offReason))
    {
        logOffOnce(s, offReason.c_str());
        return;
    }

    s.cfg = std::move(cfg);
    s.startTimestamp = std::chrono::duration_cast<std::chrono::seconds>(
                           std::chrono::system_clock::now().time_since_epoch())
                           .count();
    s.stopRequested = false;
    s.dirty = true;
    s.hasDynamicState = false;
    s.dynamicState.clear();
    g_stopAtomic.store(false, std::memory_order_release);

    s.running = true;
    s.worker = std::thread(workerLoop);
}

void ps2xDiscordStop()
{
    DiscordService &s = svc();
    std::thread toJoin;
    {
        std::lock_guard<std::mutex> lk(s.mu);
        if (!s.running)
            return;
        s.stopRequested = true;
        g_stopAtomic.store(true, std::memory_order_release);
        s.running = false;
        toJoin = std::move(s.worker);
    }
    s.cv.notify_all();
    if (toJoin.joinable())
        toJoin.join();
}

void ps2xDiscordSetStage(const char *stageName)
{
    DiscordService &s = svc();
    std::lock_guard<std::mutex> lk(s.mu);
    if (!s.running)
        return;

    std::string nextState;
    if (!stageName || stageName[0] == '\0')
    {
        nextState = "In menus";
    }
    else
    {
        const std::string key = toLower(trim(stageName));
        auto it = s.cfg.stageNames.find(key);
        nextState = (it != s.cfg.stageNames.end()) ? it->second : std::string(stageName);
    }

    if (!s.hasDynamicState || s.dynamicState != nextState)
    {
        s.dynamicState = std::move(nextState);
        s.hasDynamicState = true;
        s.dirty = true;
        s.cv.notify_all();
    }
}

#endif
