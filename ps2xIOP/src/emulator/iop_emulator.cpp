#include "iop_emulator.h"
#include <cstdlib>
#include "imports/iop_cdvd.h"
#include "core/iop_cpu.h"
#include "imports/iop_heaplib.h"
#include "imports/iop_imports.h"
#include "imports/iop_intrman.h"
#include "imports/iop_ioman.h"
#include "imports/iop_libsd.h" // PERF-AU1
#include "core/iop_kernel.h"
#include "imports/iop_loadcore.h"
#include "core/iop_memory.h"
#include "services/iop_module_loader.h"
#include "services/iop_rpc.h"
#include "imports/iop_stdio.h"
#include "imports/iop_sysclib.h"
#include "imports/iop_sysmem.h"
#include "imports/iop_timrman.h"
#include "imports/iop_vblank.h"
#include "spu2/spu2_mixer.h" // PERF-AU2
#include "spu2/spu2_state.h" // PERF-AU1
#include "iop_emulator_const.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <map>
#include <mutex> // PROBE-AU3C
#include <optional>
#include <span>
#include <sstream>
#include <string> // PROBE-AU3C
#include <utility>
#include <chrono>
#include <intrin.h>
#include <cstdio>
#include <unordered_map>
#include <vector>

namespace ps2x::iop
{
    // PERF-AU3B: SG2 interpreter/RPC/vblank diagnostics bridge (declared locally in RPC.cpp).
    struct Sg2DiagSnapshot
    {
        uint32_t sg2Base = 0u;
        uint64_t heartbeatCount = 0u;
        uint64_t tickCount = 0u;
        uint64_t naxPollCount = 0u;
        uint32_t lastReturnPointer = 0u;
        uint32_t lastIopStatusNonZero = 0u;
        uint32_t vblankHandlers = 0u;
        uint64_t vblankDelivered = 0u;
    };

    void getSg2DiagSnapshot(Sg2DiagSnapshot &outSnapshot);
    void getSg2QueueDiag(std::string &out); // PROBE-AU3C
}

namespace ps2x::iop::detail
{
    namespace
    {
        // PERF-AU3B: Atomic counters for SG2 diagnostics.
        struct Sg2DiagCounters
        {
            std::atomic<uint32_t> sg2Base{0u};
            std::atomic<uint64_t> heartbeatCount{0u};
            std::atomic<uint64_t> tickCount{0u};
            std::atomic<uint64_t> naxPollCount{0u};
            std::atomic<uint32_t> lastReturnPointer{0u};
            std::atomic<uint32_t> lastIopStatusNonZero{0u};
            std::atomic<uint32_t> vblankHandlers{0u};
            std::atomic<uint64_t> vblankDelivered{0u};
        } g_sg2Diag;
        // PROBE-AU3C: Atomic hit counters for sg2 driver queue/thread relPc probes & queue diag string.
        constexpr uint32_t kSg2ProbePcs[11] = { // PROBE-AU3C
            0x044Cu, 0x0608u, 0x4100u, 0x413Cu, 0x4154u, 0x24D4u, 0x250Cu, 0x1BECu, 0x1E18u, 0x2A90u, 0x31C0u // PROBE-AU3C
        }; // PROBE-AU3C
        constexpr const char *kSg2ProbeNames[11] = { // PROBE-AU3C
            "044c", "0608", "4100", "413c", "4154", "24d4", "250c", "1bec", "1e18", "2a90", "31c0" // PROBE-AU3C
        }; // PROBE-AU3C
        std::atomic<uint64_t> g_sg2ProbeHits[11]{}; // PROBE-AU3C
        std::mutex g_sg2QueueDiagMutex; // PROBE-AU3C
        std::string g_sg2QueueDiagStr; // PROBE-AU3C
        // PROBE-KC: IOP time budget, reported about once per second on stdout ("[iop] ...")
        struct KcStats
        {
            uint64_t rcCalls = 0, rcTicks = 0, cpuCalls = 0, cpuTicks = 0, instrs = 0, loopIters = 0, idleIters = 0, slices = 0;
            std::unordered_map<uint32_t, uint64_t> hot;
            std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
            uint64_t tsc0 = __rdtsc();
        };
        KcStats g_kc;

        void kcMaybeReport()
        {
            if ((g_kc.rcCalls & 0xFFFFu) != 0u)
                return;
            const auto now = std::chrono::steady_clock::now();
            const double ms = std::chrono::duration<double, std::milli>(now - g_kc.t0).count();
            if (ms < 1000.0)
                return;
            const uint64_t tsc = __rdtsc();
            const double ticksPerMs = static_cast<double>(tsc - g_kc.tsc0) / ms;
            std::vector<std::pair<uint64_t, uint32_t>> top;
            for (const auto &[pcb, n] : g_kc.hot)
                top.emplace_back(n, pcb);
            std::sort(top.begin(), top.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
            std::printf("[iop] window_ms=%.0f runCycles calls=%llu busy=%.1fms (%.1f%%) loopIters=%llu idleIters=%llu | runCpu calls=%llu busy=%.1fms instrs=%llu (%.1f M/s) top:",
                        ms, static_cast<unsigned long long>(g_kc.rcCalls), g_kc.rcTicks / ticksPerMs, 100.0 * g_kc.rcTicks / ticksPerMs / ms,
                        static_cast<unsigned long long>(g_kc.loopIters), static_cast<unsigned long long>(g_kc.idleIters),
                        static_cast<unsigned long long>(g_kc.cpuCalls), g_kc.cpuTicks / ticksPerMs, static_cast<unsigned long long>(g_kc.instrs),
                        g_kc.instrs / ms / 1000.0);
            for (size_t i = 0; i < top.size() && i < 8; ++i)
                std::printf(" 0x%08X=%.1f%%", top[i].second, g_kc.instrs ? 100.0 * top[i].first / g_kc.instrs : 0.0);
            std::printf("\n");
            std::fflush(stdout);
            g_kc.rcCalls = g_kc.rcTicks = g_kc.cpuCalls = g_kc.cpuTicks = g_kc.instrs = g_kc.loopIters = g_kc.idleIters = 0;
            g_kc.hot.clear();
            g_kc.t0 = now;
            g_kc.tsc0 = tsc;
        }

        constexpr uint32_t kRamSize = IopMemory::RamSize;
        constexpr uint32_t kKernelHeapBase = IopMemory::HeapBase;
        constexpr uint32_t kKernelHeapLimit = IopMemory::HeapLimit;
        constexpr uint32_t kCallStackBase = kKernelHeapLimit;
        constexpr uint32_t kCallStackLimit = 0x001FFF00u;
        constexpr uint32_t kCallStackSize = 0x2000u;
        constexpr uint32_t kCallStackCapacity = (kCallStackLimit - kCallStackBase) / kCallStackSize;
        constexpr uint64_t kCdvdCompletionCycles = 128u;

        uint32_t physicalAddress(uint32_t address)
        {
            return IopMemory::physicalAddress(address);
        }

        int32_t sign16(uint32_t value)
        {
            return static_cast<int16_t>(value & 0xFFFFu);
        }

        bool iequals(std::string_view lhs, std::string_view rhs)
        {
            if (lhs.size() != rhs.size())
                return false;
            for (size_t i = 0; i < lhs.size(); ++i)
            {
                if (std::tolower(static_cast<unsigned char>(lhs[i])) !=
                    std::tolower(static_cast<unsigned char>(rhs[i])))
                    return false;
            }
            return true;
        }

    }

    class IopEmulator::Impl final : public IopGuestExecutor
    {
    public:
        using CpuState = IopCpuState;

        struct Module
        {
            int id = 0;
            std::string path;
            std::string name;
            uint32_t base = 0;
            uint32_t size = 0;
            uint32_t entry = 0;
            uint32_t gp = 0;
            bool resident = false;
        };

        struct GuestCallback
        {
            uint32_t function = 0;
            uint32_t gp = 0;
        };

        struct ScheduledGuestCallback
        {
            uint32_t function = 0u;
            uint32_t gp = 0u;
            uint32_t argument = 0u;
            uint32_t argument1 = 0u; // PERF-AU1
        };

        explicit Impl(IopHost &hostRef)
            : host(hostRef),
              sysmem(host, memory),
              kernel(memory),
              cdvd(host, memory, kernel),
              vblank(kernel),
              rpc(host, memory, kernel),
              sysclib(memory),
              stdio(host, memory),
              heaplib(memory),
              intrman(memory),
              timrman(),
              ioman(memory),
              libsd(memory, spu2), // PERF-AU1
              cpuCore(memory),
              imports(memory),
              loadcore(memory, imports)
        {
            reset();
            ps2x::iop::registerActiveSpu2State(&spu2); // PERF-AU2
        }

        ~Impl()
        {
            ps2x::iop::unregisterActiveSpu2State(&spu2); // PERF-AU2
        }

        void reset()
        {
            memory.reset();
            kernel.reset();
            modules.clear();
            imports.reset();
            vblank.reset(); // PERF-AU3B
            rpc.reset();
            cdvd.reset();
            intrman.reset();
            timrman.reset();
            ioman.reset();
            libsd.reset(); // PERF-AU1
            g_sg2Diag.sg2Base.store(0u, std::memory_order_relaxed);
            g_sg2Diag.heartbeatCount.store(0u, std::memory_order_relaxed);
            g_sg2Diag.tickCount.store(0u, std::memory_order_relaxed);
            g_sg2Diag.naxPollCount.store(0u, std::memory_order_relaxed);
            g_sg2Diag.lastReturnPointer.store(0u, std::memory_order_relaxed);
            g_sg2Diag.lastIopStatusNonZero.store(0u, std::memory_order_relaxed);
            g_sg2Diag.vblankHandlers.store(0u, std::memory_order_relaxed);
            g_sg2Diag.vblankDelivered.store(0u, std::memory_order_relaxed);
            pendingDmaInterrupts.clear();
            pendingGuestCallbacks.clear();
            idleSkipUntil = 0; // PERF-KE
            nextModuleId = 1;
            moduleCursor = kModuleLoadBase;
            totalCycles = 0;
            totalInstructions = 0;
            eeCycleCarry = 0;
            activeCpu = nullptr;
            lastError.clear();
            servicingDmaInterrupts = false;
            servicingGuestCallbacks = false;
            callDepth = 0u;
            secrMcCommandHandler = {};
            secrMcDevIdHandler = {};
            checkKelfPathCallback = {};
        }

        uint8_t read8(uint32_t address) const
        {
            return memory.read8(address);
        }

        uint16_t read16(uint32_t address) const
        {
            return memory.read16(address);
        }

        uint32_t read32(uint32_t address) const
        {
            return memory.read32(address);
        }

        void write8(uint32_t address, uint8_t value)
        {
            memory.write8(address, value);
            schedulePendingDma();
        }

        void write16(uint32_t address, uint16_t value)
        {
            memory.write16(address, value);
            schedulePendingDma();
        }

        void write32(uint32_t address, uint32_t value)
        {
            memory.write32(address, value);
            schedulePendingDma();
        }

        void schedulePendingDma()
        {
            if (const auto dma = memory.takeDmaStart())
                pendingDmaInterrupts[dma->irq] = totalCycles + dma->delayCycles;
        }

        bool readRam(uint32_t address, void *destination, size_t size) const
        {
            return memory.readRam(address, destination, size);
        }

        bool writeRam(uint32_t address, const void *source, size_t size)
        {
            return memory.writeRam(address, source, size);
        }

        bool zeroRam(uint32_t address, size_t size)
        {
            return memory.zeroRam(address, size);
        }

        bool isHardwareAddress(uint32_t phys) const
        {
            return memory.isHardwareAddress(phys);
        }

        uint32_t allocate(uint32_t size, uint32_t alignment = 16u, std::optional<uint32_t> fixed = std::nullopt)
        {
            return memory.allocate(size, alignment, fixed);
        }

        bool freeAllocation(uint32_t address)
        {
            return memory.freeAllocation(address);
        }

        void log(LogLevel level, std::string_view text)
        {
            host.log(level, text);
        }

        bool checkInterrupt(CpuState &cpu)
        {
            const uint32_t status = cpu.cop0[12];
            if ((status & 1u) == 0u)
                return false;
            if ((status & 0x2u) != 0u)
                return false;
            const bool pending = memory.interruptControl() != 0u && (memory.interruptStatus() & memory.interruptMask()) != 0u;
            if (!pending)
                return false;
            cpu.cop0[13] |= 0x400u;
            cpuCore.raiseException(cpu, 0u, cpu.pc, false);
            return true;
        }

        enum class ImportDisposition
        {
            Handled,
            JumpToGuest,
            Missing,
        };

        ImportDisposition dispatchImport(const IopImportCall &call, CpuState &cpu)
        {
            const uint32_t a0 = cpu.gpr[4];
            auto setV0 = [&](uint32_t value)
            {
                cpu.gpr[2] = value;
            };

            if (iequals(call.library, "sysmem") && sysmem.dispatchImport(call.ordinal, cpu))
                return ImportDisposition::Handled;

            if (iequals(call.library, "cdvdman") && cdvd.dispatchImport(call.ordinal, cpu))
            {
                if (const auto callback = cdvd.takeCompletionCallback())
                {
                    pendingGuestCallbacks.emplace(
                        totalCycles + kCdvdCompletionCycles,
                        ScheduledGuestCallback{
                            callback->address,
                            callback->gp,
                            callback->reason,
                        });
                }
                return ImportDisposition::Handled;
            }

            if (iequals(call.library, "loadcore") && loadcore.dispatchImport(call.ordinal, cpu))
                return ImportDisposition::Handled;

            if (iequals(call.library, "thbase") || iequals(call.library, "threadman"))
            {
                return kernel.dispatchThreadImport(call.ordinal, cpu, totalCycles)
                           ? ImportDisposition::Handled
                           : ImportDisposition::Missing;
            }
            if (iequals(call.library, "thsemap"))
            {
                return kernel.dispatchSemaphoreImport(call.ordinal, cpu)
                           ? ImportDisposition::Handled
                           : ImportDisposition::Missing;
            }
            if (iequals(call.library, "thevent"))
            {
                return kernel.dispatchEventImport(call.ordinal, cpu)
                           ? ImportDisposition::Handled
                           : ImportDisposition::Missing;
            }
            if (iequals(call.library, "sifcmd"))
            {
                return rpc.dispatchSifCmdImport(call.ordinal, cpu)
                           ? ImportDisposition::Handled
                           : ImportDisposition::Missing;
            }
            if (iequals(call.library, "intrman") && intrman.dispatchImport(call.ordinal, cpu, *this))
                return ImportDisposition::Handled;
            if (iequals(call.library, "secrman"))
            {
                switch (call.ordinal)
                {
                case 4: // SecrSetMcCommandHandler
                    secrMcCommandHandler = {a0, cpu.gpr[28]};
                    setV0(0);
                    return ImportDisposition::Handled;
                case 5: // SecrSetMcDevIDHandler
                    secrMcDevIdHandler = {a0, cpu.gpr[28]};
                    setV0(0);
                    return ImportDisposition::Handled;
                default:
                    break;
                }
            }
            if (iequals(call.library, "modload") && call.ordinal == 13u)
            {
                checkKelfPathCallback = {a0, cpu.gpr[28]};
                setV0(0);
                return ImportDisposition::Handled;
            }
            if (iequals(call.library, "ioman") && ioman.dispatchImport(call.ordinal, cpu, *this))
                return ImportDisposition::Handled;
            if (iequals(call.library, "sifman"))
            {
                return rpc.dispatchSifManImport(call.ordinal, cpu)
                           ? ImportDisposition::Handled
                           : ImportDisposition::Missing;
            }
            if (iequals(call.library, "vblank") && vblank.dispatchImport(call.ordinal, cpu, totalCycles))
                return ImportDisposition::Handled;
            if (iequals(call.library, "timrman") && timrman.dispatchImport(call.ordinal, cpu, totalCycles))
                return ImportDisposition::Handled;
            if (iequals(call.library, "dmacman"))
            {
                setV0(0);
                return ImportDisposition::Handled;
            }
            if (iequals(call.library, "stdio") && stdio.dispatchImport(call.ordinal, cpu))
                return ImportDisposition::Handled;
            if (iequals(call.library, "sysclib"))
            {
                return sysclib.dispatchImport(call.ordinal, cpu)
                           ? ImportDisposition::Handled
                           : ImportDisposition::Missing;
            }
            if (iequals(call.library, "heaplib") && heaplib.dispatchImport(call.ordinal, cpu))
                return ImportDisposition::Handled;
            // PERF-AU1: HLE libsd import dispatch onto Spu2State.
            if (iequals(call.library, "libsd") && libsd.dispatchImport(call.ordinal, cpu))
            {
                if (const auto callback = libsd.takeCompletionCallback())
                {
                    pendingGuestCallbacks.emplace(
                        totalCycles + 64u,
                        ScheduledGuestCallback{
                            callback->address,
                            callback->gp,
                            callback->channel,
                            callback->arg,
                        });
                }
                return ImportDisposition::Handled;
            }

            const uint32_t target = imports.resolve(call.library, call.ordinal, call.version);
            if (target != 0u)
            {
                cpu.pc = target;
                cpu.branchPending = false;
                return ImportDisposition::JumpToGuest;
            }

            std::ostringstream out;
            out << "[IOP] unhandled import " << call.library << ':' << call.ordinal
                << " version=0x" << std::hex << call.version << " pc=0x" << cpu.pc;
            log(LogLevel::Warning, out.str());
            setV0(0);
            return ImportDisposition::Missing;
        }

        bool step(CpuState &cpu)
        {
            if (cpu.stopped)
                return false;
            if (cpu.pc == kThreadReturnSentinel || cpu.pc == kCallReturnSentinel)
            {
                cpu.stopped = true;
                return false;
            }
            if (physicalAddress(cpu.pc) >= kRamSize)
            {
                std::ostringstream out;
                out << "[IOP] execution outside RAM pc=0x" << std::hex << cpu.pc;
                log(LogLevel::Error, out.str());
                cpu.stopped = true;
                return false;
            }
            if (checkInterrupt(cpu))
                return true;

            // PERF-AU3B: Count SG2 heartbeat (0x3BB4), tick (0x3CB8), and NAX poll (0x20B8) entries.
            if (const uint32_t sg2Base = rpc.sg2Base(); sg2Base != 0u)
            {
                const uint32_t relPc = cpu.pc - sg2Base;
                if (relPc == 0x3BB4u)
                    g_sg2Diag.heartbeatCount.fetch_add(1u, std::memory_order_relaxed);
                else if (relPc == 0x3CB8u)
                    g_sg2Diag.tickCount.fetch_add(1u, std::memory_order_relaxed);
                else if (relPc == 0x20B8u)
                    g_sg2Diag.naxPollCount.fetch_add(1u, std::memory_order_relaxed);
                for (size_t i = 0u; i < 11u; ++i) // PROBE-AU3C
                { // PROBE-AU3C
                    if (relPc == kSg2ProbePcs[i]) // PROBE-AU3C
                    { // PROBE-AU3C
                        g_sg2ProbeHits[i].fetch_add(1u, std::memory_order_relaxed); // PROBE-AU3C
                        break; // PROBE-AU3C
                    } // PROBE-AU3C
                } // PROBE-AU3C
            }

            if (const auto import = imports.decode(cpu.pc))
            {
                const ImportDisposition disposition = dispatchImport(*import, cpu);
                ++totalInstructions;
                ++totalCycles;
                if (disposition == ImportDisposition::JumpToGuest)
                    return true;
                cpu.pc = cpu.gpr[31];
                cpu.branchPending = false;
                return !cpu.stopped;
            }

            const bool running = cpuCore.executeInstruction(cpu);
            schedulePendingDma();
            ++totalInstructions;
            ++totalCycles;
            return running;
        }

        uint32_t runCpu(CpuState &cpu, uint32_t instructionBudget)
        {
            const uint64_t kcT0 = __rdtsc(); // PROBE-KC
            CpuState *previous = activeCpu;
            activeCpu = &cpu;
            const uint64_t start = totalInstructions;
            while (!cpu.stopped && !cpu.yielded && totalInstructions - start < instructionBudget)
            {
                if (!step(cpu))
                    break;
                if (!servicingDmaInterrupts && !pendingDmaInterrupts.empty())
                    servicePendingDmaInterrupts();
                if (!servicingGuestCallbacks && !pendingGuestCallbacks.empty())
                    servicePendingGuestCallbacks();
            }
            activeCpu = previous;
            // PROBE-KC: where does the IOP spend its instructions? end-of-slice pc histogram (64-byte buckets) weighted by instructions run
            {
                const uint64_t executed = totalInstructions - start;
                g_kc.hot[cpu.pc & ~0x3Fu] += executed;
                g_kc.instrs += executed;
                ++g_kc.cpuCalls;
                g_kc.cpuTicks += __rdtsc() - kcT0;
            }
            return static_cast<uint32_t>(totalInstructions - start);
        }

        uint32_t callFunction(uint32_t address,
                              uint32_t a0,
                              uint32_t a1,
                              uint32_t a2,
                              uint32_t a3,
                              uint32_t gp,
                              uint32_t budget = kMaxCallInstructions)
        {
            struct CallDepthGuard
            {
                uint32_t &depth;
                ~CallDepthGuard() { --depth; }
            };

            const uint32_t depth = callDepth++;
            const CallDepthGuard depthGuard{callDepth};
            CpuState cpu{};
            cpu.pc = address;
            cpu.gpr[4] = a0;
            cpu.gpr[5] = a1;
            cpu.gpr[6] = a2;
            cpu.gpr[7] = a3;
            cpu.gpr[28] = gp;
            if (depth < kCallStackCapacity)
            {
                const uint32_t stackTop = kCallStackLimit - depth * kCallStackSize;
                cpu.gpr[29] = stackTop - 32u;
            }
            else if (activeCpu && activeCpu->gpr[29] > kCallStackBase + kStackGuardBytes)
            {
                // Extremely deep re-entrancy borrows unused space below the
                // suspended caller's live frame. Stack growth remains away
                // from the caller, so its saved registers stay intact.
                cpu.gpr[29] = (activeCpu->gpr[29] - kStackGuardBytes) & ~15u;
            }
            else
            {
                cpu.gpr[29] = kCallStackBase - 32u;
            }
            cpu.gpr[31] = kCallReturnSentinel;
            runCpu(cpu, budget);
            return cpu.gpr[2];
        }

        uint32_t executeGuestFunction(uint32_t address,
                                      uint32_t a0,
                                      uint32_t a1,
                                      uint32_t a2,
                                      uint32_t a3,
                                      uint32_t gp) override
        {
            return callFunction(address, a0, a1, a2, a3, gp);
        }

        uint32_t executeGuestFunctionWithBudget(uint32_t address,
                                                uint32_t a0,
                                                uint32_t a1,
                                                uint32_t a2,
                                                uint32_t a3,
                                                uint32_t gp,
                                                uint32_t instructionBudget) override
        {
            return callFunction(address, a0, a1, a2, a3, gp, instructionBudget);
        }

        // Not that good to use exception handling for control flow but will do for now
        void servicePendingDmaInterrupts()
        {
            if (servicingDmaInterrupts || pendingDmaInterrupts.empty())
                return;

            servicingDmaInterrupts = true;

            std::vector<int> completed;
            for (auto it = pendingDmaInterrupts.begin(); it != pendingDmaInterrupts.end();)
            {
                if (it->second > totalCycles)
                {
                    ++it;
                    continue;
                }
                completed.push_back(it->first);
                it = pendingDmaInterrupts.erase(it);
            }
            try
            {
                for (const int irq : completed)
                    (void)intrman.dispatchInterrupt(irq, *this);
            }
            catch (...)
            {
                servicingDmaInterrupts = false;
                throw;
            }
            servicingDmaInterrupts = false;
        }

        void servicePendingGuestCallbacks()
        {
            if (servicingGuestCallbacks || pendingGuestCallbacks.empty())
                return;

            std::vector<ScheduledGuestCallback> callbacks;
            for (auto it = pendingGuestCallbacks.begin(); it != pendingGuestCallbacks.end();)
            {
                if (it->first > totalCycles)
                    break;
                callbacks.push_back(it->second);
                it = pendingGuestCallbacks.erase(it);
            }
            if (callbacks.empty())
                return;

            servicingGuestCallbacks = true;
            try
            {
                for (const ScheduledGuestCallback &callback : callbacks)
                {
                    if (callback.function != 0u)
                    {
                        (void)callFunction(callback.function,
                                           callback.argument,
                                           callback.argument1,
                                           0u,
                                           0u,
                                           callback.gp,
                                           100000u);
                    }
                }
            }
            catch (...)
            {
                servicingGuestCallbacks = false;
                throw;
            }
            servicingGuestCallbacks = false;
        }

        // PERF-AU3: Advance AutoDMA (sceSdBlockTrans) half-buffers and schedule sceSdSetTransIntrHandler callbacks.
        void serviceBlockTrans()
        {
            for (uint32_t ch = 0u; ch < 2u; ++ch)
            {
                auto &tc = spu2.transChannel(ch);
                if (!tc.blockTransActive || tc.blockTransSize < 4u)
                    continue;
                const uint32_t halfBytes = tc.blockTransSize / 2u;
                const uint64_t halfCycles = std::max<uint64_t>(768u, (static_cast<uint64_t>(halfBytes) / 4u) * 768u);
                if (tc.blockTransNextCycle == 0u)
                {
                    tc.blockTransNextCycle = totalCycles + halfCycles;
                    continue;
                }
                while (totalCycles >= tc.blockTransNextCycle)
                {
                    const uint32_t finishedHalf = tc.blockTransHalf & 1u;
                    const uint32_t halfOffset = finishedHalf * halfBytes;
                    if (memory.ownsRamRange(tc.blockTransAddr + halfOffset, halfBytes))
                    {
                        std::vector<uint8_t> buf(halfBytes);
                        if (memory.readRam(tc.blockTransAddr + halfOffset, buf.data(), halfBytes))
                            spu2.updateBlockTransHalf(ch, halfOffset, buf.data(), halfBytes);
                    }
                    tc.blockTransHalf ^= 1u;
                    tc.blockTransNextCycle += halfCycles;
                    if (tc.intrHandler != 0u)
                    {
                        pendingGuestCallbacks.emplace(
                            totalCycles,
                            ScheduledGuestCallback{tc.intrHandler, tc.intrGp, ch, tc.intrArg});
                    }
                }
            }
        }

        void runCycles(uint64_t cycles) noexcept
        {
            // PERF-KE: the EE calls this ~4.5M times per second and every call used to run one full idle iteration (DMA/callback/timer service, ready-queue
            // scan, thread-map + timer scans for the next wake) = ~9% of the EE thread, with 0 IOP instructions executed. When the previous pass found the IOP idle
            // until `idleSkipUntil` (earliest of: delayed-thread wake, pending DMA irq, guest callback, timer compare/overflow), nothing can happen before
            // then, so just advance the cycle counter. Every external entry point (RPC, SIF, module load, memory write, reset) clears the hint.
            if (idleSkipUntil != 0u && totalCycles + cycles < idleSkipUntil)
            {
                totalCycles += cycles;
                return;
            }
            const uint64_t kcR0 = __rdtsc(); // PROBE-KC
            ++g_kc.rcCalls;
            try
            {
                const uint64_t target = totalCycles + cycles;
                while (totalCycles < target)
                {
                    ++g_kc.loopIters; // PROBE-KC
                    servicePendingDmaInterrupts();
                    serviceBlockTrans(); // PERF-AU3
                    {
                        // PERF-AU3B: Deliver due IOP vblank callbacks at 59.94 Hz.
                        std::vector<IopVblank::DueCallback> dueVb;
                        vblank.serviceDue(totalCycles, dueVb);
                        if (!dueVb.empty())
                            detail::g_sg2Diag.vblankDelivered.store(vblank.deliveredCount(), std::memory_order_relaxed);
                        for (const auto &cb : dueVb)
                        {
                            pendingGuestCallbacks.emplace(
                                totalCycles,
                                ScheduledGuestCallback{cb.function, cb.gp, cb.common, 0u});
                        }
                    }
                    servicePendingGuestCallbacks();
                    timrman.serviceDue(totalCycles, *this);
                    IopThread *next = kernel.beginNextReady(totalCycles);
                    if (!next)
                    {
                        ++g_kc.idleIters; // PROBE-KC
                        uint64_t horizon = kernel.nextWakeCycle(UINT64_MAX);
                        for (const auto &[irq, completionCycle] : pendingDmaInterrupts)
                            horizon = std::min(horizon, completionCycle);
                        if (!pendingGuestCallbacks.empty())
                            horizon = std::min(horizon, pendingGuestCallbacks.begin()->first);
                        for (uint32_t ch = 0u; ch < 2u; ++ch) // PERF-AU3
                        {
                            const auto &tc = spu2.transChannel(ch);
                            if (tc.blockTransActive && tc.blockTransNextCycle != 0u)
                                horizon = std::min(horizon, tc.blockTransNextCycle);
                        }
                        horizon = vblank.nextEventCycle(horizon); // PERF-AU3B
                        horizon = timrman.nextEventCycle(horizon);
                        idleSkipUntil = horizon; // PERF-KE
                        totalCycles = std::max(totalCycles + 1u, std::min(target, horizon));
                        continue;
                    }
                    idleSkipUntil = 0u; // PERF-KE: a thread is runnable, the idle hint is void
                    const uint64_t before = totalCycles;
                    runCpu(next->cpu, static_cast<uint32_t>(std::min<uint64_t>(kDefaultSlice, target - totalCycles)));
                    kernel.endTimeslice(*next, kThreadReturnSentinel);
                    if (totalCycles == before)
                        ++totalCycles;
                }
            }
            catch (...)
            {
                // Runtime scheduling must never throw through EeScheduler::accountCycles().
            }
            g_kc.rcTicks += __rdtsc() - kcR0; // PROBE-KC
            kcMaybeReport();
        }

        ModuleLoadResult loadImage(std::string path, std::span<const uint8_t> image, const void *arguments, uint32_t argumentSize)
        {
            ModuleLoadResult result{true, -1, -1};
            const IopImageLoadResult loaded = IopModuleLoader::load(image, memory, moduleCursor);
            moduleCursor = loaded.nextModuleCursor;
            if (!loaded)
            {
                if (loaded.error == IopImageLoadError::InvalidElf)
                    log(LogLevel::Error, "[IOP] rejected invalid/non-MIPS IRX ELF");
                else if (loaded.error == IopImageLoadError::ArenaExhausted)
                    log(LogLevel::Error, "[IOP] module arena exhausted");
                return result;
            }
            if (!loaded.relocationsComplete)
                log(LogLevel::Warning, "[IOP] one or more IRX relocations were unsupported");

            Module module;
            module.id = nextModuleId++;
            module.path = std::move(path);
            const size_t slash = module.path.find_last_of("/\\:");
            module.name = slash == std::string::npos ? module.path : module.path.substr(slash + 1u);
            module.base = loaded.base;
            module.size = loaded.size;
            module.entry = loaded.entry;
            module.gp = loaded.gp;

            uint32_t args = 0u;
            if (arguments && argumentSize)
            {
                args = allocate(argumentSize + 1u, 16u);
                if (args)
                {
                    writeRam(args, arguments, argumentSize);
                    write8(args + argumentSize, 0u);
                }
            }
            const uint32_t startResult = callFunction(module.entry, argumentSize, args, 0u, 0u, module.gp);
            if (args)
                freeAllocation(args);
            module.resident = startResult == 0u || startResult == 2u;
            result.moduleId = module.id;
            result.startResult = static_cast<int32_t>(startResult);
            modules[module.id] = std::move(module);

            std::ostringstream out;
            out << "[IOP] loaded IRX id=" << result.moduleId
                << " entry=0x" << std::hex << modules[result.moduleId].entry
                << " base=0x" << modules[result.moduleId].base
                << " start=" << std::dec << result.startResult;
            log(LogLevel::Info, out.str());
            return result;
        }

        ModuleLoadResult loadModule(std::string_view path, const void *arguments, uint32_t argumentSize)
        {
            std::vector<uint8_t> image;
            if (!IopModuleLoader::readWholeHostFile(host, path, image))
            {
                log(LogLevel::Warning, std::string("[IOP] failed to open IRX '") + std::string(path) + "'");
                return {true, -1, -1};
            }
            return loadImage(std::string(path), image, arguments, argumentSize);
        }

        ModuleLoadResult loadModuleBuffer(uint32_t guestAddress, const void *arguments, uint32_t argumentSize)
        {
            std::vector<uint8_t> image;
            if (!IopModuleLoader::readElfFromGuest(host, guestAddress, image))
                return {true, -1, -1};
            std::ostringstream tag;
            tag << "buffer@0x" << std::hex << guestAddress;
            return loadImage(tag.str(), image, arguments, argumentSize);
        }

        bool stopModule(int32_t moduleId, int32_t *result)
        {
            auto it = modules.find(moduleId);
            if (it == modules.end())
                return false;
            // A removable IRX normally exposes a stop entry through module metadata. We do not guess it; terminate owned execution and release the image cleanly.
            kernel.terminateThreadsInRange(it->second.base, it->second.size);
            rpc.removeServersInRange(it->second.base, it->second.size);
            imports.eraseRange(it->second.base, it->second.size);
            modules.erase(it);
            kernel.cleanupDeadThreads();
            if (result)
                *result = 0;
            return true;
        }

        IopHost &host;
        IopMemory memory;
        IopSysmem sysmem;
        IopKernel kernel;
        IopCdvd cdvd;
        IopVblank vblank;
        IopRpcBridge rpc;
        IopSysclib sysclib;
        IopStdio stdio;
        IopHeaplib heaplib;
        IopIntrman intrman;
        IopTimrman timrman;
        IopIoman ioman;
        Spu2State spu2; // PERF-AU1
        IopLibsd libsd; // PERF-AU1
        IopCpuCore cpuCore;
        IopImportRegistry imports;
        IopLoadcore loadcore;
        std::map<int, Module> modules;
        std::map<int, uint64_t> pendingDmaInterrupts;
        std::multimap<uint64_t, ScheduledGuestCallback> pendingGuestCallbacks;
        uint32_t nextModuleId = 1;
        uint32_t moduleCursor = kModuleLoadBase;
        uint64_t totalCycles = 0;
        uint64_t totalInstructions = 0;
        uint64_t eeCycleCarry = 0;
        uint64_t idleSkipUntil = 0; // PERF-KE: IOP cycle before which runCycles() is a no-op (0 = unknown / not idle)
        CpuState *activeCpu = nullptr;
        std::string lastError;
        bool servicingDmaInterrupts = false;
        bool servicingGuestCallbacks = false;
        uint32_t callDepth = 0u;
        GuestCallback secrMcCommandHandler;
        GuestCallback secrMcDevIdHandler;
        GuestCallback checkKelfPathCallback;
    };

    IopEmulator::IopEmulator(IopHost &host)
        : m_impl(std::make_unique<Impl>(host))
    {
    }

    IopEmulator::~IopEmulator() = default;

    void IopEmulator::reset()
    {
        m_impl->reset();
    }

    ModuleLoadResult IopEmulator::loadModule(std::string_view path, const void *arguments, uint32_t argumentSize)
    {
        m_impl->idleSkipUntil = 0; // PERF-KE
        return m_impl->loadModule(path, arguments, argumentSize);
    }

    ModuleLoadResult IopEmulator::loadModuleBuffer(uint32_t guestAddress, const void *arguments, uint32_t argumentSize)
    {
        m_impl->idleSkipUntil = 0; // PERF-KE
        return m_impl->loadModuleBuffer(guestAddress, arguments, argumentSize);
    }

    bool IopEmulator::stopModule(int32_t moduleId, int32_t *result)
    {
        m_impl->idleSkipUntil = 0; // PERF-KE
        return m_impl->stopModule(moduleId, result);
    }

    void IopEmulator::runEeCycles(uint64_t eeCycles) noexcept
    {
        const uint64_t total = m_impl->eeCycleCarry + eeCycles;
        // PERF-JK: accountCycles() calls this at every guest checkpoint with a handful of cycles; each IOP runCycles() pass re-polls DMA/callback/timer/
        // ready-queue state (~9% of the EE thread in the title). Let the IOP lag by at most kBatch EE cycles (~7 us at 2048) and run it in bigger steps.
        // PS2X_IOP_BATCH=<EE cycles> overrides (0 = previous behaviour).
        static const uint64_t kBatch = []() -> uint64_t
        {
            const char *e = std::getenv("PS2X_IOP_BATCH");
            return e ? static_cast<uint64_t>(std::strtoull(e, nullptr, 10)) : 0u; // default off: A/B (li vs lj) showed no gain
        }();
        if (total < kBatch)
        {
            m_impl->eeCycleCarry = total;
            return;
        }
        const uint64_t iopCycles = total / 8u;
        m_impl->eeCycleCarry = total % 8u;
        if (iopCycles)
            m_impl->runCycles(iopCycles);
    }

    RpcResult IopEmulator::handleRpc(const RpcRequest &request)
    {
        m_impl->idleSkipUntil = 0; // PERF-KE
        const RpcResult result = m_impl->rpc.handleRpc(request, *m_impl);
        // PERF-AU3B: Refresh SG2 RPC & vblank diagnostic snapshot.
        if (request.sid == 0x11223344u)
        {
            detail::g_sg2Diag.sg2Base.store(m_impl->rpc.sg2Base(), std::memory_order_relaxed);
            detail::g_sg2Diag.lastReturnPointer.store(m_impl->rpc.lastSg2ReturnPointer(), std::memory_order_relaxed);
            detail::g_sg2Diag.lastIopStatusNonZero.store(m_impl->rpc.lastSg2IopStatusNonZero(), std::memory_order_relaxed);
            detail::g_sg2Diag.vblankHandlers.store(m_impl->vblank.handlerCount(), std::memory_order_relaxed);
            detail::g_sg2Diag.vblankDelivered.store(m_impl->vblank.deliveredCount(), std::memory_order_relaxed);
            static auto s_lastQueueDiag = std::chrono::steady_clock::time_point{}; // PROBE-AU3C
            const auto now = std::chrono::steady_clock::now(); // PROBE-AU3C
            if (std::chrono::duration_cast<std::chrono::milliseconds>(now - s_lastQueueDiag).count() >= 5000) // PROBE-AU3C
            { // PROBE-AU3C
                s_lastQueueDiag = now; // PROBE-AU3C
                const uint32_t base = m_impl->rpc.sg2Base(); // PROBE-AU3C
                std::ostringstream qs; // PROBE-AU3C
                uint32_t flag = 0u; // PROBE-AU3C
                uint32_t activeSlots = 0u; // PROBE-AU3C
                uint32_t nzEnvx = 0u; // PROBE-AU3C
                uint32_t nzPos = 0u; // PROBE-AU3C
                std::ostringstream slotsSs; // PROBE-AU3C
                if (base != 0u) // PROBE-AU3C
                { // PROBE-AU3C
                    (void)readMemory(base + 0x490Cu, &flag, sizeof(flag)); // PROBE-AU3C
                    uint32_t printedSlots = 0u; // PROBE-AU3C
                    for (uint32_t i = 0u; i < 48u; ++i) // PROBE-AU3C
                    { // PROBE-AU3C
                        uint32_t w[9]{}; // PROBE-AU3C
                        if (!readMemory(base + 0x8EC8u + i * 36u, w, sizeof(w))) // PROBE-AU3C
                            continue; // PROBE-AU3C
                        if (w[0] != 0u) // PROBE-AU3C
                            ++activeSlots; // PROBE-AU3C
                        if ((w[0] != 0u || w[2] != 0u) && printedSlots < 6u) // PROBE-AU3C
                        { // PROBE-AU3C
                            char sbuf[128]; // PROBE-AU3C
                            std::snprintf(sbuf, sizeof(sbuf), "%s%u:%x/%x/%x/%x/%x/%x/%x/%x", // PROBE-AU3C
                                          printedSlots == 0u ? "" : " ", i, w[0], w[2], w[3], w[4], w[5], w[6], w[7], w[8]); // PROBE-AU3C
                            slotsSs << sbuf; // PROBE-AU3C
                            ++printedSlots; // PROBE-AU3C
                        } // PROBE-AU3C
                    } // PROBE-AU3C
                    uint8_t statusBuf[0x180]{}; // PROBE-AU3C
                    if (readMemory(base + 0x8D38u, statusBuf, sizeof(statusBuf))) // PROBE-AU3C
                    { // PROBE-AU3C
                        for (uint32_t i = 0u; i < 0xC0u; ++i) // PROBE-AU3C
                            if (statusBuf[i] != 0u) ++nzEnvx; // PROBE-AU3C
                        for (uint32_t i = 0xC0u; i < 0x180u; ++i) // PROBE-AU3C
                            if (statusBuf[i] != 0u) ++nzPos; // PROBE-AU3C
                    } // PROBE-AU3C
                } // PROBE-AU3C
                qs << "flag=" << flag << " active=" << activeSlots << " hits=["; // PROBE-AU3C
                for (size_t i = 0u; i < 11u; ++i) // PROBE-AU3C
                { // PROBE-AU3C
                    qs << (i == 0u ? "" : ",") << detail::kSg2ProbeNames[i] << ":" // PROBE-AU3C
                       << detail::g_sg2ProbeHits[i].load(std::memory_order_relaxed); // PROBE-AU3C
                } // PROBE-AU3C
                qs << "] slots=[" << slotsSs.str() << "] nzEnvx=" << nzEnvx << " nzPos=" << nzPos << " thr=["; // PROBE-AU3C
                struct ThrCtx { std::ostringstream *os; uint32_t base; bool first; } tctx{&qs, base, true}; // PROBE-AU3C
                m_impl->kernel.forEachThreadDiag([](void *u, int id, int st, uint32_t pc, uint32_t entry, int wk) { // PROBE-AU3C
                    auto *c = static_cast<ThrCtx *>(u); // PROBE-AU3C
                    auto fmtAddr = [b = c->base](uint32_t a, char *buf, size_t n) { // PROBE-AU3C
                        if (b != 0u && a >= b && (a - b) < 0x20000u) // PROBE-AU3C
                            std::snprintf(buf, n, "+%x", a - b); // PROBE-AU3C
                        else // PROBE-AU3C
                            std::snprintf(buf, n, "%x", a); // PROBE-AU3C
                    }; // PROBE-AU3C
                    char pbuf[16], ebuf[16], line[64]; // PROBE-AU3C
                    fmtAddr(pc, pbuf, sizeof(pbuf)); // PROBE-AU3C
                    fmtAddr(entry, ebuf, sizeof(ebuf)); // PROBE-AU3C
                    std::snprintf(line, sizeof(line), "%s%d:%d:%s:%s:%d", c->first ? "" : " ", id, st, pbuf, ebuf, wk); // PROBE-AU3C
                    (*c->os) << line; // PROBE-AU3C
                    c->first = false; // PROBE-AU3C
                }, &tctx); // PROBE-AU3C
                qs << "]"; // PROBE-AU3C
                std::lock_guard<std::mutex> qlock(detail::g_sg2QueueDiagMutex); // PROBE-AU3C
                detail::g_sg2QueueDiagStr = qs.str(); // PROBE-AU3C
            } // PROBE-AU3C
        }
        return result;
    }

    bool IopEmulator::hasRpcServer(uint32_t sid) const noexcept
    {
        return m_impl->rpc.hasServer(sid);
    }

    void IopEmulator::onSifTransfer(const SifTransfer &transfer)
    {
        m_impl->idleSkipUntil = 0; // PERF-KE
        m_impl->rpc.onSifTransfer(transfer);
    }

    uint32_t IopEmulator::allocateMemory(uint32_t size, uint32_t alignment)
    {
        return m_impl->memory.allocate(size, alignment);
    }

    bool IopEmulator::freeMemory(uint32_t address)
    {
        return m_impl->memory.freeAllocation(address);
    }

    bool IopEmulator::readMemory(uint32_t address, void *destination, size_t size) const
    {
        return isMemoryRange(address, size) &&
               m_impl->memory.readRam(address, destination, size);
    }

    bool IopEmulator::writeMemory(uint32_t address, const void *source, size_t size)
    {
        return isMemoryRange(address, size) &&
               m_impl->memory.writeRam(address, source, size);
    }

    bool IopEmulator::zeroMemory(uint32_t address, size_t size)
    {
        return isMemoryRange(address, size) &&
               m_impl->memory.zeroRam(address, size);
    }

    bool IopEmulator::isMemoryRange(uint32_t address, size_t size) const
    {
        const bool physicalSegment = address < IopMemory::RamSize;
        const bool cachedSegment = address >= 0x80000000u && address < 0x80200000u;
        const bool uncachedSegment = address >= 0xA0000000u && address < 0xA0200000u;
        if (!physicalSegment && !cachedSegment && !uncachedSegment)
            return false;
        const uint32_t physical = IopMemory::physicalAddress(address);
        return physical <= IopMemory::RamSize && size <= IopMemory::RamSize - physical;
    }

    uint64_t IopEmulator::cycles() const noexcept
    {
        return m_impl->totalCycles;
    }

    uint64_t IopEmulator::instructions() const noexcept
    {
        return m_impl->totalInstructions;
    }

    uint32_t IopEmulator::loadedModuleCount() const noexcept
    {
        return static_cast<uint32_t>(m_impl->modules.size());
    }

    uint32_t IopEmulator::threadCount() const noexcept
    {
        return static_cast<uint32_t>(m_impl->kernel.threadCount());
    }

    uint32_t IopEmulator::rpcServerCount() const noexcept
    {
        return static_cast<uint32_t>(m_impl->rpc.serverCount());
    }

}

namespace ps2x::iop
{
    // PERF-AU3B: Export SG2 diagnostics snapshot to RPC.cpp (header rule safe).
    void getSg2DiagSnapshot(Sg2DiagSnapshot &outSnapshot)
    {
        outSnapshot.sg2Base = detail::g_sg2Diag.sg2Base.load(std::memory_order_relaxed);
        outSnapshot.heartbeatCount = detail::g_sg2Diag.heartbeatCount.load(std::memory_order_relaxed);
        outSnapshot.tickCount = detail::g_sg2Diag.tickCount.load(std::memory_order_relaxed);
        outSnapshot.naxPollCount = detail::g_sg2Diag.naxPollCount.load(std::memory_order_relaxed);
        outSnapshot.lastReturnPointer = detail::g_sg2Diag.lastReturnPointer.load(std::memory_order_relaxed);
        outSnapshot.lastIopStatusNonZero = detail::g_sg2Diag.lastIopStatusNonZero.load(std::memory_order_relaxed);
        outSnapshot.vblankHandlers = detail::g_sg2Diag.vblankHandlers.load(std::memory_order_relaxed);
        outSnapshot.vblankDelivered = detail::g_sg2Diag.vblankDelivered.load(std::memory_order_relaxed);
    }

    void getSg2QueueDiag(std::string &out) // PROBE-AU3C
    { // PROBE-AU3C
        std::lock_guard<std::mutex> lock(detail::g_sg2QueueDiagMutex); // PROBE-AU3C
        out = detail::g_sg2QueueDiagStr; // PROBE-AU3C
    } // PROBE-AU3C

}
