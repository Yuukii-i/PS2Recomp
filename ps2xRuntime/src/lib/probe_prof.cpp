#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#endif

#include <thread>
#include <atomic>
#include <mutex> // PROBE-STALL2
#include <unordered_map>
#include <vector>
#include <string>
#include <chrono>
#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>

static const std::chrono::steady_clock::time_point s_probeOrigin = std::chrono::steady_clock::now(); // PROBE-STALL2

extern "C" double ps2xProbeNowMs() // PROBE-STALL2
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s_probeOrigin).count(); // PROBE-STALL2
}

extern std::atomic<uint32_t> g_movieGetPictureCount;

namespace probe_ae {
    void bhLog(const char *fmt, ...);
    uint64_t getCeDeliveredVblanks();

#ifdef _WIN32
    static std::atomic<bool> s_cgSamplerStarted{false};
    static std::atomic<DWORD> s_cgMainGuestThreadId{0};

    void recordMainGuestThread() {
        s_cgMainGuestThreadId.store(GetCurrentThreadId(), std::memory_order_relaxed);
    }

    struct CgThreadAgg {
        uint64_t totalSamples = 0;
        std::unordered_map<std::string, uint64_t> leafCounts;
    };

    struct LineInfoResult {
        std::string fullPath;
        std::string baseAndLine;
        bool isProjectSource = false;
    };

    static std::string shortenSymbolName(const std::string &raw) {
        // Strip template arguments inside '<...>' or backticks '`...`'
        std::string s;
        s.reserve(raw.size());
        int angleDepth = 0;
        int backtickDepth = 0;
        for (char c : raw) {
            if (c == '<') {
                angleDepth++;
                continue;
            } else if (c == '>') {
                if (angleDepth > 0) angleDepth--;
                continue;
            } else if (c == '`') {
                if (backtickDepth == 0) backtickDepth = 1;
                else backtickDepth = 0;
                continue;
            }
            if (angleDepth == 0 && backtickDepth == 0) {
                s.push_back(c);
            }
        }
        if (s.empty()) s = raw;
        if (s.size() > 60) {
            s.resize(60);
        }
        return s;
    }

    static void cgInitSymbols(HANDLE hProc, const char *logTag, bool runSelfTest) {
        char exePath[MAX_PATH] = {};
        GetModuleFileNameA(NULL, exePath, MAX_PATH);

        char exeDir[MAX_PATH] = {};
        strncpy(exeDir, exePath, sizeof(exeDir) - 1);
        char *lastSlash = strrchr(exeDir, '\\');
        if (lastSlash) {
            *lastSlash = '\0';
        } else {
            strcpy(exeDir, ".");
        }

        char searchPath[MAX_PATH * 3] = {};
        snprintf(searchPath, sizeof(searchPath), "%s;%s\\..;.", exeDir, exeDir);

        char pdbPath[MAX_PATH] = {};
        strncpy(pdbPath, exePath, sizeof(pdbPath) - 1);
        char *dot = strrchr(pdbPath, '.');
        if (dot) {
            strcpy(dot, ".pdb");
        } else {
            strncat(pdbPath, ".pdb", sizeof(pdbPath) - strlen(pdbPath) - 1);
        }
        DWORD pdbAttr = GetFileAttributesA(pdbPath);
        int pdbExists = (pdbAttr != INVALID_FILE_ATTRIBUTES && !(pdbAttr & FILE_ATTRIBUTE_DIRECTORY)) ? 1 : 0;

        DWORD64 exeBase = reinterpret_cast<DWORD64>(GetModuleHandleA(NULL));

        SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_FAIL_CRITICAL_ERRORS | SYMOPT_NO_PROMPTS);

        BOOL initOk = SymInitialize(hProc, searchPath, TRUE);
        DWORD initErr = GetLastError();
        if (!initOk && initErr == ERROR_INVALID_PARAMETER) {
            initOk = TRUE;
        }
        if (!initOk) {
            // PROBE-IL: invading the process sometimes fails (0xC0000004 while enumerating modules); load just the exe instead
            initOk = SymInitialize(hProc, searchPath, FALSE);
            if (initOk)
                initOk = SymLoadModuleEx(hProc, NULL, exePath, NULL, exeBase, 0, NULL, 0) != 0 || GetLastError() == ERROR_SUCCESS;
        }
        SymSetSearchPath(hProc, searchPath);

        bhLog("[%s] syminit ok=%d err=%lu exe=%s pdb_exists=%d base=0x%llX\n",
              logTag, initOk ? 1 : 0, initErr, exePath, pdbExists, (unsigned long long)exeBase);

        IMAGEHLP_MODULE64 modInfo{};
        modInfo.SizeOfStruct = sizeof(modInfo);
        bool needExplicitLoad = true;
        if (SymGetModuleInfo64(hProc, exeBase, &modInfo)) {
            if (modInfo.SymType != SymNone && modInfo.SymType != SymExport) {
                needExplicitLoad = false;
            }
        }
        if (needExplicitLoad) {
            SymLoadModule64(hProc, NULL, exePath, NULL, exeBase, 0);
        }

        if (!runSelfTest) return;

        // Self-test
        DWORD64 testAddr = reinterpret_cast<DWORD64>(&recordMainGuestThread);
        char testBuffer[sizeof(SYMBOL_INFO) + MAX_SYM_NAME * sizeof(TCHAR)] = {};
        PSYMBOL_INFO pTestSymbol = reinterpret_cast<PSYMBOL_INFO>(testBuffer);
        pTestSymbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        pTestSymbol->MaxNameLen = MAX_SYM_NAME;
        DWORD64 testDisp = 0;
        std::string testSymName = "none";
        if (SymFromAddr(hProc, testAddr, &testDisp, pTestSymbol)) {
            testSymName = pTestSymbol->Name;
        }

        IMAGEHLP_LINE64 testLineInfo{};
        testLineInfo.SizeOfStruct = sizeof(testLineInfo);
        DWORD testLineDisp = 0;
        std::string testLineStr = "none";
        if (SymGetLineFromAddr64(hProc, testAddr, &testLineDisp, &testLineInfo) && testLineInfo.FileName) {
            const char *lastSlashF = strrchr(testLineInfo.FileName, '\\');
            const char *lastSlashF2 = strrchr(testLineInfo.FileName, '/');
            const char *baseFile = lastSlashF ? (lastSlashF + 1) : (lastSlashF2 ? (lastSlashF2 + 1) : testLineInfo.FileName);
            char lbuf[64];
            snprintf(lbuf, sizeof(lbuf), "%s:%u", baseFile, testLineInfo.LineNumber);
            testLineStr = lbuf;
        }

        IMAGEHLP_MODULE64 testModInfo{};
        testModInfo.SizeOfStruct = sizeof(testModInfo);
        int testSymType = -1;
        if (SymGetModuleInfo64(hProc, testAddr, &testModInfo)) {
            testSymType = static_cast<int>(testModInfo.SymType);
        }

        bhLog("[%s] selftest sym=%s line=%s symtype=%d\n",
              logTag, testSymName.c_str(), testLineStr.c_str(), testSymType);
    }

    static void cgSamplerWorker() {
        HANDLE hProc = GetCurrentProcess();
        DWORD currentPid = GetCurrentProcessId();
        DWORD samplerTid = GetCurrentThreadId();

        // High-resolution waitable timer (immune to Win11 timer coalescing); falls back to Sleep(1).
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        {
            PROCESS_POWER_THROTTLING_STATE pts{};
            pts.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
            pts.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED | PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
            pts.StateMask = 0;
            SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pts, sizeof(pts));
        }
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
        HANDLE hTimer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);

        cgInitSymbols(hProc, "prof2", true);

        std::unordered_map<DWORD64, std::string> symCache;
        symCache.reserve(16384);

        auto resolveSym = [&](DWORD64 addr) -> std::string {
            DWORD64 key = addr >> 4;
            auto it = symCache.find(key);
            if (it != symCache.end()) return it->second;

            if (symCache.size() >= 16384) {
                symCache.clear();
            }

            char buffer[sizeof(SYMBOL_INFO) + MAX_SYM_NAME * sizeof(TCHAR)] = {};
            PSYMBOL_INFO pSymbol = (PSYMBOL_INFO)buffer;
            pSymbol->SizeOfStruct = sizeof(SYMBOL_INFO);
            pSymbol->MaxNameLen = MAX_SYM_NAME;

            DWORD64 displacement = 0;
            std::string name;
            if (SymFromAddr(hProc, addr, &displacement, pSymbol)) {
                name = pSymbol->Name;
            } else {
                IMAGEHLP_MODULE64 mInfo{};
                mInfo.SizeOfStruct = sizeof(mInfo);
                if (SymGetModuleInfo64(hProc, addr, &mInfo)) {
                    char buf[64];
                    snprintf(buf, sizeof(buf), "%s+0x%llX", mInfo.ModuleName, (unsigned long long)(addr - mInfo.BaseOfImage));
                    name = buf;
                } else {
                    char buf[32];
                    snprintf(buf, sizeof(buf), "0x%llX", (unsigned long long)addr);
                    name = buf;
                }
            }
            symCache[key] = name;
            return name;
        };

        std::unordered_map<DWORD64, LineInfoResult> frameLineCache;
        frameLineCache.reserve(16384);

        auto getLineResult = [&](DWORD64 addr, const std::string &fallbackSym) -> LineInfoResult {
            auto it = frameLineCache.find(addr);
            if (it != frameLineCache.end()) return it->second;

            if (frameLineCache.size() >= 16384) {
                frameLineCache.clear();
            }

            LineInfoResult res;
            IMAGEHLP_LINE64 lineInfo{};
            lineInfo.SizeOfStruct = sizeof(lineInfo);
            DWORD lineDisp = 0;
            if (SymGetLineFromAddr64(hProc, addr, &lineDisp, &lineInfo) && lineInfo.FileName) {
                res.fullPath = lineInfo.FileName;
                const char *lastSlashF = strrchr(lineInfo.FileName, '\\');
                const char *lastSlashF2 = strrchr(lineInfo.FileName, '/');
                const char *baseFile = lastSlashF ? (lastSlashF + 1) : (lastSlashF2 ? (lastSlashF2 + 1) : lineInfo.FileName);
                char lbuf[64];
                snprintf(lbuf, sizeof(lbuf), "%s:%u", baseFile, lineInfo.LineNumber);
                res.baseAndLine = lbuf;
                res.isProjectSource = (res.fullPath.find("ps2xRuntime") != std::string::npos ||
                                       res.fullPath.find("PS2Recomp") != std::string::npos);
            } else {
                res.fullPath = "";
                res.baseAndLine = fallbackSym.empty() ? resolveSym(addr) : fallbackSym;
                res.isProjectSource = false;
            }
            frameLineCache[addr] = res;
            return res;
        };

        auto resolveLine = [&](DWORD64 addr, const std::string &fallbackSym) -> std::string {
            return getLineResult(addr, fallbackSym).baseAndLine;
        };

        auto isCrtOrExternal = [](const std::string &sym, const std::string &fullFilePath) -> bool {
            static const char *prefixes[] = {
                "std::", "_", "Rtl", "Nt", "Zw", "free_base", "strlen", "strchr",
                "lroundf", "roundf", "memcpy", "memmove", "malloc", "free"
            };
            for (const char *p : prefixes) {
                if (sym.rfind(p, 0) == 0) return true;
            }
            if (fullFilePath.empty()) return true;
            if (fullFilePath.find("ps2xRuntime") == std::string::npos &&
                fullFilePath.find("PS2Recomp") == std::string::npos) {
                return true;
            }
            return false;
        };

        std::unordered_map<DWORD, CgThreadAgg> threadAggs;
        uint64_t totalProcessSamples = 0;
        uint64_t mainStackWalkCount = 0;
        uint64_t mainSamplesCount = 0;
        std::unordered_map<std::string, uint64_t> mainInclusiveCounts;
        std::unordered_map<std::string, uint64_t> mainLineCounts;
        std::unordered_map<std::string, uint64_t> mainOwnerCounts;

        // Task CU buckets
        uint64_t b_guest_fn = 0;
        uint64_t b_vif1 = 0;
        uint64_t b_gif = 0;
        uint64_t b_gs_draw = 0;
        uint64_t b_gs_xfer = 0;
        uint64_t b_mpeg = 0;
        uint64_t b_sched_wait = 0;
        uint64_t b_native_mscal = 0;
        uint64_t b_present = 0;
        uint64_t b_sif_rpc = 0;

        std::unordered_map<DWORD, HANDLE> threadHandles;
        auto lastRefresh = std::chrono::steady_clock::now();
        auto lastDump = std::chrono::steady_clock::now();
        auto startTime = std::chrono::steady_clock::now();
        uint64_t lastDeliveredVblanks = probe_ae::getCeDeliveredVblanks();
        uint32_t lastRaw8Count = g_movieGetPictureCount.load(std::memory_order_relaxed);

        auto refreshThreads = [&]() {
            HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
            if (hSnap == INVALID_HANDLE_VALUE) return;
            THREADENTRY32 te{};
            te.dwSize = sizeof(te);
            std::vector<DWORD> foundTids;
            if (Thread32First(hSnap, &te)) {
                do {
                    if (te.th32OwnerProcessID == currentPid && te.th32ThreadID != samplerTid) {
                        foundTids.push_back(te.th32ThreadID);
                        if (threadHandles.find(te.th32ThreadID) == threadHandles.end()) {
                            HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
                            if (h) {
                                threadHandles[te.th32ThreadID] = h;
                            }
                        }
                    }
                } while (Thread32Next(hSnap, &te));
            }
            CloseHandle(hSnap);

            for (auto it = threadHandles.begin(); it != threadHandles.end(); ) {
                if (std::find(foundTids.begin(), foundTids.end(), it->first) == foundTids.end()) {
                    CloseHandle(it->second);
                    it = threadHandles.erase(it);
                } else {
                    ++it;
                }
            }
        };

        refreshThreads();

        while (true) {
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastRefresh).count() >= 250) {
                lastRefresh = now;
                refreshThreads();
            }

            DWORD mainTid = s_cgMainGuestThreadId.load(std::memory_order_relaxed);

            for (auto it = threadHandles.begin(); it != threadHandles.end(); ) {
                DWORD tid = it->first;
                HANDLE hThread = it->second;

                if (SuspendThread(hThread) == (DWORD)-1) {
                    CloseHandle(hThread);
                    it = threadHandles.erase(it);
                    continue;
                }

                CONTEXT ctx{};
                ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
                bool gotContext = (GetThreadContext(hThread, &ctx) != 0);
                DWORD64 rip = gotContext ? ctx.Rip : 0;

                std::vector<DWORD64> frames;
                if (gotContext && mainTid != 0 && tid == mainTid) {
                    STACKFRAME64 sf{};
                    sf.AddrPC.Offset = ctx.Rip;
                    sf.AddrPC.Mode = AddrModeFlat;
                    sf.AddrStack.Offset = ctx.Rsp;
                    sf.AddrStack.Mode = AddrModeFlat;
                    sf.AddrFrame.Offset = ctx.Rbp;
                    sf.AddrFrame.Mode = AddrModeFlat;
                    CONTEXT walkCtx = ctx;
                    for (int f = 0; f < 28; ++f) {
                        if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, hProc, hThread, &sf, &walkCtx,
                                        NULL, SymFunctionTableAccess64, SymGetModuleBase64, NULL)) {
                            break;
                        }
                        if (sf.AddrPC.Offset == 0) break;
                        frames.push_back(sf.AddrPC.Offset);
                    }
                }

                ResumeThread(hThread);

                if (gotContext && rip != 0) {
                    std::string leafSym = resolveSym(rip);
                    CgThreadAgg &tagg = threadAggs[tid];
                    tagg.totalSamples++;
                    tagg.leafCounts[leafSym]++;
                    totalProcessSamples++;

                    if (mainTid != 0 && tid == mainTid) {
                        mainSamplesCount++;
                        std::string leafLine = resolveLine(rip, leafSym);
                        mainLineCounts[leafLine]++;

                        // Change 2: owner-line attribution
                        std::string ownerLine;
                        LineInfoResult leafRes = getLineResult(rip, leafSym);
                        if (!isCrtOrExternal(leafSym, leafRes.fullPath) && leafRes.isProjectSource) {
                            ownerLine = leafRes.baseAndLine;
                        } else {
                            for (size_t i = 0; i < frames.size(); ++i) {
                                LineInfoResult fRes = getLineResult(frames[i], "");
                                if (fRes.isProjectSource) {
                                    ownerLine = fRes.baseAndLine;
                                    break;
                                }
                            }
                            if (ownerLine.empty()) {
                                ownerLine = leafLine;
                            }
                        }
                        mainOwnerCounts[ownerLine]++;

                        mainStackWalkCount++;
                        std::vector<std::string> frameSyms;
                        frameSyms.push_back(leafSym);
                        for (size_t i = 0; i < frames.size(); ++i) {
                            std::string fsym = resolveSym(frames[i]);
                            if (std::find(frameSyms.begin(), frameSyms.end(), fsym) == frameSyms.end()) {
                                frameSyms.push_back(fsym);
                            }
                        }
                        for (size_t i = 0; i < frameSyms.size(); ++i) {
                            mainInclusiveCounts[frameSyms[i]]++;
                        }

                        // Task CU: 8 named bucket percentages
                        bool hasGuestFn = false;
                        bool hasVif1 = false;
                        bool hasGif = false;
                        bool hasGsDraw = false;
                        bool hasGsXfer = false;
                        bool hasMpeg = false;
                        bool hasEeSched = false;
                        bool hasNativeMscal = false;
                        bool hasPresent = false;
                        bool hasSifRpc = false;

                        for (const auto &fsym : frameSyms) {
                            if (fsym.rfind("sub_", 0) == 0 || fsym.rfind("ps2_func_", 0) == 0 || fsym.find("sub_00") != std::string::npos) {
                                hasGuestFn = true;
                            }
                            if (fsym.find("processVIF1Data") != std::string::npos) {
                                hasVif1 = true;
                            }
                            if (fsym.find("submitGifPacket") != std::string::npos || fsym.find("GifArbiter") != std::string::npos || fsym.find("GIFArbiter") != std::string::npos) {
                                hasGif = true;
                            }
                            if (fsym.find("DrawPrimitive") != std::string::npos) {
                                hasGsDraw = true;
                            }
                            if (fsym.find("UploadImage") != std::string::npos || fsym.find("PerformLocalToLocalTransfer") != std::string::npos) {
                                hasGsXfer = true;
                            }
                            if (fsym.find("Mpeg") != std::string::npos || fsym.find("mpeg") != std::string::npos || fsym.find("avcodec") != std::string::npos || fsym.find("ff_") != std::string::npos) {
                                hasMpeg = true;
                            }
                            if (fsym.find("EeScheduler::run") != std::string::npos) {
                                hasEeSched = true;
                            }
                            if (fsym.find("handleMovieHleMscal") != std::string::npos) {
                                hasNativeMscal = true;
                            }
                            if (fsym.find("Present") != std::string::npos) {
                                hasPresent = true;
                            }
                            if (fsym.find("SIF") != std::string::npos || fsym.find("RPC") != std::string::npos || fsym.find("CID1") != std::string::npos || fsym.find("Sg2") != std::string::npos) {
                                hasSifRpc = true;
                            }
                        }

                        bool leafInWait = (leafSym.rfind("Zw", 0) == 0 || leafSym.rfind("Nt", 0) == 0 || leafSym.find("SleepCondition") != std::string::npos || leafSym.find("WaitFor") != std::string::npos);
                        bool isSchedWait = hasEeSched && leafInWait;

                        if (hasGuestFn) b_guest_fn++;
                        if (hasVif1) b_vif1++;
                        if (hasGif) b_gif++;
                        if (hasGsDraw) b_gs_draw++;
                        if (hasGsXfer) b_gs_xfer++;
                        if (hasMpeg) b_mpeg++;
                        if (isSchedWait) b_sched_wait++;
                        if (hasNativeMscal) b_native_mscal++;
                        if (hasPresent) b_present++;
                        if (hasSifRpc) b_sif_rpc++;
                    }
                }
                ++it;
            }

            now = std::chrono::steady_clock::now();
            double elapsedSinceDump = std::chrono::duration<double>(now - lastDump).count();
            if (elapsedSinceDump >= 5.0) {
                lastDump = now;
                uint32_t tSec = static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::seconds>(now - startTime).count());

                uint64_t currentVblanks = probe_ae::getCeDeliveredVblanks();
                uint32_t currentRaw8 = g_movieGetPictureCount.load(std::memory_order_relaxed);
                double vblanksDelta = (currentVblanks >= lastDeliveredVblanks) ? static_cast<double>(currentVblanks - lastDeliveredVblanks) : 0.0;
                double raw8Delta = (currentRaw8 >= lastRaw8Count) ? static_cast<double>(currentRaw8 - lastRaw8Count) : 0.0;
                double vblankPerSec = (elapsedSinceDump > 0.0) ? (vblanksDelta / elapsedSinceDump) : 0.0;
                double raw8PerSec = (elapsedSinceDump > 0.0) ? (raw8Delta / elapsedSinceDump) : 0.0;
                lastDeliveredVblanks = currentVblanks;
                lastRaw8Count = currentRaw8;

                bhLog("[prof2] speed vblank_per_s=%.1f raw8_per_s=%.1f\n", vblankPerSec, raw8PerSec);

                if (totalProcessSamples > 0) {
                    for (const auto &pair : threadAggs) {
                        DWORD tid = pair.first;
                        const CgThreadAgg &tagg = pair.second;
                        double threadPct = (static_cast<double>(tagg.totalSamples) * 100.0) / static_cast<double>(totalProcessSamples);
                        if (threadPct > 1.0) { // PROBE-IL: was 5% (driver threads in Vulkan runs hid the workers)
                            std::vector<std::pair<std::string, uint64_t>> sortedLeaf(tagg.leafCounts.begin(), tagg.leafCounts.end());
                            std::sort(sortedLeaf.begin(), sortedLeaf.end(), [](const std::pair<std::string, uint64_t> &a, const std::pair<std::string, uint64_t> &b) {
                                return a.second > b.second;
                            });

                            std::string topStr;
                            size_t limit = (std::min)(size_t(30), sortedLeaf.size()); // PROBE-IL: was 12 (30 fits bhLog's 4 KB line)
                            for (size_t i = 0; i < limit; ++i) {
                                double symPct = (static_cast<double>(sortedLeaf[i].second) * 100.0) / static_cast<double>(tagg.totalSamples);
                                char sbuf[128];
                                snprintf(sbuf, sizeof(sbuf), "%s=%.1f%% ", sortedLeaf[i].first.c_str(), symPct);
                                topStr += sbuf;
                            }
                            if (!topStr.empty() && topStr.back() == ' ') topStr.pop_back();

                            bhLog("[prof2] t=%u thread=%u samples=%llu top: %s\n",
                                  tSec, (unsigned)tid, (unsigned long long)tagg.totalSamples, topStr.c_str());
                            if (sortedLeaf.size() > 30) // PERF-MB: the first line stops at 30 entries; the rest of the table goes on a second line
                            {
                                std::string moreStr;
                                const size_t limit2 = (std::min)(size_t(75), sortedLeaf.size());
                                for (size_t i = 30; i < limit2; ++i)
                                {
                                    double symPct = (static_cast<double>(sortedLeaf[i].second) * 100.0) / static_cast<double>(tagg.totalSamples);
                                    char sbuf[128];
                                    snprintf(sbuf, sizeof(sbuf), "%s=%.1f%% ", sortedLeaf[i].first.c_str(), symPct);
                                    moreStr += sbuf;
                                }
                                bhLog("[prof2] t=%u thread=%u more: %s\n", tSec, (unsigned)tid, moreStr.c_str());
                            }
                        }
                    }

                    if (mainSamplesCount > 0 && !mainLineCounts.empty()) {
                        std::vector<std::pair<std::string, uint64_t>> sortedLines(mainLineCounts.begin(), mainLineCounts.end());
                        std::sort(sortedLines.begin(), sortedLines.end(), [](const std::pair<std::string, uint64_t> &a, const std::pair<std::string, uint64_t> &b) {
                            return a.second > b.second;
                        });

                        std::string linesStr;
                        size_t limit = (std::min)(size_t(15), sortedLines.size());
                        for (size_t i = 0; i < limit; ++i) {
                            double linePct = (static_cast<double>(sortedLines[i].second) * 100.0) / static_cast<double>(mainSamplesCount);
                            char sbuf[128];
                            snprintf(sbuf, sizeof(sbuf), "%s=%.1f%% ", sortedLines[i].first.c_str(), linePct);
                            linesStr += sbuf;
                        }
                        if (!linesStr.empty() && linesStr.back() == ' ') linesStr.pop_back();

                        bhLog("[prof2] main lines: %s\n", linesStr.c_str());
                    }

                    if (mainSamplesCount > 0 && !mainOwnerCounts.empty()) {
                        std::vector<std::pair<std::string, uint64_t>> sortedOwners(mainOwnerCounts.begin(), mainOwnerCounts.end());
                        std::sort(sortedOwners.begin(), sortedOwners.end(), [](const std::pair<std::string, uint64_t> &a, const std::pair<std::string, uint64_t> &b) {
                            return a.second > b.second;
                        });

                        std::string ownersStr;
                        size_t limit = (std::min)(size_t(15), sortedOwners.size());
                        for (size_t i = 0; i < limit; ++i) {
                            double pct = (static_cast<double>(sortedOwners[i].second) * 100.0) / static_cast<double>(mainSamplesCount);
                            char sbuf[128];
                            snprintf(sbuf, sizeof(sbuf), "%s=%.1f%% ", sortedOwners[i].first.c_str(), pct);
                            ownersStr += sbuf;
                        }
                        if (!ownersStr.empty() && ownersStr.back() == ' ') ownersStr.pop_back();

                        bhLog("[prof2] main owner: %s\n", ownersStr.c_str());
                    }

                    if (mainSamplesCount > 0) {
                        std::vector<std::pair<std::string, uint64_t>> sortedInc(mainInclusiveCounts.begin(), mainInclusiveCounts.end());
                        std::sort(sortedInc.begin(), sortedInc.end(), [](const std::pair<std::string, uint64_t> &a, const std::pair<std::string, uint64_t> &b) {
                            return a.second > b.second;
                        });

                        // 3 lines of 15 symbols each = 45 symbols
                        for (int chunk = 0; chunk < 3; ++chunk) {
                            std::string bStr;
                            size_t startIdx = chunk * 15;
                            size_t endIdx = (std::min)(startIdx + 15, sortedInc.size());
                            for (size_t i = startIdx; i < endIdx; ++i) {
                                double incPct = (static_cast<double>(sortedInc[i].second) * 100.0) / static_cast<double>(mainSamplesCount);
                                std::string shortName = shortenSymbolName(sortedInc[i].first);
                                char sbuf[128];
                                snprintf(sbuf, sizeof(sbuf), "%s=%.1f%% ", shortName.c_str(), incPct);
                                bStr += sbuf;
                            }
                            if (!bStr.empty() && bStr.back() == ' ') bStr.pop_back();
                            bhLog("[prof2] budget%d: %s\n", chunk + 1, bStr.c_str());
                        }

                        // Named bucket percentages
                        auto calcPct = [&](uint64_t count) -> double {
                            return (static_cast<double>(count) * 100.0) / static_cast<double>(mainSamplesCount);
                        };

                        bhLog("[prof2] buckets guest_fn=%.1f%% vif1=%.1f%% gif=%.1f%% gs_draw=%.1f%% gs_xfer=%.1f%% mpeg=%.1f%% sched_wait=%.1f%% native_mscal=%.1f%% present=%.1f%% sif_rpc=%.1f%%\n",
                              calcPct(b_guest_fn), calcPct(b_vif1), calcPct(b_gif), calcPct(b_gs_draw), calcPct(b_gs_xfer),
                              calcPct(b_mpeg), calcPct(b_sched_wait), calcPct(b_native_mscal), calcPct(b_present), calcPct(b_sif_rpc));
                    }
                }

                threadAggs.clear();
                mainInclusiveCounts.clear();
                mainLineCounts.clear();
                mainOwnerCounts.clear();
                b_guest_fn = 0;
                b_vif1 = 0;
                b_gif = 0;
                b_gs_draw = 0;
                b_gs_xfer = 0;
                b_mpeg = 0;
                b_sched_wait = 0;
                b_native_mscal = 0;
                b_present = 0;
                b_sif_rpc = 0;
                totalProcessSamples = 0;
                mainStackWalkCount = 0;
                mainSamplesCount = 0;
            }

            if (hTimer) {
                LARGE_INTEGER due;
                due.QuadPart = -10000LL; // 1 ms relative, 100-ns units
                if (SetWaitableTimer(hTimer, &due, 0, nullptr, nullptr, FALSE))
                    WaitForSingleObject(hTimer, INFINITE);
                else
                    Sleep(1);
            } else {
                Sleep(1);
            }
        }
    }

    // PROBE-EP: fast EE-only sampling profiler (PS2X_PROF_EE=1)
    struct EeSample {
        double timeMs; // PROBE-STALL2
        uint8_t count;
        DWORD64 addr[20];
        DWORD64 fnStart[20];
    };

    struct StallMark { // PROBE-STALL2
        double endMs = 0.0; // PROBE-STALL2
        double gapMs = 0.0; // PROBE-STALL2
        bool pending = false; // PROBE-STALL2
    }; // PROBE-STALL2
    static std::mutex s_stallRingMtx; // PROBE-STALL2
    static StallMark s_stallRing[16]; // PROBE-STALL2
    static size_t s_stallRingWrite = 0u; // PROBE-STALL2

    static bool eeUnwindFrames(CONTEXT &ctx, EeSample &out) {
        __try {
            out.count = 0;
            for (int f = 0; f < 20; ++f) {
                if (ctx.Rip == 0) break;
                DWORD64 imageBase = 0;
                PRUNTIME_FUNCTION rtFn = RtlLookupFunctionEntry(ctx.Rip, &imageBase, nullptr);
                out.addr[out.count] = ctx.Rip;
                out.fnStart[out.count] = rtFn ? (imageBase + rtFn->BeginAddress) : 0;
                out.count++;

                if (!rtFn) {
                    if (ctx.Rsp < 0x10000 || (ctx.Rsp & 7) != 0) break;
                    DWORD64 retAddr = *reinterpret_cast<const DWORD64 *>(ctx.Rsp);
                    ctx.Rsp += 8;
                    ctx.Rip = retAddr;
                } else {
                    PVOID handlerData = nullptr;
                    DWORD64 establisherFrame = 0;
                    RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, ctx.Rip, rtFn, &ctx, &handlerData, &establisherFrame, nullptr);
                }
            }
            return out.count > 0;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return out.count > 0;
        }
    }

    static bool eeIsIdleLeaf(const std::string &rawSym) {
        if (rawSym.rfind("Wait", 0) == 0 ||
            rawSym.rfind("ZwWait", 0) == 0 ||
            rawSym.rfind("NtWait", 0) == 0 ||
            rawSym.rfind("Sleep", 0) == 0 ||
            rawSym.rfind("SwitchToThread", 0) == 0 ||
            rawSym.rfind("RtlWaitOnAddress", 0) == 0 ||
            rawSym.rfind("NtDelayExecution", 0) == 0 ||
            rawSym.rfind("ZwDelayExecution", 0) == 0) {
            return true;
        }
        return rawSym.find("condition_variable") != std::string::npos ||
               rawSym.find("WaitOnAddress") != std::string::npos ||
               rawSym.find("_Cnd_wait") != std::string::npos ||
               rawSym.find("_Cnd_timedwait") != std::string::npos;
    }

    static void eeLogListPrefix(const char *prefix, const char *tag, // PROBE-STALL2
                                const std::unordered_map<std::string, uint64_t> &counts,
                                size_t topN) {
        if (counts.empty()) {
            bhLog("%s %s: none\n", prefix, tag); // PROBE-STALL2
            return;
        }

        std::vector<std::pair<std::string, uint64_t>> sorted(counts.begin(), counts.end());
        size_t limit = (std::min)(topN, sorted.size());
        std::partial_sort(sorted.begin(), sorted.begin() + limit, sorted.end(),
                          [](const auto &a, const auto &b) { return a.second > b.second; });

        char buf[8192];
        size_t pos = 0;
        size_t lineStart = 0;
        bool splitUsed = false;

        for (size_t i = 0; i < limit; ++i) {
            char item[640];
            int itemLen = snprintf(item, sizeof(item), "%s=%llu ",
                                   sorted[i].first.c_str(),
                                   (unsigned long long)sorted[i].second);
            if (itemLen <= 0) continue;
            size_t ulen = static_cast<size_t>(itemLen);
            if (pos + ulen >= sizeof(buf)) break;

            // bhLog uses a 4 KB internal buffer; split into a second line if needed.
            if (!splitUsed && (pos - lineStart) > 0 && (pos - lineStart) + ulen > 3600) {
                if (pos > lineStart && buf[pos - 1] == ' ') buf[pos - 1] = '\0';
                else buf[pos] = '\0';
                bhLog("%s %s: %s\n", prefix, tag, buf + lineStart); // PROBE-STALL2
                lineStart = pos;
                splitUsed = true;
            } else if (splitUsed && (pos - lineStart) + ulen > 3600) {
                break;
            }

            memcpy(buf + pos, item, ulen);
            pos += ulen;
        }

        if (pos > lineStart) {
            if (buf[pos - 1] == ' ') buf[pos - 1] = '\0';
            else buf[pos] = '\0';
            bhLog("%s %s: %s\n", prefix, tag, buf + lineStart); // PROBE-STALL2
        }
    }

    static void eeLogList(uint32_t tSec, const char *tag, // PROBE-STALL2
                          const std::unordered_map<std::string, uint64_t> &counts,
                          size_t topN) {
        char prefix[32]; // PROBE-STALL2
        snprintf(prefix, sizeof(prefix), "[eeprof] t=%u", tSec); // PROBE-STALL2
        eeLogListPrefix(prefix, tag, counts, topN); // PROBE-STALL2
    }

    static void eeSamplerWorker() {
        HANDLE hProc = GetCurrentProcess();

        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        {
            PROCESS_POWER_THROTTLING_STATE pts{};
            pts.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
            pts.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED | PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
            pts.StateMask = 0;
            SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pts, sizeof(pts));
        }
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
        HANDLE hTimer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);

        cgInitSymbols(hProc, "eeprof", false);

        // Cache keyed on function start from RtlLookupFunctionEntry so each function is resolved once.
        std::unordered_map<DWORD64, std::string> symCache;
        symCache.reserve(16384);

        auto resolveSymByFn = [&](DWORD64 addr, DWORD64 fnStart) -> const std::string & {
            DWORD64 key = fnStart ? fnStart : addr;
            auto it = symCache.find(key);
            if (it != symCache.end()) return it->second;

            if (symCache.size() >= 16384) {
                symCache.clear();
            }

            char buffer[sizeof(SYMBOL_INFO) + MAX_SYM_NAME * sizeof(TCHAR)] = {};
            PSYMBOL_INFO pSymbol = reinterpret_cast<PSYMBOL_INFO>(buffer);
            pSymbol->SizeOfStruct = sizeof(SYMBOL_INFO);
            pSymbol->MaxNameLen = MAX_SYM_NAME;

            DWORD64 displacement = 0;
            std::string name;
            if (SymFromAddr(hProc, key, &displacement, pSymbol)) {
                name = pSymbol->Name;
            } else {
                IMAGEHLP_MODULE64 mInfo{};
                mInfo.SizeOfStruct = sizeof(mInfo);
                if (SymGetModuleInfo64(hProc, addr, &mInfo)) {
                    char buf[64];
                    snprintf(buf, sizeof(buf), "%s+0x%llX", mInfo.ModuleName, (unsigned long long)(addr - mInfo.BaseOfImage));
                    name = buf;
                } else {
                    char buf[32];
                    snprintf(buf, sizeof(buf), "0x%llX", (unsigned long long)addr);
                    name = buf;
                }
            }
            return symCache.emplace(key, std::move(name)).first->second;
        };

        // PROBE-EP wait chains: is this frame in a system module we skip?
        std::unordered_map<DWORD64, bool> sysCache;
        auto isSysFrame = [&](DWORD64 addr, DWORD64 fnStart) -> bool {
            DWORD64 key = fnStart ? fnStart : addr;
            auto it = sysCache.find(key);
            if (it != sysCache.end()) return it->second;
            if (sysCache.size() >= 16384) sysCache.clear();
            bool sys = false;
            IMAGEHLP_MODULE64 mInfo{};
            mInfo.SizeOfStruct = sizeof(mInfo);
            if (SymGetModuleInfo64(hProc, addr, &mInfo)) {
                std::string m = mInfo.ModuleName;
                for (auto &c : m) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
                sys = m.rfind("ntdll", 0) == 0 || m.rfind("kernelbase", 0) == 0 || m.rfind("kernel32", 0) == 0 ||
                      m.rfind("msvcp140", 0) == 0 || m.rfind("ucrtbase", 0) == 0 || m.rfind("vcruntime", 0) == 0;
            }
            sysCache.emplace(key, sys);
            return sys;
        };

        // PROBE-EP: PS2X_PROF_EE_CHAIN=<comma-separated leaf substrings>
        std::vector<std::string> chainSubs;
        if (const char *ce = std::getenv("PS2X_PROF_EE_CHAIN")) {
            std::string cs = ce, cur;
            for (char c : cs) {
                if (c == ',') { if (!cur.empty()) chainSubs.push_back(cur); cur.clear(); }
                else cur += c;
            }
            if (!cur.empty()) chainSubs.push_back(cur);
        }

        std::vector<EeSample> samples;
        samples.reserve(12000);
        size_t dumpStartIdx = 0u; // PROBE-STALL2

        DWORD cachedTid = 0;
        HANDLE hEeThread = nullptr;

        auto startTime = std::chrono::steady_clock::now();
        auto lastDump = startTime;

        auto accumSample = [&](const EeSample &s, // PROBE-STALL2
                               uint64_t &idleCount,
                               std::unordered_map<std::string, uint64_t> &leafCounts,
                               std::unordered_map<std::string, uint64_t> &ownerCounts,
                               std::unordered_map<std::string, uint64_t> *pairCounts,
                               std::unordered_map<std::string, uint64_t> &waitCounts,
                               std::unordered_map<std::string, uint64_t> *chainCounts) {
            if (s.count == 0) return;

            const std::string &leafRaw = resolveSymByFn(s.addr[0], s.fnStart[0]);
            const bool idleLeaf = eeIsIdleLeaf(leafRaw);
            if (idleLeaf) {
                idleCount++;
                std::string chain;
                int got = 0;
                for (uint8_t f = 0; f < s.count && got < 4; ++f) {
                    if (isSysFrame(s.addr[f], s.fnStart[f])) continue;
                    const std::string &sym = (f == 0) ? leafRaw : resolveSymByFn(s.addr[f], s.fnStart[f]);
                    if (got) chain += "<";
                    chain += shortenSymbolName(sym);
                    got++;
                }
                if (chain.empty()) chain = "(none)";
                waitCounts[chain]++;
            }
            if (chainCounts && !chainSubs.empty()) {
                bool hit = false;
                for (const auto &sub : chainSubs) {
                    if (leafRaw.find(sub) != std::string::npos) { hit = true; break; }
                }
                if (hit) {
                    std::string chain;
                    int got = 0;
                    for (uint8_t f = 0; f < s.count && got < 6; ++f) {
                        if (f != 0 && isSysFrame(s.addr[f], s.fnStart[f])) continue;
                        const std::string &sym = (f == 0) ? leafRaw : resolveSymByFn(s.addr[f], s.fnStart[f]);
                        if (got) chain += "<";
                        chain += shortenSymbolName(sym);
                        got++;
                    }
                    (*chainCounts)[chain]++;
                }
            }
            std::string leafShort = shortenSymbolName(leafRaw);
            leafCounts[leafShort]++;

            std::string ownerRaw;
            for (uint8_t f = 0; f < s.count; ++f) {
                const std::string &sym = (f == 0) ? leafRaw : resolveSymByFn(s.addr[f], s.fnStart[f]);
                if (sym.rfind("sub_", 0) == 0) {
                    ownerRaw = sym;
                    break;
                }
            }

            if (!ownerRaw.empty()) {
                std::string ownerShort = shortenSymbolName(ownerRaw);
                ownerCounts[ownerShort]++;
                if (pairCounts && leafRaw.rfind("sub_", 0) != 0) {
                    (*pairCounts)[ownerShort + ">" + leafShort]++;
                }
            }
        }; // PROBE-STALL2

        while (true) {
            DWORD mainTid = s_cgMainGuestThreadId.load(std::memory_order_relaxed);
            if (mainTid != 0) {
                if (mainTid != cachedTid) {
                    if (hEeThread) {
                        CloseHandle(hEeThread);
                        hEeThread = nullptr;
                    }
                    cachedTid = mainTid;
                    hEeThread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, mainTid);
                }

                if (hEeThread) {
                    CONTEXT ctx{};
                    ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
                    EeSample sample{};
                    bool ok = false;
                    if (SuspendThread(hEeThread) != static_cast<DWORD>(-1)) {
                        if (GetThreadContext(hEeThread, &ctx)) {
                            ok = eeUnwindFrames(ctx, sample);
                        }
                        ResumeThread(hEeThread);
                    }
                    if (ok) {
                        sample.timeMs = ps2xProbeNowMs(); // PROBE-STALL2
                        samples.push_back(sample);
                    }
                }
            }

            const double nowMs = ps2xProbeNowMs(); // PROBE-STALL2
            { // PROBE-STALL2
                StallMark ready[16]; // PROBE-STALL2
                size_t readyCount = 0u; // PROBE-STALL2
                { // PROBE-STALL2
                    std::lock_guard<std::mutex> lk(s_stallRingMtx); // PROBE-STALL2
                    for (size_t i = 0u; i < 16u; ++i) { // PROBE-STALL2
                        if (s_stallRing[i].pending && (nowMs - s_stallRing[i].endMs) >= 50.0) { // PROBE-STALL2
                            ready[readyCount++] = s_stallRing[i]; // PROBE-STALL2
                            s_stallRing[i].pending = false; // PROBE-STALL2
                        } // PROBE-STALL2
                    } // PROBE-STALL2
                } // PROBE-STALL2
                for (size_t r = 0u; r < readyCount; ++r) { // PROBE-STALL2
                    const double wEnd = ready[r].endMs; // PROBE-STALL2
                    const double wStart = wEnd - ready[r].gapMs; // PROBE-STALL2
                    uint64_t winN = 0u, winIdle = 0u; // PROBE-STALL2
                    std::unordered_map<std::string, uint64_t> wLeaf, wOwner, wWait; // PROBE-STALL2
                    for (const EeSample &s : samples) { // PROBE-STALL2
                        if (s.timeMs < wStart || s.timeMs > wEnd) continue; // PROBE-STALL2
                        ++winN; // PROBE-STALL2
                        accumSample(s, winIdle, wLeaf, wOwner, nullptr, wWait, nullptr); // PROBE-STALL2
                    } // PROBE-STALL2
                    bhLog("[eestall] t=%.0f ms=%.1f n=%llu\n", wEnd, ready[r].gapMs, (unsigned long long)winN); // PROBE-STALL2
                    eeLogListPrefix("[eestall]", "owner", wOwner, 8); // PROBE-STALL2
                    eeLogListPrefix("[eestall]", "leaf", wLeaf, 8); // PROBE-STALL2
                    eeLogListPrefix("[eestall]", "wait", wWait, 5); // PROBE-STALL2
                } // PROBE-STALL2
            } // PROBE-STALL2

            auto now = std::chrono::steady_clock::now();
            double elapsedSinceDump = std::chrono::duration<double>(now - lastDump).count();
            if (elapsedSinceDump >= 5.0) {
                lastDump = now;
                uint32_t tSec = static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::seconds>(now - startTime).count());

                uint64_t idleCount = 0;
                std::unordered_map<std::string, uint64_t> leafCounts;
                std::unordered_map<std::string, uint64_t> ownerCounts;
                std::unordered_map<std::string, uint64_t> pairCounts;
                std::unordered_map<std::string, uint64_t> waitCounts;
                std::unordered_map<std::string, uint64_t> chainCounts;

                const size_t dumpCount = (samples.size() > dumpStartIdx) ? (samples.size() - dumpStartIdx) : 0u; // PROBE-STALL2
                for (size_t i = dumpStartIdx; i < samples.size(); ++i) { // PROBE-STALL2
                    accumSample(samples[i], idleCount, leafCounts, ownerCounts, &pairCounts, waitCounts, &chainCounts); // PROBE-STALL2
                }

                bhLog("[eeprof] t=%u n=%llu idle=%llu\n",
                      tSec,
                      (unsigned long long)dumpCount, // PROBE-STALL2
                      (unsigned long long)idleCount);
                eeLogList(tSec, "leaf", leafCounts, 40);
                eeLogList(tSec, "owner", ownerCounts, 40);
                eeLogList(tSec, "pair", pairCounts, 25);
                eeLogList(tSec, "wait", waitCounts, 15);
                if (!chainSubs.empty()) eeLogList(tSec, "chain", chainCounts, 15);

                const double keepCutoffMs = nowMs - 2000.0; // PROBE-STALL2
                auto eraseEnd = std::lower_bound(samples.begin(), samples.end(), keepCutoffMs, // PROBE-STALL2
                                                 [](const EeSample &s, double c) { return s.timeMs < c; }); // PROBE-STALL2
                samples.erase(samples.begin(), eraseEnd); // PROBE-STALL2
                dumpStartIdx = samples.size(); // PROBE-STALL2
            }

            if (hTimer) {
                LARGE_INTEGER due;
                due.QuadPart = -5000LL; // ~0.5 ms relative, 100-ns units
                if (SetWaitableTimer(hTimer, &due, 0, nullptr, nullptr, FALSE))
                    WaitForSingleObject(hTimer, INFINITE);
                else
                    Sleep(1);
            } else {
                Sleep(1);
            }
        }
    }

    void cgStartSamplerIfEnabled() {
        // PROBE-EP: PS2X_PROF_EE=1 (independent of PS2X_PROF_SAMPLE; if both set, EE wins)
        const char *eeEnv = std::getenv("PS2X_PROF_EE");
        const bool eeEnabled = (eeEnv && (eeEnv[0] == '1' || eeEnv[0] == 't' || eeEnv[0] == 'T'));
        const char *env = std::getenv("PS2X_PROF_SAMPLE");
        const bool cgEnabled = (env && (env[0] == '1' || env[0] == 't' || env[0] == 'T'));
        if (!eeEnabled && !cgEnabled) return;

        bool expected = false;
        if (!s_cgSamplerStarted.compare_exchange_strong(expected, true)) return;

        std::thread samplerThread(eeEnabled ? eeSamplerWorker : cgSamplerWorker);
        samplerThread.detach();
    }
#else
    void recordMainGuestThread() {}
    void cgStartSamplerIfEnabled() {}
#endif
}

extern "C" void ps2xProbeMarkStall(double endMs, double gapMs) // PROBE-STALL2
{
#ifdef _WIN32 // PROBE-STALL2
    std::lock_guard<std::mutex> lk(probe_ae::s_stallRingMtx); // PROBE-STALL2
    probe_ae::s_stallRing[probe_ae::s_stallRingWrite % 16u] = {endMs, gapMs, true}; // PROBE-STALL2
    probe_ae::s_stallRingWrite = (probe_ae::s_stallRingWrite + 1u) % 16u; // PROBE-STALL2
#else // PROBE-STALL2
    (void)endMs; (void)gapMs; // PROBE-STALL2
#endif // PROBE-STALL2
}

// PERF-LU (PS2X_SCHED=1): scheduling hints, called from ps2_runtime.cpp / ps2_memory.cpp / gs/ps2_gif_arbiter.cpp.
// Lives here because this TU already includes <windows.h> (the other TUs avoid it: min/max and stub-name clashes).
// flags & 1: process priority class ABOVE_NORMAL + opt out of process power throttling (EcoQoS).
// flags & 2: current thread priority ABOVE_NORMAL + opt out of thread power throttling. No affinity changes, no REALTIME/HIGHEST.
extern "C" void ps2x_sched_apply(int flags) // flags: 1 = process level, 2 = current thread
{
#ifdef _WIN32
    if (flags & 1)
    {
        SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
        PROCESS_POWER_THROTTLING_STATE ps{};
        ps.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        ps.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
        ps.StateMask = 0;
        SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &ps, sizeof(ps));
    }
    if (!(flags & 2))
        return;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    THREAD_POWER_THROTTLING_STATE ts{};
    ts.Version = THREAD_POWER_THROTTLING_CURRENT_VERSION;
    ts.ControlMask = THREAD_POWER_THROTTLING_EXECUTION_SPEED;
    ts.StateMask = 0;
    SetThreadInformation(GetCurrentThread(), ThreadPowerThrottling, &ts, sizeof(ts));
#else
    (void)flags;
#endif
}

// PERF-PT: opt out of EcoQoS / timer coalescing (env PS2X_NO_THROTTLE=1).
extern void ps2xSafeLog(const char *fmt, ...);
#ifdef _WIN32
#ifndef PROCESS_POWER_THROTTLING_CURRENT_VERSION
#define PROCESS_POWER_THROTTLING_CURRENT_VERSION 1
#endif
#ifndef PROCESS_POWER_THROTTLING_EXECUTION_SPEED
#define PROCESS_POWER_THROTTLING_EXECUTION_SPEED 0x1
#endif
#ifndef PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION
#define PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION 0x4
#endif
#ifndef THREAD_POWER_THROTTLING_CURRENT_VERSION
#define THREAD_POWER_THROTTLING_CURRENT_VERSION 1
#endif
#ifndef THREAD_POWER_THROTTLING_EXECUTION_SPEED
#define THREAD_POWER_THROTTLING_EXECUTION_SPEED 0x1
#endif
extern "C" void ps2xPerfPtOptOut()
{
    static const bool enabled = []() { const char *e = std::getenv("PS2X_NO_THROTTLE"); return e && e[0] == '1'; }();
    if (!enabled)
        return;
    PROCESS_POWER_THROTTLING_STATE ps{};
    ps.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    ps.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED | PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
    ps.StateMask = 0;
    BOOL okP = SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &ps, sizeof(ps));
    THREAD_POWER_THROTTLING_STATE ts{};
    ts.Version = THREAD_POWER_THROTTLING_CURRENT_VERSION;
    ts.ControlMask = THREAD_POWER_THROTTLING_EXECUTION_SPEED;
    ts.StateMask = 0;
    BOOL okT = SetThreadInformation(GetCurrentThread(), ThreadPowerThrottling, &ts, sizeof(ts));
    ps2xSafeLog("[throttle] opt-out ok=%d\n", (int)(okP && okT));
}
#else
extern "C" void ps2xPerfPtOptOut() {}
#endif