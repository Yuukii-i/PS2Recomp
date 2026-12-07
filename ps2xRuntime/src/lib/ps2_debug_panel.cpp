#include "ps2_debug_panel.h"
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "ps2_log.h"
#include "runtime/ee_scheduler.h"
#include "dev/free_cam.h" // FEAT-FREECAM
#include "render/rd_lamps.h" // FEAT-LAMP
#include "render/rd_emitters.h" // FEAT-T115
#include "render/rd_grass.h" // FEAT-AREA

#include <algorithm> // FEAT-T4
#include <atomic> // FIX-WS3
#include <chrono> // FEAT-T4
#include <unordered_set>
#include "Kernel/Syscalls/Helpers/State.h"
#include "Kernel/Stubs/CD.h"
#include "Kernel/Stubs/MemoryCard.h"
#include "Kernel/Stubs/Pad.h"

extern void ps2xSafeLog(const char *fmt, ...); // FEAT-BEAMSUN

#if defined(PS2X_ENABLE_DEBUG_UI) && !defined(PLATFORM_VITA)
#include "imgui.h"
#include "rlImGui.h"
#include "raylib.h"
// FIX-DBG1C
extern bool ps2xSdlActive();
extern bool ps2xSdlImGuiInit();
extern void ps2xSdlImGuiNewFrame();
extern void ps2xSdlImGuiEndFrame();
extern void ps2xSdlImGuiShutdown();
extern bool ps2xSdlKeyPressedEdge(int sdlScancode);
extern std::atomic<bool> g_ps2xF1Pressed; // FIX-WS3
// FIX-P3
extern int ps2xGfxGetAspectMode();
extern void ps2xGfxSetAspectMode(int);
extern float ps2xGfxGetAspectMax();
extern void ps2xGfxSetAspectMax(float);
extern float ps2xGfxGetHudSafeAspect();
extern void ps2xGfxSetHudSafeAspect(float);
extern bool ps2xGfxSaveIni(int renderScalePct, int vsyncMode, int fullscreen);
extern bool ps2xSdlGetFullscreen();
extern void ps2xSdlSetFullscreen(bool);
extern int ps2xSdlGetPresentMode();
extern void ps2xSdlSetPresentMode(int);
extern bool ps2xSdlPresentModeSupported(int);
extern void ps2xSdlGetWindowPixelSize(int *w, int *h);
extern bool ps2xEnhanceOn(); // FEAT-ENH1
extern void ps2xEnhanceSetOn(bool); // FEAT-ENH1
extern int ps2xEnhanceDebugView(); // FEAT-ENH2
extern void ps2xEnhanceSetDebugView(int); // FEAT-ENH2
#include "render/rd_enhance.h" // FEAT-ENH3
#include "render/rd_scenery.h" // FEAT-SCN5
namespace rdgfx_vk
{
    int getRenderScalePercent();
    void setRenderScalePercent(int);
    bool active(); // FEAT-ENH1
    size_t waterGetTrackedActors(float (*outPosRad)[4], float (*outSpdImm)[2], uint8_t *outFlags, size_t max); // FEAT-T66
    bool waterGetPerfStats(float outMs[8], float &outIdlePct, uint32_t outCounts[4]); // FEAT-T68
}
namespace rdgfx
{
    void getBackbufferSize(int &rw, int &rh);
}
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <exception>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

extern void ps2xProbeRequestDrawOrderDump(); // PROBE-T63
extern int ps2xProbeGetDrawLimit(); // PROBE-T63
extern void ps2xProbeSetDrawLimit(int limit); // PROBE-T63
extern uint32_t ps2xProbeGetLast3dDrawCount(); // PROBE-T63
extern int ps2xWaterCutoutDepthThreshold(); // FEAT-T65
extern void ps2xWaterSetCutoutDepthThreshold(int v); // FEAT-T65
extern bool ps2xCadenceActive(); // PROBE-T85
extern void ps2xCadenceHudGet(uint32_t &game, uint32_t &slow, uint32_t &half, uint32_t &rep, uint32_t &skip); // PROBE-T85
extern void ps2xCadencePicHudGet(uint32_t &picRep, uint32_t &picSkip); // FIX-T88
extern bool ps2xRdOrderGet(); // FIX-T88
extern bool ps2xEmitPickGet(); // FEAT-T112
extern void ps2xEmitPickSet(bool on); // FEAT-T112
extern void ps2xEmitPickClick(float normX, float normY); // FEAT-T112
extern std::string ps2xEmitPickLastText(); // FEAT-T112
extern int ps2xToolGet(); // FEAT-T113
extern void ps2xToolSet(int tool); // FEAT-T113

namespace
{
#if defined(PS2X_ENABLE_DEBUG_UI) && !defined(PLATFORM_VITA)
    const char *threadStatusName(EeThreadStatus status)
    {
        switch (status)
        {
        case EeThreadStatus::Running:
            return "RUN";
        case EeThreadStatus::Ready:
            return "READY";
        case EeThreadStatus::Waiting:
            return "WAIT";
        case EeThreadStatus::Suspended:
            return "SUSPEND";
        case EeThreadStatus::WaitingSuspended:
            return "WAITSUSP";
        case EeThreadStatus::Dormant:
            return "DORMANT";
        default:
            return "?";
        }
    }

    const char *waitTypeName(EeWaitReason waitType)
    {
        switch (waitType)
        {
        case EeWaitReason::None:
            return "NONE";
        case EeWaitReason::Sleep:
            return "SLEEP";
        case EeWaitReason::Semaphore:
            return "SEMA";
        case EeWaitReason::EventFlag:
            return "EVENT";
        case EeWaitReason::VSync:
            return "VSYNC";
        case EeWaitReason::External:
            return "EXTERNAL";
        case EeWaitReason::Mpeg:
            return "MPEG";
        default:
            return "?";
        }
    }

    std::string iopRpcSidName(const ps2x::iop::DebugSnapshot &snapshot, uint32_t sid)
    {
        for (const ps2x::iop::DebugService &service : snapshot.services)
        {
            if (service.active && std::find(service.sids.begin(), service.sids.end(), sid) !=
                service.sids.end())
            {
                return service.name;
            }
        }
        return {};
    }

    std::string pressedPadButtons(uint16_t activeLowButtons)
    {
        struct ButtonName
        {
            uint16_t mask;
            const char *name;
        };
        static constexpr ButtonName buttons[] = {
            {1u << 0, "Select"},
            {1u << 1, "L3"},
            {1u << 2, "R3"},
            {1u << 3, "Start"},
            {1u << 4, "Up"},
            {1u << 5, "Right"},
            {1u << 6, "Down"},
            {1u << 7, "Left"},
            {1u << 8, "L2"},
            {1u << 9, "R2"},
            {1u << 10, "L1"},
            {1u << 11, "R1"},
            {1u << 12, "Triangle"},
            {1u << 13, "Circle"},
            {1u << 14, "Cross"},
            {1u << 15, "Square"},
        };

        std::string out;
        for (const ButtonName &button : buttons)
        {
            if ((activeLowButtons & button.mask) == 0u)
            {
                if (!out.empty())
                {
                    out += ", ";
                }
                out += button.name;
            }
        }
        return out.empty() ? std::string("none") : out;
    }

    std::string rpcDebugFlags(uint32_t flags)
    {
        struct FlagName
        {
            uint32_t mask;
            const char *name;
        };
        static constexpr FlagName names[] = {
            {kSifRpcDebugFlagNowait, "nowait"},
            {kSifRpcDebugFlagHandledByHle, "hle"},
            {kSifRpcDebugFlagCallback, "callback"},
            {kSifRpcDebugFlagMissingClient, "bad-client"},
            {kSifRpcDebugFlagServerDispatch, "server"},
            {kSifRpcDebugFlagUnhandled, "unhandled"},
            {kSifRpcDebugFlagFallbackCopy, "fallback-copy"},
            {kSifRpcDebugFlagFallbackZero, "fallback-zero"},
        };

        std::string out;
        for (const FlagName &name : names)
        {
            if ((flags & name.mask) != 0u)
            {
                if (!out.empty())
                {
                    out += ",";
                }
                out += name.name;
            }
        }
        return out;
    }

    std::string rpcPreviewBytes(const uint8_t *bytes, uint32_t count)
    {
        if (!bytes || count == 0u)
        {
            return "";
        }

        std::string out;
        char item[4] = {};
        for (uint32_t i = 0; i < count; ++i)
        {
            std::snprintf(item, sizeof(item), "%02X", bytes[i]);
            if (!out.empty())
            {
                out.push_back(' ');
            }
            out += item;
        }
        return out;
    }

    template <typename T>
    bool readGuestObjectNoThrow(uint8_t *rdram, uint32_t addr, T &out)
    {
        if (!rdram || addr == 0u)
        {
            return false;
        }

        uint8_t *ptr = getMemPtr(rdram, addr);
        if (!ptr)
        {
            return false;
        }

        std::memcpy(&out, ptr, sizeof(T));
        return true;
    }

    const char *primTypeName(GSPrimType type)
    {
        switch (type)
        {
        case GS_PRIM_POINT:
            return "POINT";
        case GS_PRIM_LINE:
            return "LINE";
        case GS_PRIM_LINESTRIP:
            return "LINE_STRIP";
        case GS_PRIM_TRIANGLE:
            return "TRI";
        case GS_PRIM_TRISTRIP:
            return "TRI_STRIP";
        case GS_PRIM_TRIFAN:
            return "TRI_FAN";
        case GS_PRIM_SPRITE:
            return "SPRITE";
        default:
            return "?";
        }
    }

    const char *gsDebugEventKindName(GSDebugEventKind kind)
    {
        switch (kind)
        {
        case GSDebugEventKind::GifTag:
            return "GIF";
        case GSDebugEventKind::Register:
            return "REG";
        case GSDebugEventKind::Draw:
            return "DRAW";
        case GSDebugEventKind::Transfer:
            return "XFER";
        case GSDebugEventKind::Present:
            return "PRESENT";
        default:
            return "?";
        }
    }

    const char *gifFormatName(uint8_t flg)
    {
        switch (flg)
        {
        case GIF_FMT_PACKED:
            return "PACKED";
        case GIF_FMT_REGLIST:
            return "REGLIST";
        case GIF_FMT_IMAGE:
            return "IMAGE";
        case GIF_FMT_DISABLED:
            return "DISABLED";
        default:
            return "?";
        }
    }

    const char *gsRegName(uint8_t reg)
    {
        switch (reg)
        {
        case GS_REG_PRIM:
            return "PRIM";
        case GS_REG_RGBAQ:
            return "RGBAQ";
        case GS_REG_ST:
            return "ST";
        case GS_REG_UV:
            return "UV";
        case GS_REG_XYZF2:
            return "XYZF2";
        case GS_REG_XYZ2:
            return "XYZ2";
        case GS_REG_TEX0_1:
            return "TEX0_1";
        case GS_REG_TEX0_2:
            return "TEX0_2";
        case GS_REG_CLAMP_1:
            return "CLAMP_1";
        case GS_REG_CLAMP_2:
            return "CLAMP_2";
        case GS_REG_XYZF3:
            return "XYZF3";
        case GS_REG_XYZ3:
            return "XYZ3";
        case GS_REG_TEX1_1:
            return "TEX1_1";
        case GS_REG_TEX1_2:
            return "TEX1_2";
        case GS_REG_TEX2_1:
            return "TEX2_1";
        case GS_REG_TEX2_2:
            return "TEX2_2";
        case GS_REG_XYOFFSET_1:
            return "XYOFFSET_1";
        case GS_REG_XYOFFSET_2:
            return "XYOFFSET_2";
        case GS_REG_PRMODECONT:
            return "PRMODECONT";
        case GS_REG_PRMODE:
            return "PRMODE";
        case GS_REG_TEXCLUT:
            return "TEXCLUT";
        case GS_REG_TEXA:
            return "TEXA";
        case GS_REG_SCISSOR_1:
            return "SCISSOR_1";
        case GS_REG_SCISSOR_2:
            return "SCISSOR_2";
        case GS_REG_ALPHA_1:
            return "ALPHA_1";
        case GS_REG_ALPHA_2:
            return "ALPHA_2";
        case GS_REG_TEST_1:
            return "TEST_1";
        case GS_REG_TEST_2:
            return "TEST_2";
        case GS_REG_FBA_1:
            return "FBA_1";
        case GS_REG_FBA_2:
            return "FBA_2";
        case GS_REG_FRAME_1:
            return "FRAME_1";
        case GS_REG_FRAME_2:
            return "FRAME_2";
        case GS_REG_ZBUF_1:
            return "ZBUF_1";
        case GS_REG_ZBUF_2:
            return "ZBUF_2";
        case GS_REG_BITBLTBUF:
            return "BITBLTBUF";
        case GS_REG_TRXPOS:
            return "TRXPOS";
        case GS_REG_TRXREG:
            return "TRXREG";
        case GS_REG_TRXDIR:
            return "TRXDIR";
        case GS_REG_HWREG:
            return "HWREG";
        case GS_REG_SIGNAL:
            return "SIGNAL";
        case GS_REG_FINISH:
            return "FINISH";
        case GS_REG_LABEL:
            return "LABEL";
        default:
            return "?";
        }
    }

    void textHex32(const char *label, uint32_t value)
    {
        ImGui::Text("%s: 0x%08X", label, value);
    }

    void textHex64(const char *label, uint64_t value)
    {
        ImGui::Text("%s: 0x%016llX", label, static_cast<unsigned long long>(value));
    }

    uint32_t readGuestU32NoThrow(uint8_t *rdram, uint32_t addr)
    {
        if (!rdram || addr == 0u)
        {
            return 0u;
        }

        uint8_t *ptr = getMemPtr(rdram, addr);
        if (!ptr)
        {
            return 0u;
        }

        uint32_t value = 0u;
        std::memcpy(&value, ptr, sizeof(value));
        return value;
    }

    std::string pathToString(const std::filesystem::path &path)
    {
        if (path.empty())
        {
            return std::string("<empty>");
        }
        return path.string();
    }

    void textPath(const char *label, const std::filesystem::path &path)
    {
        const std::string value = pathToString(path);
        ImGui::Text("%s: %s", label, value.c_str());
    }

    std::filesystem::path makeDebugDumpPath(const char *name, uint32_t frameIndex)
    {
        static uint32_t s_dumpCounter = 0u;
        std::filesystem::path dir = std::filesystem::current_path() / "ps2_debug_dumps";
        std::filesystem::create_directories(dir);

        char fileName[128]{};
        std::snprintf(fileName,
                      sizeof(fileName),
                      "%s_frame_%08X_%04u.txt",
                      name,
                      frameIndex,
                      ++s_dumpCounter);
        return dir / fileName;
    }

    void dumpGsContext(std::ostream &out, const char *label, const GSContext &ctx)
    {
        out << label << "\n";
        out << "  FRAME  fbp=" << ctx.frame.fbp
            << " fbw=" << static_cast<unsigned int>(ctx.frame.fbw)
            << " psm=0x" << std::hex << static_cast<unsigned int>(ctx.frame.psm)
            << " fbmsk=0x" << ctx.frame.fbmsk << std::dec << "\n";
        out << "  ZBUF   zbp=" << ctx.zbuf.zbp
            << " psm=0x" << std::hex << static_cast<unsigned int>(ctx.zbuf.psm) << std::dec
            << " zmask=" << (ctx.zbuf.zmask ? 1u : 0u) << "\n";
        out << "  SCISSOR x=" << ctx.scissor.x0 << ".." << ctx.scissor.x1
            << " y=" << ctx.scissor.y0 << ".." << ctx.scissor.y1 << "\n";
        out << "  TEX0   tbp0=" << ctx.tex0.tbp0
            << " tbw=" << static_cast<unsigned int>(ctx.tex0.tbw)
            << " psm=0x" << std::hex << static_cast<unsigned int>(ctx.tex0.psm) << std::dec
            << " size=" << (1u << ctx.tex0.tw) << "x" << (1u << ctx.tex0.th)
            << " tcc=" << static_cast<unsigned int>(ctx.tex0.tcc)
            << " tfx=" << static_cast<unsigned int>(ctx.tex0.tfx)
            << " cbp=" << ctx.tex0.cbp
            << " cpsm=0x" << std::hex << static_cast<unsigned int>(ctx.tex0.cpsm) << std::dec
            << " csm=" << static_cast<unsigned int>(ctx.tex0.csm)
            << " csa=" << static_cast<unsigned int>(ctx.tex0.csa)
            << " cld=" << static_cast<unsigned int>(ctx.tex0.cld) << "\n";
        out << "  XYOFFSET ofx=" << ctx.xyoffset.ofx << " ofy=" << ctx.xyoffset.ofy << "\n";
        out << "  TEST   0x" << std::hex << std::setw(16) << std::setfill('0') << ctx.test << std::setfill(' ') << std::dec
            << " ATE=" << ((ctx.test >> 0) & 1ull)
            << " ATST=" << ((ctx.test >> 1) & 7ull)
            << " AREF=0x" << std::hex << ((ctx.test >> 4) & 0xffull) << std::dec
            << " AFAIL=" << ((ctx.test >> 12) & 3ull)
            << " DATE=" << ((ctx.test >> 14) & 1ull)
            << " DATM=" << ((ctx.test >> 15) & 1ull)
            << " ZTE=" << ((ctx.test >> 16) & 1ull)
            << " ZTST=" << ((ctx.test >> 17) & 3ull) << "\n";
        out << "  ALPHA  0x" << std::hex << std::setw(16) << std::setfill('0') << ctx.alpha << std::setfill(' ') << std::dec << "\n";
        out << "  TEX1   0x" << std::hex << std::setw(16) << std::setfill('0') << ctx.tex1 << std::setfill(' ') << std::dec << "\n";
        out << "  CLAMP  0x" << std::hex << std::setw(16) << std::setfill('0') << ctx.clamp << std::setfill(' ') << std::dec << "\n";
        out << "  FBA    0x" << std::hex << std::setw(16) << std::setfill('0') << ctx.fba << std::setfill(' ') << std::dec << "\n";
    }

    bool writeGsDebugDump(const std::filesystem::path &path,
                          const GSRegisters &regs,
                          const GSDebugSnapshot &gs,
                          const std::vector<GSDebugHistoryEntry> &history,
                          bool currentFrameOnly,
                          bool drawsOnly,
                          uint32_t latestFrame,
                          std::string &error)
    {
        try
        {
            std::filesystem::create_directories(path.parent_path());
            std::ofstream out(path, std::ios::out | std::ios::trunc);
            if (!out)
            {
                error = "failed to open output file";
                return false;
            }

            out << "PS2 Runtime GS debug dump\n";
            out << "path: " << path.string() << "\n";
            out << "latestFrame: " << latestFrame << "\n";
            out << "filters: currentFrameOnly=" << (currentFrameOnly ? 1u : 0u)
                << " drawsOnly=" << (drawsOnly ? 1u : 0u) << "\n\n";

            out << "[GS private registers]\n";
            out << std::hex << std::setfill('0');
            out << "PMODE    0x" << std::setw(16) << regs.pmode << "\n";
            out << "SMODE2   0x" << std::setw(16) << regs.smode2 << "\n";
            out << "DISPFB1  0x" << std::setw(16) << regs.dispfb1 << "\n";
            out << "DISPLAY1 0x" << std::setw(16) << regs.display1 << "\n";
            out << "DISPFB2  0x" << std::setw(16) << regs.dispfb2 << "\n";
            out << "DISPLAY2 0x" << std::setw(16) << regs.display2 << "\n";
            out << "BGCOLOR  0x" << std::setw(16) << regs.bgcolor << "\n";
            out << "CSR      0x" << std::setw(16) << regs.csr.load() << "\n";
            out << "IMR      0x" << std::setw(16) << regs.imr << "\n";
            out << "BUSDIR   0x" << std::setw(16) << regs.busdir << "\n";
            out << "SIGLBLID 0x" << std::setw(16) << regs.siglblid << "\n\n";
            out << std::dec << std::setfill(' ');

            out << "[GS draw state]\n";
            out << "PRIM type=" << primTypeName(gs.prim.type)
                << " iip=" << gs.prim.iip
                << " tme=" << gs.prim.tme
                << " fge=" << gs.prim.fge
                << " abe=" << gs.prim.abe
                << " aa1=" << gs.prim.aa1
                << " fst=" << gs.prim.fst
                << " ctxt=" << gs.prim.ctxt
                << " fix=" << gs.prim.fix << "\n";
            out << "TEXA ta0=0x" << std::hex << static_cast<unsigned int>(gs.texa.ta0) << std::dec
                << " aem=" << (gs.texa.aem ? 1u : 0u)
                << " ta1=0x" << std::hex << static_cast<unsigned int>(gs.texa.ta1) << std::dec
                << " TEXCLUT cbw=" << gs.texclut.cbw
                << " cou=" << gs.texclut.cou
                << " cov=" << gs.texclut.cov << "\n";
            out << "BITBLT sbp=" << gs.bitbltbuf.sbp
                << " sbw=" << gs.bitbltbuf.sbw
                << " spsm=0x" << std::hex << static_cast<unsigned int>(gs.bitbltbuf.spsm) << std::dec
                << " dbp=" << gs.bitbltbuf.dbp
                << " dbw=" << gs.bitbltbuf.dbw
                << " dpsm=0x" << std::hex << static_cast<unsigned int>(gs.bitbltbuf.dpsm) << std::dec << "\n";
            out << "TRXPOS ss=(" << gs.trxpos.ssax << "," << gs.trxpos.ssay << ")"
                << " ds=(" << gs.trxpos.dsax << "," << gs.trxpos.dsay << ")"
                << " dir=" << gs.trxpos.dir
                << " TRXREG=" << gs.trxreg.rrw << "x" << gs.trxreg.rrh
                << " TRXDIR=" << gs.trxdir
                << " copied=" << gs.transferCopiedPixels << "/" << gs.transferTotalPixels
                << " at=(" << gs.transferX << "," << gs.transferY << ")\n";
            out << "Host presentation has=" << (gs.hasHostPresentationFrame ? 1u : 0u)
                << " size=" << gs.hostPresentationWidth << "x" << gs.hostPresentationHeight
                << " displayFbp=" << gs.hostPresentationDisplayFbp
                << " sourceFbp=" << gs.hostPresentationSourceFbp
                << " preferred=" << (gs.hostPresentationUsedPreferred ? 1u : 0u)
                << " lastDisplayBaseBytes=0x" << std::hex << gs.lastDisplayBaseBytes << std::dec
                << " localToHostPending=" << gs.localToHostPendingBytes << "\n";
            out << "Preferred source has=" << (gs.hasPreferredDisplaySource ? 1u : 0u)
                << " frame fbp=" << gs.preferredDisplaySourceFrame.fbp
                << " fbw=" << gs.preferredDisplaySourceFrame.fbw
                << " psm=0x" << std::hex << static_cast<unsigned int>(gs.preferredDisplaySourceFrame.psm) << std::dec
                << " destFbp=" << gs.preferredDisplayDestFbp << "\n\n";

            out << "[GS context state]\n";
            dumpGsContext(out, "Context 0", gs.ctx[0]);
            dumpGsContext(out, "Context 1", gs.ctx[1]);
            out << "\n";

            out << "[GS history]\n";
            out << "seq\tframe\ttick\tkind\tprim\tctx\tframe\tzbuf\ttest\talpha\ttex0\txy\tz\ta\tdetail\tpresent\n";
            for (auto it = history.rbegin(); it != history.rend(); ++it)
            {
                const GSDebugHistoryEntry &row = *it;
                if (currentFrameOnly && row.frameIndex != latestFrame)
                {
                    continue;
                }
                if (drawsOnly && row.kind != GSDebugEventKind::Draw)
                {
                    continue;
                }

                out << row.seq << '\t'
                    << row.frameIndex << '\t'
                    << row.vsyncTick << '\t'
                    << gsDebugEventKindName(row.kind) << '\t'
                    << primTypeName(row.prim.type) << '\t'
                    << (row.prim.ctxt ? 1u : 0u) << '\t'
                    << "fbp=" << row.frame.fbp << "/fbw=" << static_cast<unsigned int>(row.frame.fbw) << "/psm=0x" << std::hex << static_cast<unsigned int>(row.frame.psm) << std::dec << '\t'
                    << "zbp=" << row.zbuf.zbp << "/psm=0x" << std::hex << static_cast<unsigned int>(row.zbuf.psm) << std::dec << "/m=" << (row.zbuf.zmask ? 1u : 0u) << '\t'
                    << "0x" << std::hex << row.test << std::dec << '\t'
                    << "0x" << std::hex << row.alpha << std::dec << '\t'
                    << "tbp=" << row.tex0.tbp0 << "/psm=0x" << std::hex << static_cast<unsigned int>(row.tex0.psm) << std::dec << "/size=" << (1u << row.tex0.tw) << "x" << (1u << row.tex0.th) << "/cbp=" << row.tex0.cbp << '\t';

                if (row.kind == GSDebugEventKind::Draw)
                {
                    out << row.xMin << ".." << row.xMax << "/" << row.yMin << ".." << row.yMax << '\t'
                        << row.zMin << ".." << row.zMax << '\t'
                        << static_cast<unsigned int>(row.aMin) << ".." << static_cast<unsigned int>(row.aMax) << '\t';
                }
                else
                {
                    out << "-\t-\t-\t";
                }

                if (row.kind == GSDebugEventKind::GifTag)
                {
                    out << gifFormatName(row.gifFlg) << " nloop=" << row.gifNloop << " nreg=" << row.gifNreg << " size=" << row.gifSizeBytes;
                }
                else if (row.kind == GSDebugEventKind::Register)
                {
                    out << gsRegName(row.reg) << "(0x" << std::hex << static_cast<unsigned int>(row.reg) << ")=0x" << row.regValue << std::dec;
                }
                else if (row.kind == GSDebugEventKind::Transfer)
                {
                    out << "TRXDIR=" << row.trxdir << " " << row.trxreg.rrw << "x" << row.trxreg.rrh
                        << " pix=" << row.transferPixels << " sbp=" << row.bitbltbuf.sbp << " dbp=" << row.bitbltbuf.dbp;
                }
                else
                {
                    out << "-";
                }
                out << '\t';
                if (row.kind == GSDebugEventKind::Present)
                {
                    out << row.width << "x" << row.height
                        << " display=" << row.displayFbp
                        << " source=" << row.sourceFbp
                        << " pref=" << (row.usedPreferred ? 1u : 0u);
                }
                else
                {
                    out << "-";
                }
                out << '\n';
            }

            return true;
        }
        catch (const std::exception &ex)
        {
            error = ex.what();
            return false;
        }
    }

    void drawGsContext(const char *label, const GSContext &ctx)
    {
        if (!ImGui::TreeNode(label))
        {
            return;
        }

        ImGui::Text("FRAME fbp=%u fbw=%u psm=0x%02X fbmsk=0x%08X",
                    ctx.frame.fbp,
                    ctx.frame.fbw,
                    static_cast<unsigned int>(ctx.frame.psm),
                    ctx.frame.fbmsk);
        ImGui::Text("ZBUF  zbp=%u psm=0x%02X zmask=%u",
                    ctx.zbuf.zbp,
                    static_cast<unsigned int>(ctx.zbuf.psm),
                    ctx.zbuf.zmask ? 1u : 0u);
        ImGui::Text("SCISSOR x=%u..%u y=%u..%u",
                    ctx.scissor.x0,
                    ctx.scissor.x1,
                    ctx.scissor.y0,
                    ctx.scissor.y1);
        ImGui::Text("TEX0 tbp0=%u tbw=%u psm=0x%02X tw=%u th=%u tcc=%u tfx=%u cbp=%u cpsm=0x%02X csm=%u csa=%u cld=%u",
                    ctx.tex0.tbp0,
                    static_cast<unsigned int>(ctx.tex0.tbw),
                    static_cast<unsigned int>(ctx.tex0.psm),
                    static_cast<unsigned int>(ctx.tex0.tw),
                    static_cast<unsigned int>(ctx.tex0.th),
                    static_cast<unsigned int>(ctx.tex0.tcc),
                    static_cast<unsigned int>(ctx.tex0.tfx),
                    ctx.tex0.cbp,
                    static_cast<unsigned int>(ctx.tex0.cpsm),
                    static_cast<unsigned int>(ctx.tex0.csm),
                    static_cast<unsigned int>(ctx.tex0.csa),
                    static_cast<unsigned int>(ctx.tex0.cld));
        ImGui::Text("XYOFFSET ofx=%u ofy=%u", ctx.xyoffset.ofx, ctx.xyoffset.ofy);
        textHex64("TEST", ctx.test);
        ImGui::SameLine();
        ImGui::Text("ATE=%llu ATST=%llu AREF=0x%02llX AFAIL=%llu DATE=%llu DATM=%llu ZTE=%llu ZTST=%llu",
                    (ctx.test >> 0) & 1ull,
                    (ctx.test >> 1) & 7ull,
                    (ctx.test >> 4) & 0xffull,
                    (ctx.test >> 12) & 3ull,
                    (ctx.test >> 14) & 1ull,
                    (ctx.test >> 15) & 1ull,
                    (ctx.test >> 16) & 1ull,
                    (ctx.test >> 17) & 3ull);
        textHex64("ALPHA", ctx.alpha);
        textHex64("TEX1", ctx.tex1);
        textHex64("CLAMP", ctx.clamp);
        textHex64("FBA", ctx.fba);
        ImGui::TreePop();
    }

    void drawHexDump(uint8_t *rdram, uint32_t startAddr, uint32_t bytes)
    {
        bytes = std::clamp<uint32_t>(bytes, 16u, 0x1000u);
        const uint32_t alignedStart = startAddr & ~0x0fu;
        for (uint32_t off = 0u; off < bytes; off += 16u)
        {
            const uint32_t addr = alignedStart + off;
            uint8_t *ptr = getMemPtr(rdram, addr);
            if (!ptr)
            {
                ImGui::Text("%08X: <invalid>", addr);
                continue;
            }

            char hex[16 * 3 + 1]{};
            char ascii[17]{};
            for (uint32_t i = 0u; i < 16u; ++i)
            {
                const uint8_t b = ptr[i];
                std::snprintf(hex + i * 3, sizeof(hex) - i * 3, "%02X ", b);
                ascii[i] = (b >= 32u && b < 127u) ? static_cast<char>(b) : '.';
            }
            ImGui::Text("%08X: %s |%s|", addr, hex, ascii);
        }
    }

    void drawCpuTab(PS2Runtime &runtime, bool showRegisters)
    {
        const bool executingGuest = runtime.eeScheduler().isExecutingGuest();
        const EeKernelSnapshot schedulerSnapshot = runtime.eeScheduler().snapshot();
        const EeThreadSnapshot *selectedThread = nullptr;
        if (!executingGuest)
        {
            const auto running = std::find_if(schedulerSnapshot.threads.begin(),
                                              schedulerSnapshot.threads.end(),
                                              [&](const EeThreadSnapshot &thread)
                                              { return thread.id == schedulerSnapshot.runningThreadId; });
            if (running != schedulerSnapshot.threads.end())
            {
                selectedThread = &*running;
            }
            else
            {
                const auto blocked = std::find_if(schedulerSnapshot.threads.begin(),
                                                  schedulerSnapshot.threads.end(),
                                                  [](const EeThreadSnapshot &thread)
                                                  { return thread.status != EeThreadStatus::Dormant; });
                if (blocked != schedulerSnapshot.threads.end())
                {
                    selectedThread = &*blocked;
                }
                else if (!schedulerSnapshot.threads.empty())
                {
                    selectedThread = &schedulerSnapshot.threads.front();
                }
            }
        }

        const uint32_t pc = selectedThread ? selectedThread->pc : runtime.m_debugPc.load(std::memory_order_relaxed);
        const uint32_t ra = selectedThread ? selectedThread->ra : runtime.m_debugRa.load(std::memory_order_relaxed);
        const uint32_t sp = selectedThread ? selectedThread->sp : runtime.m_debugSp.load(std::memory_order_relaxed);
        const uint32_t gp = selectedThread ? selectedThread->contextGp : runtime.m_debugGp.load(std::memory_order_relaxed);

        ImGui::Text("Runtime: %s", runtime.isStopRequested() ? "stop requested" : "running");
        ImGui::Text("EE executor: %s", executingGuest ? "guest" : "scheduler");
        if (selectedThread)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(thread %d: %s/%s)", selectedThread->id, threadStatusName(selectedThread->status), waitTypeName(selectedThread->waitReason));
        }
        ImGui::Separator();
        textHex32("PC", pc);
        ImGui::SameLine();
        textHex32("RA", ra);
        textHex32("SP", sp);
        ImGui::SameLine();
        textHex32("GP", gp);

        if (ImGui::Button("Copy PC/RA/SP/GP"))
        {
            char buf[256]{};
            std::snprintf(buf, sizeof(buf), "pc=0x%08X ra=0x%08X sp=0x%08X gp=0x%08X", pc, ra, sp, gp);
            ImGui::SetClipboardText(buf);
        }

        ImGui::TextDisabled("full context snapshot is best-effort while guest is running");

        if (showRegisters)
        {
            const R5900Context &cpu = runtime.cpu();
            if (ImGui::BeginTable("gpr", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable))
            {
                ImGui::TableSetupColumn("Reg");
                ImGui::TableSetupColumn("Lo32");
                ImGui::TableSetupColumn("Hi32[1]");
                ImGui::TableSetupColumn("Hi64[2:3]");
                ImGui::TableHeadersRow();
                for (int i = 0; i < 32; ++i)
                {
                    const uint32_t w0 = static_cast<uint32_t>(_mm_extract_epi32(cpu.r[i], 0));
                    const uint32_t w1 = static_cast<uint32_t>(_mm_extract_epi32(cpu.r[i], 1));
                    const uint32_t w2 = static_cast<uint32_t>(_mm_extract_epi32(cpu.r[i], 2));
                    const uint32_t w3 = static_cast<uint32_t>(_mm_extract_epi32(cpu.r[i], 3));
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::Text("r%d", i);
                    ImGui::TableNextColumn();
                    ImGui::Text("0x%08X", w0);
                    ImGui::TableNextColumn();
                    ImGui::Text("0x%08X", w1);
                    ImGui::TableNextColumn();
                    ImGui::Text("0x%08X_%08X", w3, w2);
                }
                ImGui::EndTable();
            }

            ImGui::SeparatorText("COP0");
            ImGui::Text("Status=0x%08X Cause=0x%08X EPC=0x%08X Count=0x%08X Compare=0x%08X BadVAddr=0x%08X",
                        cpu.cop0_status,
                        cpu.cop0_cause,
                        cpu.cop0_epc,
                        cpu.cop0_count,
                        cpu.cop0_compare,
                        cpu.cop0_badvaddr);
        }
    }

    void drawThreadsTab(PS2Runtime &runtime)
    {
        const EeKernelSnapshot snapshot = runtime.eeScheduler().snapshot();
        ImGui::Text("Threads: %zu running=%d", snapshot.threads.size(), snapshot.runningThreadId);
        ImGui::Text("EE cycle: %llu  slice end: %llu  next event: %llu",
                    static_cast<unsigned long long>(snapshot.eeCycle),
                    static_cast<unsigned long long>(snapshot.sliceEndCycle),
                    static_cast<unsigned long long>(snapshot.nextEventCycle));
        if (ImGui::BeginTable("threads", 15, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY, ImVec2(0, 320)))
        {
            ImGui::TableSetupColumn("ID");
            ImGui::TableSetupColumn("Status");
            ImGui::TableSetupColumn("Wait");
            ImGui::TableSetupColumn("WaitId");
            ImGui::TableSetupColumn("PC");
            ImGui::TableSetupColumn("RA");
            ImGui::TableSetupColumn("SP");
            ImGui::TableSetupColumn("Ctx GP");
            ImGui::TableSetupColumn("Entry");
            ImGui::TableSetupColumn("Stack");
            ImGui::TableSetupColumn("GP");
            ImGui::TableSetupColumn("Prio");
            ImGui::TableSetupColumn("Wake");
            ImGui::TableSetupColumn("Susp");
            ImGui::TableSetupColumn("Inv");
            ImGui::TableHeadersRow();
            for (const EeThreadSnapshot &row : snapshot.threads)
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%d", row.id);
                ImGui::TableNextColumn();
                ImGui::Text("%s", threadStatusName(row.status));
                ImGui::TableNextColumn();
                ImGui::Text("%s", waitTypeName(row.waitReason));
                ImGui::TableNextColumn();
                ImGui::Text("%d", row.waitId);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.pc);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.ra);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.sp);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.contextGp);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.entry);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X/%u", row.stack, row.stackSize);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.gp);
                ImGui::TableNextColumn();
                ImGui::Text("%d/%d", row.currentPriority, row.initialPriority);
                ImGui::TableNextColumn();
                ImGui::Text("%u", row.wakeupCount);
                ImGui::TableNextColumn();
                ImGui::Text("%d", row.suspendCount);
                ImGui::TableNextColumn();
                ImGui::Text("%u", row.invocationDepth);
            }
            ImGui::EndTable();
        }
    }

    void drawKernelTab(PS2Runtime &runtime)
    {
        const EeKernelSnapshot snapshot = runtime.eeScheduler().snapshot();
        ImGui::SeparatorText("Semaphores");
        {
            if (ImGui::BeginTable("semas", 7, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable))
            {
                ImGui::TableSetupColumn("ID");
                ImGui::TableSetupColumn("Count");
                ImGui::TableSetupColumn("Max");
                ImGui::TableSetupColumn("Init");
                ImGui::TableSetupColumn("Waiters");
                ImGui::TableSetupColumn("Attr");
                ImGui::TableSetupColumn("Deleted");
                ImGui::TableHeadersRow();
                for (const EeSemaphoreSnapshot &sema : snapshot.semaphores)
                {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", sema.id);
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", sema.count);
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", sema.maxCount);
                    ImGui::TableNextColumn();
                    ImGui::Text("-");
                    ImGui::TableNextColumn();
                    ImGui::Text("%u", sema.waiters);
                    ImGui::TableNextColumn();
                    ImGui::Text("-");
                    ImGui::TableNextColumn();
                    ImGui::Text("0");
                }
                ImGui::EndTable();
            }
        }

        ImGui::SeparatorText("Event flags");
        {
            if (ImGui::BeginTable("evf", 6, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable))
            {
                ImGui::TableSetupColumn("ID");
                ImGui::TableSetupColumn("Bits");
                ImGui::TableSetupColumn("Init");
                ImGui::TableSetupColumn("Waiters");
                ImGui::TableSetupColumn("Attr");
                ImGui::TableSetupColumn("Deleted");
                ImGui::TableHeadersRow();
                for (const EeEventFlagSnapshot &evf : snapshot.eventFlags)
                {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", evf.id);
                    ImGui::TableNextColumn();
                    ImGui::Text("0x%08X", evf.bits);
                    ImGui::TableNextColumn();
                    ImGui::Text("0x%08X", evf.initBits);
                    ImGui::TableNextColumn();
                    ImGui::Text("%u", evf.waiters);
                    ImGui::TableNextColumn();
                    ImGui::Text("0x%08X", evf.attr);
                    ImGui::TableNextColumn();
                    ImGui::Text("0");
                }
                ImGui::EndTable();
            }
        }
    }

    void drawIopTab(PS2Runtime &runtime)
    {
        uint8_t *rdram = runtime.memory().getRDRAM();
        const ps2x::iop::DebugSnapshot iopSnapshot = runtime.iopDebugSnapshot();

        struct ModuleRow
        {
            int32_t id = 0;
            std::string path;
            std::string pathKey;
            uint32_t refCount = 0;
            bool loaded = false;
        };

        std::vector<ModuleRow> modules;
        uint32_t moduleLogCount = 0;
        int32_t nextModuleId = 0;
        {
            std::lock_guard<std::mutex> lock(g_sif_module_mutex);
            modules.reserve(g_sif_modules_by_id.size());
            for (const auto &[id, record] : g_sif_modules_by_id)
            {
                ModuleRow row{};
                row.id = id;
                row.path = record.path;
                row.pathKey = record.pathKey;
                row.refCount = record.refCount;
                row.loaded = record.loaded;
                modules.push_back(std::move(row));
            }
            moduleLogCount = g_sif_module_log_count;
            nextModuleId = g_next_sif_module_id;
        }
        std::sort(modules.begin(), modules.end(), [](const ModuleRow &a, const ModuleRow &b)
                  { return a.id < b.id; });

        struct RpcServerRow
        {
            uint32_t sid = 0;
            uint32_t sdPtr = 0;
            bool readable = false;
            t_SifRpcServerData sd{};
        };

        struct RpcClientRow
        {
            uint32_t clientPtr = 0;
            bool busy = false;
            uint32_t lastRpc = 0;
            uint32_t sid = 0;
            bool readable = false;
            t_SifRpcClientData cd{};
        };

        std::vector<RpcServerRow> servers;
        std::vector<RpcClientRow> clients;
        bool rpcInitialized = false;
        uint32_t rpcNextId = 0;
        uint32_t rpcPacketIndex = 0;
        uint32_t rpcServerIndex = 0;
        uint32_t rpcActiveQueue = 0;
        {
            std::lock_guard<std::mutex> lock(g_rpc_mutex);
            rpcInitialized = g_rpc_initialized;
            rpcNextId = g_rpc_next_id;
            rpcPacketIndex = g_rpc_packet_index;
            rpcServerIndex = g_rpc_server_index;
            rpcActiveQueue = g_rpc_active_queue;
            servers.reserve(g_rpc_servers.size());
            for (const auto &[sid, state] : g_rpc_servers)
            {
                RpcServerRow row{};
                row.sid = sid;
                row.sdPtr = state.sd_ptr;
                row.readable = readGuestObjectNoThrow(rdram, state.sd_ptr, row.sd);
                servers.push_back(row);
            }

            clients.reserve(g_rpc_clients.size());
            for (const auto &[clientPtr, state] : g_rpc_clients)
            {
                RpcClientRow row{};
                row.clientPtr = clientPtr;
                row.busy = state.busy;
                row.lastRpc = state.last_rpc;
                row.sid = state.sid;
                row.readable = readGuestObjectNoThrow(rdram, clientPtr, row.cd);
                clients.push_back(row);
            }
        }
        std::sort(servers.begin(), servers.end(), [](const RpcServerRow &a, const RpcServerRow &b)
                  { return a.sid < b.sid; });
        std::sort(clients.begin(), clients.end(), [](const RpcClientRow &a, const RpcClientRow &b)
                  { return a.clientPtr < b.clientPtr; });

        auto hasServer = [&](uint32_t sid)
        {
            return std::any_of(servers.begin(), servers.end(), [sid](const RpcServerRow &row)
                               { return row.sid == sid; });
        };

        ImGui::SeparatorText("IOP / SIF modules");
        ImGui::Text("Tracked modules: %zu loaded=%zu nextId=%d moduleLogs=%u",
                    modules.size(),
                    static_cast<size_t>(std::count_if(modules.begin(), modules.end(), [](const ModuleRow &row)
                                                      { return row.loaded; })),
                    nextModuleId,
                    moduleLogCount);
        ImGui::TextDisabled("This table is fed by SifLoadModule/SifLoadModuleBuffer/SifStopModule tracking.");

        if (ImGui::BeginTable("iop_modules", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY, ImVec2(0, 180)))
        {
            ImGui::TableSetupColumn("ID");
            ImGui::TableSetupColumn("Loaded");
            ImGui::TableSetupColumn("Refs");
            ImGui::TableSetupColumn("Key");
            ImGui::TableSetupColumn("Path");
            ImGui::TableHeadersRow();
            for (const ModuleRow &row : modules)
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%d", row.id);
                ImGui::TableNextColumn();
                ImGui::Text("%s", row.loaded ? "yes" : "no");
                ImGui::TableNextColumn();
                ImGui::Text("%u", row.refCount);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(row.pathKey.c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(row.path.c_str());
            }
            ImGui::EndTable();
        }

        ImGui::SeparatorText("ps2xIOP HLE services");
        if (ImGui::BeginTable("iop_hle_services", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable))
        {
            ImGui::TableSetupColumn("Service");
            ImGui::TableSetupColumn("Active");
            ImGui::TableSetupColumn("SID");
            ImGui::TableSetupColumn("EE server");
            ImGui::TableSetupColumn("Metrics");
            ImGui::TableHeadersRow();
            for (const ps2x::iop::DebugService &service : iopSnapshot.services)
            {
                if (service.sids.empty())
                {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(service.name.c_str());
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(service.active ? "yes" : "no");
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted("-");
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted("-");
                    ImGui::TableNextColumn();
                    ImGui::Text("%zu", service.metrics.size());
                    continue;
                }

                for (const uint32_t sid : service.sids)
                {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(service.name.c_str());
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(service.active ? "yes" : "no");
                    ImGui::TableNextColumn();
                    ImGui::Text("0x%08X", sid);
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(hasServer(sid) ? "yes" : "no");
                    ImGui::TableNextColumn();
                    if (service.metrics.empty())
                    {
                        ImGui::TextUnformatted("-");
                    }
                    else
                    {
                        std::string metrics;
                        for (const ps2x::iop::DebugMetric &metric : service.metrics)
                        {
                            if (!metrics.empty())
                            {
                                metrics += ", ";
                            }
                            std::ostringstream value;
                            value << metric.name << "=";
                            if (metric.hexadecimal)
                            {
                                value << "0x" << std::hex << metric.value;
                            }
                            else
                            {
                                value << std::dec << metric.value;
                            }
                            metrics += value.str();
                        }
                        ImGui::TextUnformatted(metrics.c_str());
                    }
                }
            }
            ImGui::EndTable();
        }

        for (const std::string &diagnostic : iopSnapshot.diagnostics)
        {
            ImGui::TextDisabled("%s", diagnostic.c_str());
        }

        ImGui::SeparatorText("SIF RPC state");
        ImGui::Text("initialized=%u servers=%zu clients=%zu nextId=%u packetIndex=%u serverIndex=%u activeQueue=0x%08X",
                    rpcInitialized ? 1u : 0u,
                    servers.size(),
                    clients.size(),
                    rpcNextId,
                    rpcPacketIndex,
                    rpcServerIndex,
                    rpcActiveQueue);

        if (ImGui::BeginTable("rpc_servers", 10, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY, ImVec2(0, 180)))
        {
            ImGui::TableSetupColumn("SID");
            ImGui::TableSetupColumn("Name");
            ImGui::TableSetupColumn("sd*");
            ImGui::TableSetupColumn("func");
            ImGui::TableSetupColumn("buf");
            ImGui::TableSetupColumn("size");
            ImGui::TableSetupColumn("cfunc");
            ImGui::TableSetupColumn("queue");
            ImGui::TableSetupColumn("recv");
            ImGui::TableSetupColumn("rpc#");
            ImGui::TableHeadersRow();
            for (const RpcServerRow &row : servers)
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.sid);
                ImGui::TableNextColumn();
                const std::string serviceName = iopRpcSidName(iopSnapshot, row.sid);
                ImGui::TextUnformatted(serviceName.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.sdPtr);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.readable ? row.sd.func : 0u);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.readable ? row.sd.buf : 0u);
                ImGui::TableNextColumn();
                ImGui::Text("%d", row.readable ? row.sd.size : 0);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.readable ? row.sd.cfunc : 0u);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.readable ? row.sd.base : 0u);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X/%d", row.readable ? row.sd.recvbuf : 0u, row.readable ? row.sd.rsize : 0);
                ImGui::TableNextColumn();
                ImGui::Text("%d", row.readable ? row.sd.rpc_number : 0);
            }
            ImGui::EndTable();
        }

        if (ImGui::BeginTable("rpc_clients", 9, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY, ImVec2(0, 160)))
        {
            ImGui::TableSetupColumn("client*");
            ImGui::TableSetupColumn("SID");
            ImGui::TableSetupColumn("Name");
            ImGui::TableSetupColumn("Busy");
            ImGui::TableSetupColumn("LastRpc");
            ImGui::TableSetupColumn("cmd");
            ImGui::TableSetupColumn("buf");
            ImGui::TableSetupColumn("cbuf");
            ImGui::TableSetupColumn("server*");
            ImGui::TableHeadersRow();
            for (const RpcClientRow &row : clients)
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.clientPtr);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.sid);
                ImGui::TableNextColumn();
                const std::string serviceName = iopRpcSidName(iopSnapshot, row.sid);
                ImGui::TextUnformatted(serviceName.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%u", row.busy ? 1u : 0u);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.lastRpc);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.readable ? row.cd.command : 0u);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.readable ? row.cd.buf : 0u);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.readable ? row.cd.cbuf : 0u);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.readable ? row.cd.server : 0u);
            }
            ImGui::EndTable();
        }
    }

    void drawRpcHistoryTab(PS2Runtime &runtime)
    {
        const ps2x::iop::DebugSnapshot iopSnapshot = runtime.iopDebugSnapshot();
        std::vector<SifRpcDebugEvent> events;
        uint64_t nextSeq = 0;
        {
            std::lock_guard<std::mutex> lock(g_rpc_mutex);
            nextSeq = g_sif_rpc_debug_next_seq;
            events.reserve(kSifRpcDebugHistoryCount);
            for (size_t i = 0; i < kSifRpcDebugHistoryCount; ++i)
            {
                const SifRpcDebugEvent &event = g_sif_rpc_debug_history[i];
                if (event.seq != 0u)
                {
                    events.push_back(event);
                }
            }
        }
        std::sort(events.begin(), events.end(), [](const SifRpcDebugEvent &a, const SifRpcDebugEvent &b)
                  { return a.seq > b.seq; });

        ImGui::Text("RPC events: %zu captured, nextSeq=%llu", events.size(), static_cast<unsigned long long>(nextSeq));
        ImGui::TextDisabled("Ring buffer fed by SifInitRpc/SifBindRpc/SifRegisterRpc/SifCallRpc.");

        static bool onlyCalls = false;
        static bool hideBindNoise = false;
        ImGui::Checkbox("Only CallRpc", &onlyCalls);
        ImGui::SameLine();
        ImGui::Checkbox("Hide bind/register/init", &hideBindNoise);

        ImGui::SeparatorText("IOP/RPC tracer");
        ImGui::TextDisabled("Unhandled rows are RPC calls that no HLE service or EE server callback consumed; the runtime used copy/zero fallback.");
        static bool tracerOnlyUnhandled = true;
        ImGui::Checkbox("Only unhandled", &tracerOnlyUnhandled);
        if (ImGui::BeginTable("iop_rpc_tracer", 9,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable |
                                  ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp,
                              ImVec2(0, 220)))
        {
            ImGui::TableSetupColumn("Seq");
            ImGui::TableSetupColumn("SID");
            ImGui::TableSetupColumn("Name");
            ImGui::TableSetupColumn("Rpc#");
            ImGui::TableSetupColumn("PC");
            ImGui::TableSetupColumn("Send");
            ImGui::TableSetupColumn("Recv");
            ImGui::TableSetupColumn("Send[0..15]");
            ImGui::TableSetupColumn("Recv[0..15]");
            ImGui::TableHeadersRow();

            for (const SifRpcDebugEvent &event : events)
            {
                const char *op = event.op ? event.op : "";
                if (std::strcmp(op, "CallRpc") != 0)
                {
                    continue;
                }
                const bool unhandled = (event.flags & kSifRpcDebugFlagUnhandled) != 0u;
                if (tracerOnlyUnhandled && !unhandled)
                {
                    continue;
                }

                const std::string sendPreview = rpcPreviewBytes(event.sendPreview, event.sendPreviewSize);
                const std::string recvPreview = rpcPreviewBytes(event.recvPreview, event.recvPreviewSize);

                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%llu", static_cast<unsigned long long>(event.seq));
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", event.sid);
                ImGui::TableNextColumn();
                const std::string serviceName = iopRpcSidName(iopSnapshot, event.sid);
                ImGui::TextUnformatted(serviceName.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", event.rpcNum);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", event.pc);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X/%u", event.sendBuf, event.sendSize);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X/%u", event.recvBuf, event.recvSize);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(sendPreview.c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(recvPreview.c_str());
            }
            ImGui::EndTable();
        }

        if (ImGui::BeginTable("rpc_history", 20,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable |
                                  ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp,
                              ImVec2(0, 360)))
        {
            ImGui::TableSetupColumn("Seq");
            ImGui::TableSetupColumn("Op");
            ImGui::TableSetupColumn("TID");
            ImGui::TableSetupColumn("PC");
            ImGui::TableSetupColumn("RA");
            ImGui::TableSetupColumn("SID");
            ImGui::TableSetupColumn("Name");
            ImGui::TableSetupColumn("Rpc#");
            ImGui::TableSetupColumn("Client");
            ImGui::TableSetupColumn("Server");
            ImGui::TableSetupColumn("Send");
            ImGui::TableSetupColumn("SSize");
            ImGui::TableSetupColumn("Recv");
            ImGui::TableSetupColumn("RSize");
            ImGui::TableSetupColumn("ResultPtr");
            ImGui::TableSetupColumn("Mode");
            ImGui::TableSetupColumn("EndFunc");
            ImGui::TableSetupColumn("EndParam");
            ImGui::TableSetupColumn("Sema");
            ImGui::TableSetupColumn("Flags");
            ImGui::TableHeadersRow();

            for (const SifRpcDebugEvent &event : events)
            {
                const char *op = event.op ? event.op : "";
                if (onlyCalls && std::strcmp(op, "CallRpc") != 0)
                {
                    continue;
                }
                if (hideBindNoise && std::strcmp(op, "CallRpc") != 0)
                {
                    continue;
                }

                const std::string flags = rpcDebugFlags(event.flags);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%llu", static_cast<unsigned long long>(event.seq));
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(op);
                ImGui::TableNextColumn();
                ImGui::Text("%u", event.threadId);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", event.pc);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", event.ra);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", event.sid);
                ImGui::TableNextColumn();
                const std::string serviceName = iopRpcSidName(iopSnapshot, event.sid);
                ImGui::TextUnformatted(serviceName.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", event.rpcNum);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", event.clientPtr);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", event.serverPtr);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", event.sendBuf);
                ImGui::TableNextColumn();
                ImGui::Text("%u", event.sendSize);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", event.recvBuf);
                ImGui::TableNextColumn();
                ImGui::Text("%u", event.recvSize);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", event.resultPtr);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", event.mode);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", event.endFunc);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", event.endParam);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", event.semaId);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(flags.c_str());
            }
            ImGui::EndTable();
        }
    }

    void drawPadBytes(const uint8_t *data, size_t size)
    {
        char bytes[3 * 32 + 1]{};
        const size_t count = std::min<size_t>(size, 32u);
        for (size_t i = 0; i < count; ++i)
        {
            std::snprintf(bytes + (i * 3), sizeof(bytes) - (i * 3), "%02X ", data[i]);
        }
        ImGui::TextUnformatted(bytes);
    }

    void drawPadTab()
    {
        const ps2_stubs::PadDebugSnapshot snapshot = ps2_stubs::getPadDebugSnapshot();

        ImGui::SeparatorText("PAD global state");
        ImGui::Text("override=%u readLogCount=%d", snapshot.overrideEnabled ? 1u : 0u, snapshot.readLogCount);
        ImGui::SameLine();
        ImGui::Text("override buttons=0x%04X lx=%u ly=%u rx=%u ry=%u",
                    snapshot.overrideButtons,
                    snapshot.overrideLx,
                    snapshot.overrideLy,
                    snapshot.overrideRx,
                    snapshot.overrideRy);
        ImGui::Text("override pressed: %s", pressedPadButtons(snapshot.overrideButtons).c_str());

        if (ImGui::BeginTable("pad_ports", 15, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable))
        {
            ImGui::TableSetupColumn("Port");
            ImGui::TableSetupColumn("Slot");
            ImGui::TableSetupColumn("Open");
            ImGui::TableSetupColumn("Mode");
            ImGui::TableSetupColumn("Pressure");
            ImGui::TableSetupColumn("Req");
            ImGui::TableSetupColumn("DMA");
            ImGui::TableSetupColumn("Read#");
            ImGui::TableSetupColumn("ReadAddr");
            ImGui::TableSetupColumn("Source");
            ImGui::TableSetupColumn("Buttons raw");
            ImGui::TableSetupColumn("Pressed");
            ImGui::TableSetupColumn("LX/LY");
            ImGui::TableSetupColumn("RX/RY");
            ImGui::TableSetupColumn("Mask");
            ImGui::TableHeadersRow();

            for (size_t port = 0; port < ps2_stubs::kPadDebugPortCount; ++port)
            {
                for (size_t slot = 0; slot < ps2_stubs::kPadDebugSlotCount; ++slot)
                {
                    const ps2_stubs::PadDebugPortSnapshot &row = snapshot.ports[port][slot];
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::Text("%zu", port);
                    ImGui::TableNextColumn();
                    ImGui::Text("%zu", slot);
                    ImGui::TableNextColumn();
                    ImGui::Text("%u", row.open ? 1u : 0u);
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(row.analogMode ? "analog" : "digital");
                    ImGui::TableNextColumn();
                    ImGui::Text("%u", row.pressureEnabled ? 1u : 0u);
                    ImGui::TableNextColumn();
                    ImGui::Text("0x%08X", row.reqState);
                    ImGui::TableNextColumn();
                    ImGui::Text("0x%08X", row.dmaAddr);
                    ImGui::TableNextColumn();
                    ImGui::Text("%u", row.readCount);
                    ImGui::TableNextColumn();
                    ImGui::Text("0x%08X", row.lastReadDataAddr);
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(row.lastUsedOverride ? "override" : (row.lastUsedBackend ? "backend" : "fallback"));
                    ImGui::TableNextColumn();
                    ImGui::Text("0x%04X", row.lastButtons);
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(pressedPadButtons(row.lastButtons).c_str());
                    ImGui::TableNextColumn();
                    ImGui::Text("%u/%u", row.lx, row.ly);
                    ImGui::TableNextColumn();
                    ImGui::Text("%u/%u", row.rx, row.ry);
                    ImGui::TableNextColumn();
                    ImGui::Text("0x%04X", row.buttonMask);
                }
            }
            ImGui::EndTable();
        }

        ImGui::SeparatorText("Last scePadRead bytes");
        for (size_t port = 0; port < ps2_stubs::kPadDebugPortCount; ++port)
        {
            for (size_t slot = 0; slot < ps2_stubs::kPadDebugSlotCount; ++slot)
            {
                const ps2_stubs::PadDebugPortSnapshot &row = snapshot.ports[port][slot];
                ImGui::Text("port=%zu slot=%zu ok=%u data:", port, slot, row.lastReadOk ? 1u : 0u);
                ImGui::SameLine();
                drawPadBytes(row.lastData, ps2_stubs::kPadDebugDataSize);
            }
        }

        ImGui::SeparatorText("PS2 active-low button layout");
        ImGui::TextUnformatted("byte[2:3] raw is active-low: 0 means pressed, 1 means released.");
        ImGui::TextUnformatted("bits: Select,L3,R3,Start,Up,Right,Down,Left,L2,R2,L1,R1,Triangle,Circle,Cross,Square");
    }

    void drawGsTab(PS2Runtime &runtime)
    {
        GSRegisters &regs = runtime.memory().gs();
        const GSDebugSnapshot gs = runtime.gs().getDebugSnapshot();

        ImGui::SeparatorText("GS private registers");
        if (ImGui::BeginTable("gspriv", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable))
        {
            auto row64 = [](const char *name, uint64_t value)
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(name);
                ImGui::TableNextColumn();
                ImGui::Text("0x%016llX", static_cast<unsigned long long>(value));
                ImGui::TableNextColumn();
                ImGui::Text("%llu", static_cast<unsigned long long>(value));
                ImGui::TableNextColumn();
                ImGui::Text("lo=0x%08X hi=0x%08X", static_cast<uint32_t>(value), static_cast<uint32_t>(value >> 32));
            };
            ImGui::TableSetupColumn("Reg");
            ImGui::TableSetupColumn("Hex64");
            ImGui::TableSetupColumn("Dec");
            ImGui::TableSetupColumn("Split");
            ImGui::TableHeadersRow();
            row64("PMODE", regs.pmode);
            row64("SMODE2", regs.smode2);
            row64("DISPFB1", regs.dispfb1);
            row64("DISPLAY1", regs.display1);
            row64("DISPFB2", regs.dispfb2);
            row64("DISPLAY2", regs.display2);
            row64("BGCOLOR", regs.bgcolor);
            row64("CSR", regs.csr.load());
            row64("IMR", regs.imr);
            row64("BUSDIR", regs.busdir);
            row64("SIGLBLID", regs.siglblid);
            ImGui::EndTable();
        }

        ImGui::SeparatorText("GS draw state");
        ImGui::Text("PRIM type=%s iip=%u tme=%u fge=%u abe=%u aa1=%u fst=%u ctxt=%u fix=%u",
                    primTypeName(gs.prim.type), gs.prim.iip, gs.prim.tme, gs.prim.fge, gs.prim.abe,
                    gs.prim.aa1, gs.prim.fst, gs.prim.ctxt, gs.prim.fix);
        ImGui::Text("TEXA ta0=0x%02X aem=%u ta1=0x%02X | TEXCLUT cbw=%u cou=%u cov=%u",
                    gs.texa.ta0, gs.texa.aem ? 1u : 0u, gs.texa.ta1, gs.texclut.cbw, gs.texclut.cou, gs.texclut.cov);
        ImGui::Text("BITBLT sbp=%u sbw=%u spsm=0x%02X dbp=%u dbw=%u dpsm=0x%02X",
                    gs.bitbltbuf.sbp, gs.bitbltbuf.sbw, gs.bitbltbuf.spsm, gs.bitbltbuf.dbp, gs.bitbltbuf.dbw, gs.bitbltbuf.dpsm);
        ImGui::Text("TRXPOS ss=(%u,%u) ds=(%u,%u) dir=%u | TRXREG %ux%u TRXDIR=%u copied=%u/%u at=(%u,%u)",
                    gs.trxpos.ssax, gs.trxpos.ssay, gs.trxpos.dsax, gs.trxpos.dsay, gs.trxpos.dir,
                    gs.trxreg.rrw, gs.trxreg.rrh, gs.trxdir, gs.transferCopiedPixels, gs.transferTotalPixels,
                    gs.transferX, gs.transferY);
        ImGui::Text("Host presentation: has=%u size=%ux%u displayFbp=%u sourceFbp=%u preferred=%u lastDisplayBaseBytes=0x%08X localToHostPending=%zu",
                    gs.hasHostPresentationFrame ? 1u : 0u,
                    gs.hostPresentationWidth,
                    gs.hostPresentationHeight,
                    gs.hostPresentationDisplayFbp,
                    gs.hostPresentationSourceFbp,
                    gs.hostPresentationUsedPreferred ? 1u : 0u,
                    gs.lastDisplayBaseBytes,
                    gs.localToHostPendingBytes);
        ImGui::Text("Preferred source: has=%u frame fbp=%u fbw=%u psm=0x%02X destFbp=%u",
                    gs.hasPreferredDisplaySource ? 1u : 0u,
                    gs.preferredDisplaySourceFrame.fbp,
                    gs.preferredDisplaySourceFrame.fbw,
                    gs.preferredDisplaySourceFrame.psm,
                    gs.preferredDisplayDestFbp);

        drawGsContext("Context 0", gs.ctx[0]);
        drawGsContext("Context 1", gs.ctx[1]);

        ImGui::SeparatorText("GS history");
        bool gsHistoryPaused = runtime.gs().isDebugHistoryPaused();
        std::vector<GSDebugHistoryEntry> history = runtime.gs().getDebugHistory();
        uint32_t latestFrame = 0u;
        if (!history.empty())
        {
            latestFrame = history.back().frameIndex;
        }

        static bool s_gsHistoryCurrentFrameOnly = false;
        static bool s_gsHistoryDrawsOnly = false;
        static std::string s_lastGsDumpPath;
        static std::string s_lastGsDumpError;

        ImGui::Text("Ring entries: %zu / 512%s", history.size(), gsHistoryPaused ? " (paused)" : "");
        ImGui::SameLine();
        if (ImGui::Button("Clear GS history"))
        {
            runtime.gs().clearDebugHistory();
            history.clear();
            latestFrame = 0u;
        }
        ImGui::SameLine();
        if (ImGui::Checkbox("Pause capture", &gsHistoryPaused))
        {
            runtime.gs().setDebugHistoryPaused(gsHistoryPaused);
        }
        ImGui::SameLine();
        if (ImGui::Button("Dump GS TXT"))
        {
            s_lastGsDumpError.clear();
            const std::filesystem::path dumpPath = makeDebugDumpPath("gs_history", latestFrame);
            if (writeGsDebugDump(dumpPath, regs, gs, history, s_gsHistoryCurrentFrameOnly, s_gsHistoryDrawsOnly, latestFrame, s_lastGsDumpError))
            {
                s_lastGsDumpPath = dumpPath.string();
                ImGui::SetClipboardText(s_lastGsDumpPath.c_str());
            }
            else
            {
                s_lastGsDumpPath.clear();
            }
        }
        if (gsHistoryPaused)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("history capture stopped");
        }

        ImGui::Checkbox("Current frame only", &s_gsHistoryCurrentFrameOnly);
        ImGui::SameLine();
        ImGui::Checkbox("Draws only", &s_gsHistoryDrawsOnly);
        if (!s_lastGsDumpPath.empty())
        {
            ImGui::TextDisabled("Last dump copied to clipboard: %s", s_lastGsDumpPath.c_str());
        }
        if (!s_lastGsDumpError.empty())
        {
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "Dump failed: %s", s_lastGsDumpError.c_str());
        }

        if (ImGui::BeginTable("gs_history", 16, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX, ImVec2(0, 260)))
        {
            ImGui::TableSetupColumn("Seq");
            ImGui::TableSetupColumn("Frame");
            ImGui::TableSetupColumn("Tick");
            ImGui::TableSetupColumn("Kind");
            ImGui::TableSetupColumn("Prim");
            ImGui::TableSetupColumn("Ctx");
            ImGui::TableSetupColumn("FBP/PSM");
            ImGui::TableSetupColumn("ZBP/PSM");
            ImGui::TableSetupColumn("TEST");
            ImGui::TableSetupColumn("ALPHA");
            ImGui::TableSetupColumn("TEX0");
            ImGui::TableSetupColumn("XY");
            ImGui::TableSetupColumn("Z");
            ImGui::TableSetupColumn("A");
            ImGui::TableSetupColumn("GIF/REG/XFER");
            ImGui::TableSetupColumn("Present");
            ImGui::TableHeadersRow();

            for (auto it = history.rbegin(); it != history.rend(); ++it)
            {
                const GSDebugHistoryEntry &row = *it;
                if (s_gsHistoryCurrentFrameOnly && row.frameIndex != latestFrame)
                {
                    continue;
                }
                if (s_gsHistoryDrawsOnly && row.kind != GSDebugEventKind::Draw)
                {
                    continue;
                }

                const uint64_t test = row.test;
                const uint64_t alpha = row.alpha;
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%llu", static_cast<unsigned long long>(row.seq));
                ImGui::TableNextColumn();
                ImGui::Text("%u", row.frameIndex);
                ImGui::TableNextColumn();
                ImGui::Text("%llu", static_cast<unsigned long long>(row.vsyncTick));
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(gsDebugEventKindName(row.kind));
                ImGui::TableNextColumn();
                ImGui::Text("%s", primTypeName(row.prim.type));
                ImGui::TableNextColumn();
                ImGui::Text("%u", row.prim.ctxt ? 1u : 0u);
                ImGui::TableNextColumn();
                ImGui::Text("%u/%u/0x%02X", row.frame.fbp, row.frame.fbw, row.frame.psm);
                ImGui::TableNextColumn();
                ImGui::Text("%u/0x%02X m=%u", row.zbuf.zbp, row.zbuf.psm, row.zbuf.zmask ? 1u : 0u);
                ImGui::TableNextColumn();
                ImGui::Text("ATE=%llu ATST=%llu AREF=%02llX AFAIL=%llu ZTE=%llu ZTST=%llu",
                            (test >> 0) & 1ull,
                            (test >> 1) & 7ull,
                            (test >> 4) & 0xffull,
                            (test >> 12) & 3ull,
                            (test >> 16) & 1ull,
                            (test >> 17) & 3ull);
                ImGui::TableNextColumn();
                ImGui::Text("0x%016llX", static_cast<unsigned long long>(alpha));
                ImGui::TableNextColumn();
                ImGui::Text("tbp=%u psm=0x%02X %ux%u cbp=%u cpsm=0x%02X",
                            row.tex0.tbp0,
                            row.tex0.psm,
                            1u << row.tex0.tw,
                            1u << row.tex0.th,
                            row.tex0.cbp,
                            row.tex0.cpsm);
                ImGui::TableNextColumn();
                if (row.kind == GSDebugEventKind::Draw)
                    ImGui::Text("%.1f..%.1f / %.1f..%.1f", row.xMin, row.xMax, row.yMin, row.yMax);
                else
                    ImGui::TextUnformatted("-");
                ImGui::TableNextColumn();
                if (row.kind == GSDebugEventKind::Draw)
                    ImGui::Text("%.0f..%.0f", row.zMin, row.zMax);
                else
                    ImGui::TextUnformatted("-");
                ImGui::TableNextColumn();
                if (row.kind == GSDebugEventKind::Draw)
                    ImGui::Text("%u..%u", row.aMin, row.aMax);
                else
                    ImGui::TextUnformatted("-");
                ImGui::TableNextColumn();
                if (row.kind == GSDebugEventKind::GifTag)
                {
                    ImGui::Text("%s nloop=%u nreg=%u size=%u", gifFormatName(row.gifFlg), row.gifNloop, row.gifNreg, row.gifSizeBytes);
                }
                else if (row.kind == GSDebugEventKind::Register)
                {
                    ImGui::Text("%s(0x%02X)=0x%016llX", gsRegName(row.reg), row.reg, static_cast<unsigned long long>(row.regValue));
                }
                else if (row.kind == GSDebugEventKind::Transfer)
                {
                    ImGui::Text("TRXDIR=%u %ux%u pix=%u sbp=%u dbp=%u", row.trxdir, row.trxreg.rrw, row.trxreg.rrh, row.transferPixels, row.bitbltbuf.sbp, row.bitbltbuf.dbp);
                }
                else
                {
                    ImGui::TextUnformatted("-");
                }
                ImGui::TableNextColumn();
                if (row.kind == GSDebugEventKind::Present)
                {
                    ImGui::Text("%ux%u display=%u source=%u pref=%u", row.width, row.height, row.displayFbp, row.sourceFbp, row.usedPreferred ? 1u : 0u);
                }
                else
                {
                    ImGui::TextUnformatted("-");
                }
            }
            ImGui::EndTable();
        }
    }

    void drawFileCdTab(PS2Runtime &runtime)
    {
        (void)runtime;

        const PS2Runtime::IoPaths &ioPaths = PS2Runtime::getIoPaths();
        ImGui::SeparatorText("Runtime IO paths");
        textPath("ELF", ioPaths.elfPath);
        textPath("ELF dir", ioPaths.elfDirectory);
        textPath("Host root", ioPaths.hostRoot);
        textPath("CD root", ioPaths.cdRoot);
        textPath("CD image", ioPaths.cdImage);
        textPath("MC root", ioPaths.mcRoot);

        bool pathsInitialized = false;
        std::filesystem::path hostBase;
        std::filesystem::path cdromBase;
        std::filesystem::path hostCwd;
        std::filesystem::path cdromCwd;
        std::string cwdDevice;
        {
            std::lock_guard<std::mutex> lock(g_ps2_path_mutex);
            pathsInitialized = g_ps2_paths_initialized;
            hostBase = g_host_base;
            cdromBase = g_cdrom_base;
            hostCwd = g_host_cwd;
            cdromCwd = g_cdrom_cwd;
            cwdDevice = g_ps2_cwd_device;
        }

        ImGui::SeparatorText("PS2 path resolver");
        ImGui::Text("initialized=%u cwdDevice=%s", pathsInitialized ? 1u : 0u, cwdDevice.c_str());
        textPath("host base", hostBase);
        textPath("cdrom base", cdromBase);
        textPath("host cwd", hostCwd);
        textPath("cdrom cwd", cdromCwd);

        struct FdRow
        {
            int fd = 0;
            std::string device;
            std::string path;
        };

        std::vector<FdRow> fds;
        for (const PS2VfsDescriptorInfo &descriptor : runtime.vfs().descriptors())
        {
            fds.push_back({descriptor.descriptor, descriptor.device, descriptor.path});
        }
        std::sort(fds.begin(), fds.end(), [](const FdRow &a, const FdRow &b)
                  { return a.fd < b.fd; });

        ImGui::SeparatorText("FileIO descriptors");
        ImGui::Text("Open VFS descriptors: %zu", fds.size());
        if (ImGui::BeginTable("fileio_fds", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable, ImVec2(0, 90)))
        {
            ImGui::TableSetupColumn("FD");
            ImGui::TableSetupColumn("Device");
            ImGui::TableSetupColumn("Path");
            ImGui::TableHeadersRow();
            for (const FdRow &row : fds)
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%d", row.fd);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(row.device.c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(row.path.c_str());
            }
            ImGui::EndTable();
        }

        const ps2_stubs::CdDebugSnapshot cd = ps2_stubs::getCdDebugSnapshot();
        ImGui::SeparatorText("CDVD / sceCd state");
        ImGui::Text("initialized=%u lastError=%d mode=0x%08X streamingLbn=0x%08X endLbn=0x%08X nextPseudoLbn=0x%08X",
                    cd.initialized ? 1u : 0u,
                    cd.lastError,
                    cd.mode,
                    cd.streamingLbn,
                    cd.streamingEndLbn,
                    cd.nextPseudoLbn);
        ImGui::Text("imageValid=%u imageSize=%llu leafIndexBuilt=%u leafIndex=%zu looseIndex=%zu registeredFiles=%zu",
                    cd.imageSizeValid ? 1u : 0u,
                    static_cast<unsigned long long>(cd.imageSizeBytes),
                    cd.leafIndexBuilt ? 1u : 0u,
                    cd.leafIndexCount,
                    cd.loosePathIndexCount,
                    cd.files.size());
        textPath("CD resolved root", cd.cdRoot);
        textPath("CD image path", cd.cdImage);
        textPath("CD image size path", cd.imageSizePath);
        textPath("CD leaf index root", cd.leafIndexRoot);

        if (ImGui::BeginTable("cd_files", 6, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY, ImVec2(0, 180)))
        {
            ImGui::TableSetupColumn("Key");
            ImGui::TableSetupColumn("Base LBN");
            ImGui::TableSetupColumn("End LBN");
            ImGui::TableSetupColumn("Sectors");
            ImGui::TableSetupColumn("Bytes");
            ImGui::TableSetupColumn("Host path");
            ImGui::TableHeadersRow();
            for (const ps2_stubs::CdDebugFileEntry &row : cd.files)
            {
                const uint32_t endLbn = row.baseLbn + row.sectors;
                const std::string hostPath = pathToString(row.hostPath);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(row.key.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.baseLbn);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", endLbn);
                ImGui::TableNextColumn();
                ImGui::Text("%u", row.sectors);
                ImGui::TableNextColumn();
                ImGui::Text("%u", row.sizeBytes);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(hostPath.c_str());
            }
            ImGui::EndTable();
        }

        const ps2_stubs::MemoryCardDebugSnapshot mc = ps2_stubs::getMemoryCardDebugSnapshot();
        ImGui::SeparatorText("Memory card state");
        ImGui::Text("lastCmd=0x%X lastResult=%d nextFd=%d cvCursor=%d openFiles=%zu",
                    mc.lastCmd,
                    mc.lastResult,
                    mc.nextFd,
                    mc.cvFileCursor,
                    mc.openFiles.size());

        if (ImGui::BeginTable("mc_ports", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable))
        {
            ImGui::TableSetupColumn("Port");
            ImGui::TableSetupColumn("Formatted");
            ImGui::TableSetupColumn("Current dir");
            ImGui::TableSetupColumn("Host root");
            ImGui::TableHeadersRow();
            for (const ps2_stubs::MemoryCardDebugPort &port : mc.ports)
            {
                const std::string root = pathToString(port.rootPath);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%d", port.port);
                ImGui::TableNextColumn();
                ImGui::Text("%u", port.formatted ? 1u : 0u);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(port.currentDir.c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(root.c_str());
            }
            ImGui::EndTable();
        }

        if (ImGui::BeginTable("mc_open_files", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY, ImVec2(0, 120)))
        {
            ImGui::TableSetupColumn("FD");
            ImGui::TableSetupColumn("Port");
            ImGui::TableSetupColumn("Host path");
            ImGui::TableHeadersRow();
            for (const ps2_stubs::MemoryCardDebugOpenFile &row : mc.openFiles)
            {
                const std::string path = pathToString(row.hostPath);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%d", row.fd);
                ImGui::TableNextColumn();
                ImGui::Text("%d", row.port);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(path.c_str());
            }
            ImGui::EndTable();
        }
    }

    void drawIoTab(PS2Runtime &runtime)
    {
        PS2Memory &mem = runtime.memory();
        ImGui::SeparatorText("DMA/VIF/GIF IO registers");
        struct RegRow
        {
            const char *name;
            uint32_t addr;
        };
        static constexpr RegRow rows[] = {
            {"D_STAT", 0x1000e010u},
            {"VIF0_STAT", 0x10003800u},
            {"VIF0_FBRST", 0x10003810u},
            {"VIF0_ERR", 0x10003830u},
            {"VIF1_STAT", 0x10003c00u},
            {"VIF1_FBRST", 0x10003c10u},
            {"VIF1_ERR", 0x10003c30u},
            {"VIF0_CHCR", 0x10008000u},
            {"VIF0_MADR", 0x10008010u},
            {"VIF0_QWC", 0x10008020u},
            {"VIF0_TADR", 0x10008030u},
            {"VIF1_CHCR", 0x10009000u},
            {"VIF1_MADR", 0x10009010u},
            {"VIF1_QWC", 0x10009020u},
            {"VIF1_TADR", 0x10009030u},
            {"GIF_CHCR", 0x1000a000u},
            {"GIF_MADR", 0x1000a010u},
            {"GIF_QWC", 0x1000a020u},
            {"GIF_TADR", 0x1000a030u},
            {"IPU_FROM_CHCR", 0x1000b000u},
            {"IPU_TO_CHCR", 0x1000b400u},
        };

        if (ImGui::BeginTable("ioregs", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable))
        {
            ImGui::TableSetupColumn("Name");
            ImGui::TableSetupColumn("Addr");
            ImGui::TableSetupColumn("Value");
            ImGui::TableHeadersRow();
            for (const auto &row : rows)
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(row.name);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", row.addr);
                ImGui::TableNextColumn();
                ImGui::Text("0x%08X", mem.readIORegister(row.addr));
            }
            ImGui::EndTable();
        }
    }

    bool writeRuntimeLogDump(const std::filesystem::path &path,
                             const std::vector<ps2_log::RuntimeLogEntry> &entries,
                             ImGuiTextFilter *filter,
                             std::string &error)
    {
        try
        {
            std::ofstream out(path, std::ios::out | std::ios::trunc);
            if (!out.is_open())
            {
                error = "failed to open dump path";
                return false;
            }

            out << "PS2 runtime log dump\n";
            out << "entries=" << entries.size() << "\n";
            out << "filter=" << (filter && filter->IsActive() ? filter->InputBuf : "<none>") << "\n";
            out << "ps2_log_txt=" << ps2_log::log_path() << "\n";
            out << "\n";
            out << "seq\ttext\n";

            for (const ps2_log::RuntimeLogEntry &entry : entries)
            {
                if (filter && filter->IsActive() && !filter->PassFilter(entry.text.c_str()))
                {
                    continue;
                }
                out << entry.seq << '\t' << entry.text;
                if (entry.text.empty() || entry.text.back() != '\n')
                {
                    out << '\n';
                }
            }
            return true;
        }
        catch (const std::exception &e)
        {
            error = e.what();
            return false;
        }
    }

    void drawLogsTab()
    {
        static ImGuiTextFilter s_logFilter;
        static bool s_autoScroll = true;
        static bool s_wrapText = false;
        static bool s_latestFirst = false;
        static std::string s_lastLogDumpPath;
        static std::string s_lastLogDumpError;

        bool paused = ps2_log::is_runtime_log_paused();
        std::vector<ps2_log::RuntimeLogEntry> entries = ps2_log::snapshot_runtime_log_entries();

        ImGui::SeparatorText("Runtime log ring buffer");
        ImGui::Text("Entries: %zu / %zu%s", entries.size(), ps2_log::kMaxRuntimeLogEntries, paused ? " (paused)" : "");
        ImGui::TextDisabled("Captures RUNTIME_LOG(...) calls. Direct std::cerr/std::cout writes are still console-only unless routed through RUNTIME_LOG.");
        ImGui::TextDisabled("Aggressive call trace file: %s", ps2_log::log_path().c_str());

        if (ImGui::Button("Clear logs"))
        {
            ps2_log::clear_runtime_log_entries();
            entries.clear();
        }
        ImGui::SameLine();
        if (ImGui::Checkbox("Pause capture", &paused))
        {
            ps2_log::set_runtime_log_paused(paused);
        }
        ImGui::SameLine();
        ImGui::Checkbox("Auto-scroll", &s_autoScroll);
        ImGui::SameLine();
        ImGui::Checkbox("Wrap", &s_wrapText);
        ImGui::SameLine();
        ImGui::Checkbox("Latest first", &s_latestFirst);

        s_logFilter.Draw("Filter", 260.0f);
        ImGui::SameLine();
        if (ImGui::Button("Copy visible"))
        {
            std::ostringstream out;
            auto appendEntry = [&](const ps2_log::RuntimeLogEntry &entry)
            {
                if (s_logFilter.IsActive() && !s_logFilter.PassFilter(entry.text.c_str()))
                {
                    return;
                }
                out << entry.seq << '\t' << entry.text;
                if (entry.text.empty() || entry.text.back() != '\n')
                {
                    out << '\n';
                }
            };

            if (s_latestFirst)
            {
                for (auto it = entries.rbegin(); it != entries.rend(); ++it)
                {
                    appendEntry(*it);
                }
            }
            else
            {
                for (const ps2_log::RuntimeLogEntry &entry : entries)
                {
                    appendEntry(entry);
                }
            }
            const std::string text = out.str();
            ImGui::SetClipboardText(text.c_str());
        }
        ImGui::SameLine();
        if (ImGui::Button("Dump logs TXT"))
        {
            s_lastLogDumpError.clear();
            const std::filesystem::path dumpPath = makeDebugDumpPath("runtime_log", 0u);
            if (writeRuntimeLogDump(dumpPath, entries, &s_logFilter, s_lastLogDumpError))
            {
                s_lastLogDumpPath = dumpPath.string();
                ImGui::SetClipboardText(s_lastLogDumpPath.c_str());
            }
            else
            {
                s_lastLogDumpPath.clear();
            }
        }

        if (!s_lastLogDumpPath.empty())
        {
            ImGui::TextDisabled("Last dump: %s", s_lastLogDumpPath.c_str());
        }
        if (!s_lastLogDumpError.empty())
        {
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "Dump failed: %s", s_lastLogDumpError.c_str());
        }

        ImGui::Separator();
        const ImGuiTableFlags tableFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX;
        if (ImGui::BeginTable("runtime_logs", 2, tableFlags, ImVec2(0, 430)))
        {
            ImGui::TableSetupColumn("Seq", ImGuiTableColumnFlags_WidthFixed, 80.0f);
            ImGui::TableSetupColumn("Text", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableHeadersRow();

            auto drawEntry = [&](const ps2_log::RuntimeLogEntry &entry)
            {
                if (s_logFilter.IsActive() && !s_logFilter.PassFilter(entry.text.c_str()))
                {
                    return;
                }

                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%llu", static_cast<unsigned long long>(entry.seq));
                ImGui::TableNextColumn();
                if (s_wrapText)
                {
                    ImGui::TextWrapped("%s", entry.text.c_str());
                }
                else
                {
                    ImGui::TextUnformatted(entry.text.c_str());
                }
            };

            if (s_latestFirst)
            {
                for (auto it = entries.rbegin(); it != entries.rend(); ++it)
                {
                    drawEntry(*it);
                }
            }
            else
            {
                for (const ps2_log::RuntimeLogEntry &entry : entries)
                {
                    drawEntry(entry);
                }
            }

            if (s_autoScroll && !s_latestFirst && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4.0f)
            {
                ImGui::SetScrollHereY(1.0f);
            }
            ImGui::EndTable();
        }
    }

    // FEAT-ENH3: live editing of the per-level / per-zone enhanced profile
    static void drawEnhanceProfileControls()
    {
        const std::string stage = ps2xEnhanceStageName();
        const std::string files = ps2xEnhanceFilesInUse();
        ImGui::Text("Stage: %s", stage.empty() ? "(none)" : stage.c_str());
        ImGui::TextWrapped("Files: %s", files.empty() ? "(none)" : files.c_str());
        if (ps2xEnhanceUnsaved())
        {
            ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "unsaved changes");
        }
        ImGui::BeginDisabled(stage.empty());
        if (ImGui::Button("Save for zone"))
        {
            ps2xEnhanceSave(false);
        }
        ImGui::SameLine();
        if (ImGui::Button("Save for level"))
        {
            ps2xEnhanceSave(true);
        }
        ImGui::EndDisabled();
        ImGui::TextWrapped("Effects run in levels only; menus and the title are left as they are."); // FEAT-ENH4

        { // FEAT-T113: explicit editor tool row
            const int curTool = ::ps2xToolGet();
            ImGui::TextUnformatted("Tool:");
            struct ToolBtn { int id; const char *label; };
            static constexpr ToolBtn kToolBtns[] = {
                {0, "None (stop tool)"},
                {1, "Lamps"},
                {2, "Fog brush"},
                {3, "Grass brush"},
                {4, "Beam draft"},
                {5, "Emitter pick"},
            };
            for (int ti = 0; ti < 6; ++ti)
            {
                ImGui::SameLine();
                const bool active = (curTool == kToolBtns[ti].id);
                if (active)
                {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.54f, 0.88f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.32f, 0.62f, 0.96f, 1.0f));
                }
                if (ImGui::SmallButton(kToolBtns[ti].label))
                {
                    if (kToolBtns[ti].id == 4)
                    {
                        if (curTool != 4)
                        {
                            const Ps2FreeCamInfo fcTool = ps2xFreeCamGetInfo();
                            const RdLampSnapshot snapTool = ps2xLampsSnapshot();
                            if (fcTool.active && !snapTool.beamDraft.active)
                                ps2xBeamDraftStartFromCamera(fcTool.pos, fcTool.fwd);
                            else
                                ::ps2xToolSet(4);
                        }
                    }
                    else
                    {
                        ::ps2xToolSet(kToolBtns[ti].id);
                    }
                }
                if (active)
                    ImGui::PopStyleColor(2);
            }
            static const char *const kToolHints[] = {
                "Click: does nothing (neutral).",
                "Click (free cam): place lamp or drag existing lamp.",
                "Click (free cam): paint fog puffs (Ctrl+click erases).",
                "Click (free cam): paint/sculpt grass (Ctrl+click erases).",
                "Click/drag (free cam): place or move beam handle.",
                "Click in game view: identify emitter draw.",
            };
            ImGui::TextDisabled("%s", kToolHints[std::clamp(::ps2xToolGet(), 0, 5)]);
        }

        RdEnhanceSettings s = ps2xEnhanceSettings(); // taken after Save, which reloads
        bool changed = false;
        const auto slider = [&changed](const char *label, float &value, float lo, float hi)
        {
            changed |= ImGui::SliderFloat(label, &value, lo, hi);
        };
        const auto color = [&changed](const char *label, float *rgb)
        {
            changed |= ImGui::ColorEdit3(label, rgb, ImGuiColorEditFlags_Float);
        };
        const auto group = [](const char *name) -> bool
        {
            ImGui::PushID(name);
            return ImGui::CollapsingHeader(name);
        };

        if (group("Colour grading"))
        {
            changed |= ImGui::Checkbox("On", &s.grade.on);
            slider("Strength", s.grade.strength, 0.0f, 1.0f);
            slider("Exposure", s.grade.exposure, 0.0f, 4.0f);
            slider("Contrast", s.grade.contrast, 0.0f, 2.0f);
            slider("Saturation", s.grade.saturation, 0.0f, 2.0f);
            color("Tint", s.grade.tint);
            slider("Shoulder", s.grade.shoulder, 0.0f, 1.0f); // FEAT-ATMO
        }
        ImGui::PopID();

        if (group("Bloom"))
        {
            changed |= ImGui::Checkbox("On", &s.bloom.on);
            slider("Strength", s.bloom.strength, 0.0f, 1.0f);
            slider("Threshold", s.bloom.threshold, 0.0f, 4.0f);
            slider("Radius", s.bloom.radius, 0.0f, 8.0f);
            slider("Knee", s.bloom.knee, 0.0f, 0.5f); // FEAT-ATMO
        }
        ImGui::PopID();

        if (group("Glow")) // FEAT-T3
        {
            changed |= ImGui::Checkbox("On##glowOn", &s.glow.on);
            slider("Threshold##glowThresh", s.glow.threshold, 0.0f, 4.0f);
            slider("Knee##glowKnee", s.glow.knee, 0.0f, 1.0f);
            slider("Strength##glowStrength", s.glow.strength, 0.0f, 2.0f);
            color("Tint##glowTint", s.glow.tint);
            slider("Softness##glowSoft", s.glow.softness, 0.1f, 4.0f);
        }
        ImGui::PopID();

        if (group("Rim light")) // FEAT-T3
        {
            changed |= ImGui::Checkbox("On##rimOn", &s.rim.on);
            slider("Strength##rimStrength", s.rim.strength, 0.0f, 2.0f);
            slider("Width##rimWidth", s.rim.width, 0.5f, 6.0f);
            color("Color##rimColor", s.rim.color);
            changed |= ImGui::Checkbox("Use sky color##rimSky", &s.rim.sky);
        }
        ImGui::PopID();

        if (group("Fog"))
        {
            changed |= ImGui::Checkbox("On", &s.fog.on);
            slider("Strength", s.fog.strength, 0.0f, 1.0f);
            color("Color", s.fog.color);
            slider("Start", s.fog.start, 0.0f, 20000.0f);
            slider("End", s.fog.end, 0.0f, 20000.0f);
            slider("Height", s.fog.height, -20000.0f, 20000.0f);
            slider("Falloff", s.fog.falloff, 0.0f, 10.0f);
            slider("Sky", s.fog.sky, 0.0f, 1.0f);
            color("Sun color", s.fog.sunColor); // FEAT-ATMO
            slider("Sun amount", s.fog.sunAmount, 0.0f, 1.0f); // FEAT-ATMO
            slider("Sun power", s.fog.sunPower, 1.0f, 32.0f); // FEAT-ATMO
        }
        ImGui::PopID();

        if (group("Corner darkening"))
        {
            changed |= ImGui::Checkbox("On", &s.ao.on);
            slider("Strength", s.ao.strength, 0.0f, 1.0f);
            slider("Radius", s.ao.radius, 0.0f, 200.0f);
            slider("Bias", s.ao.bias, 0.0f, 1.0f);
        }
        ImGui::PopID();

        if (group("Depth of field")) // FEAT-DOF1
        {
            changed |= ImGui::Checkbox("Depth of field on##dofOn", &s.dof.on);
            changed |= ImGui::Combo("Focus on##dofMode", &s.dof.mode, "Character\0Where you look\0Fixed distance\0");
            slider("Strength##dofStrength", s.dof.strength, 0.0f, 1.0f);
            slider("Range##dofRange", s.dof.range, 0.0f, 3000.0f);
            slider("Blur (%)##dofBlur", s.dof.blur, 0.0f, 5.0f);
            slider("Highlights##dofHighlights", s.dof.highlights, 0.0f, 1.0f);
            if (s.dof.mode == 2)
                slider("Focus##dofFocus", s.dof.focus, 0.0f, 20000.0f);
        }
        ImGui::PopID();

        if (group("Light shafts"))
        {
            changed |= ImGui::Checkbox("On", &s.shafts.on);
            slider("Strength", s.shafts.strength, 0.0f, 1.0f);
            slider("Length", s.shafts.length, 0.0f, 4.0f);
            slider("Decay", s.shafts.decay, 0.0f, 1.0f);
            slider("Near cut", s.shafts.nearCut, 0.0f, 3000.0f); // FIX-SHAFT2
        }
        ImGui::PopID();

        if (group("Light rays")) // FEAT-ATMO
        {
            changed |= ImGui::Checkbox("On", &s.rays.on);
            slider("Strength", s.rays.strength, 0.0f, 2.0f);
            slider("Distance", s.rays.distance, 500.0f, 12000.0f);
            color("Color", s.rays.color);
            slider("Focus", s.rays.focus, 1.0f, 32.0f); // FIX-ATMO2
            slider("Sky", s.rays.sky, 0.0f, 1.0f);      // FIX-ATMO2
            slider("Side", s.rays.side, 0.0f, 1.0f);         // FIX-SHAFT2
            slider("Contrast", s.rays.contrast, 1.0f, 6.0f); // FIX-SHAFT2
        }
        ImGui::PopID();

        if (group("Sun shadows")) // FEAT-ENH4
        {
            changed |= ImGui::Checkbox("On", &s.shadows.on);
            slider("Strength", s.shadows.strength, 0.0f, 1.0f);
            slider("Length", s.shadows.length, 0.0f, 2000.0f);
            slider("Softness", s.shadows.softness, 0.0f, 1.0f);
            bool keepGameShadows = ps2xSceneryKeepGameShadows(); // FEAT-SCN5
            if (ImGui::Checkbox("Keep game's drawn shadows", &keepGameShadows)) // FEAT-SCN5
                ps2xScenerySetKeepGameShadows(keepGameShadows); // FEAT-SCN5
            bool charShadows = ps2xSceneryCharShadows(); // FEAT-SCN10
            if (ImGui::Checkbox("Character shadows", &charShadows)) // FEAT-SCN10
                ps2xScenerySetCharShadows(charShadows); // FEAT-SCN10
            float shadowBias = ps2xSceneryShadowBias(); // FIX-SCN11
            if (ImGui::SliderFloat("Shadow bias", &shadowBias, 0.25f, 6.0f, "%.2f")) // FIX-SCN11
                ps2xScenerySetShadowBias(shadowBias); // FIX-SCN11
            bool shadowHistory = ps2xSceneryShadowHistory(); // FIX-SCN22
            if (ImGui::Checkbox("Steady shadows", &shadowHistory)) // FIX-SCN22
                ps2xScenerySetShadowHistory(shadowHistory); // FIX-SCN22
        }
        ImGui::PopID();

        // The sun has no on/strength fields in RdEnhanceSettings
        if (group("Sun"))
        {
            const Ps2FreeCamInfo fc = ps2xFreeCamGetInfo(); // FEAT-OURSUN
            constexpr float kRadToDeg = 180.0f / 3.14159265358979323846f;
            constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
            const float dLen = std::sqrt(s.sunDir[0] * s.sunDir[0] + s.sunDir[1] * s.sunDir[1] + s.sunDir[2] * s.sunDir[2]);
            const float ny = (dLen > 1e-6f) ? std::clamp(s.sunDir[1] / dLen, -1.0f, 1.0f) : 1.0f;
            float sunHeightDeg = std::asin(ny) * kRadToDeg;
            float sunCompassDeg = (dLen > 1e-6f) ? (std::atan2(s.sunDir[0], s.sunDir[2]) * kRadToDeg) : 0.0f;
            if (sunCompassDeg < 0.0f) sunCompassDeg += 360.0f;
            ImGui::Text("Our sun: height %.0f deg, compass %.0f deg", sunHeightDeg, sunCompassDeg);
            bool angleChanged = false;
            angleChanged |= ImGui::SliderFloat("Height", &sunHeightDeg, -10.0f, 90.0f, "%.0f deg");
            angleChanged |= ImGui::SliderFloat("Compass", &sunCompassDeg, 0.0f, 360.0f, "%.0f deg");
            if (angleChanged)
            {
                const float el = sunHeightDeg * kDegToRad;
                const float az = sunCompassDeg * kDegToRad;
                const float ce = std::cos(el);
                s.sunDir[0] = ce * std::sin(az);
                s.sunDir[1] = std::sin(el);
                s.sunDir[2] = ce * std::cos(az);
                changed = true;
            }
            changed |= ImGui::SliderFloat3("Direction", s.sunDir, -1.0f, 1.0f);
            bool showOur = fc.active && ps2xShowOurSun();
            ImGui::BeginDisabled(!fc.active);
            if (ImGui::Checkbox("Show our sun (O)", &showOur))
                ps2xSetShowOurSun(showOur);
            if (ImGui::Button("Set sun from camera view"))
            {
                const float fl = std::sqrt(fc.fwd[0] * fc.fwd[0] + fc.fwd[1] * fc.fwd[1] + fc.fwd[2] * fc.fwd[2]);
                if (fl > 1e-6f)
                {
                    s.sunDir[0] = fc.fwd[0] / fl;
                    s.sunDir[1] = fc.fwd[1] / fl;
                    s.sunDir[2] = fc.fwd[2] / fl;
                    changed = true;
                }
            }
            ImGui::EndDisabled();
            color("Color", s.sunColor);
            color("Ambient", s.ambient);
            float gameSunDir[3]{}; // FEAT-LIGHT1
            if (ps2xRdSunLastDir(gameSunDir))
            {
                const float gl = std::sqrt(gameSunDir[0] * gameSunDir[0] + gameSunDir[1] * gameSunDir[1] + gameSunDir[2] * gameSunDir[2]);
                const float gny = (gl > 1e-6f) ? std::clamp(gameSunDir[1] / gl, -1.0f, 1.0f) : 0.0f;
                const float gHeightDeg = std::asin(gny) * kRadToDeg;
                ImGui::Text("Game sun: %.3f, %.3f, %.3f (height %.0f deg)", gameSunDir[0], gameSunDir[1], gameSunDir[2], gHeightDeg);
                if (gameSunDir[1] <= 0.05f)
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), "The level's sun is below the horizon, not used.");
                }
                ImGui::BeginDisabled(gameSunDir[1] <= 0.05f);
                if (ImGui::Button("Point shadows at the game's sun") && gameSunDir[1] > 0.05f)
                {
                    s.sunDir[0] = gameSunDir[0];
                    s.sunDir[1] = gameSunDir[1];
                    s.sunDir[2] = gameSunDir[2];
                    changed = true;
                }
                ImGui::EndDisabled();
            }
            else
            {
                ImGui::TextUnformatted("Game sun: not seen yet");
            }
            ImGui::Separator(); // FEAT-OURSUN: visible sky sun / moon
            changed |= ImGui::Checkbox("Visible sun / moon", &s.skySun.on);
            slider("Sky sun size (deg)", s.skySun.size, 0.2f, 10.0f);
            color("Sky sun color", s.skySun.color);
            slider("Sky sun glow", s.skySun.glow, 0.0f, 2.0f);
        }
        ImGui::PopID();

        if (group("Sunlight")) // FEAT-LIGHT1
        {
            changed |= ImGui::Checkbox("On", &s.light.on);
            slider("Strength", s.light.strength, 0.0f, 1.0f);
            changed |= ImGui::SliderFloat3("Sun", s.light.sun, 0.5f, 1.5f);
            changed |= ImGui::SliderFloat3("Shade", s.light.shade, 0.5f, 1.5f);
        }
        ImGui::PopID();

        if (group("World light")) // FEAT-NIGHT
        {
            slider("Brightness", s.world.brightness, 0.0f, 1.5f);
            color("Tint", s.world.tint);
            slider("Sky", s.world.sky, 0.0f, 1.5f);
        }
        ImGui::PopID();

        if (group("True darkness")) // FEAT-T111
        {
            changed |= ImGui::Checkbox("On##darkOn", &s.dark.on);
            slider("Strength##darkStrength", s.dark.strength, 0.0f, 0.5f);
            color("Color##darkColor", s.dark.color);
            slider("Keep bright##darkKeepBright", s.dark.keepbright, 0.0f, 2.0f);
        }
        ImGui::PopID();

        if (group("Emitter pick")) // FEAT-T112 FEAT-T115
        {
            bool emitPick = (::ps2xToolGet() == 5); // FEAT-T113
            if (ImGui::Checkbox("Pick emitter on click##emitPickOn", &emitPick))
                ::ps2xToolSet(emitPick ? 5 : 0);
            if (emitPick)
                ImGui::TextDisabled("Left-click in game view to identify draw");
            const std::string lastEmit = ::ps2xEmitPickLastText();
            if (!lastEmit.empty())
                ImGui::TextWrapped("%s", lastEmit.c_str());

            static std::string s_emitMsg;
            static int s_selEmitter = -1;
            static double s_emitSaveTime = -10.0;
            static bool s_emitSaveOk = false;

            const RdEmitClickInfo click = ::ps2xEmitPickLastClick();
            if (click.valid)
            {
                if (ImGui::Button("Make this emit##makeEmit"))
                {
                    if (!click.isAdditive)
                    {
                        s_emitMsg = "Ignored: clicked draw is not additive.";
                    }
                    else if (click.depthWrite)
                    {
                        s_emitMsg = "Ignored: clicked draw writes depth (zwrite=1).";
                    }
                    else if (click.texHash == 0ull)
                    {
                        s_emitMsg = "Ignored: clicked draw has no texture hash.";
                    }
                    else
                    {
                        RdEmitterEntry ne;
                        ne.hash = click.texHash;
                        char nb[32];
                        std::snprintf(nb, sizeof(nb), "emitter_%04llx", static_cast<unsigned long long>(click.texHash & 0xFFFFull));
                        ne.name = nb;
                        const size_t prevN = ps2xEmittersGet().size();
                        s_selEmitter = ps2xEmittersAdd(ne);
                        const size_t postN = ps2xEmittersGet().size();
                        s_emitMsg = (postN > prevN) ? "Added emitter entry." : "Already in emitter table (selected).";
                    }
                }
            }
            if (!s_emitMsg.empty())
                ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.45f, 1.0f), "%s", s_emitMsg.c_str());

            int actE = 0, candE = 0;
            ::ps2xEmitLightsStats(actE, candE);
            ImGui::Text("Emitter lights: %d active / %d candidates", actE, candE);
            ImGui::Text("remembered: %d (this area)", ps2xEmittersRememberedCount());
            ImGui::SameLine();
            if (ImGui::SmallButton("Forget remembered (this area)##emitForget"))
                ps2xEmittersForgetRemembered();

            if (ImGui::Button("Save emitters##saveEmitters"))
            {
                s_emitSaveOk = ps2xEmittersSave();
                s_emitSaveTime = ImGui::GetTime();
            }
            if (ps2xEmittersUnsaved())
            {
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "unsaved");
            }
            if (ImGui::GetTime() - s_emitSaveTime < 3.0)
            {
                ImGui::SameLine();
                ImGui::TextColored(s_emitSaveOk ? ImVec4(0.2f, 1.0f, 0.2f, 1.0f) : ImVec4(1.0f, 0.35f, 0.35f, 1.0f),
                                   s_emitSaveOk ? "saved" : "FAILED");
            }

            std::vector<RdEmitterEntry> emitters = ps2xEmittersGet();
            if (s_selEmitter >= static_cast<int>(emitters.size()))
                s_selEmitter = emitters.empty() ? -1 : static_cast<int>(emitters.size()) - 1;
            for (int i = 0; i < static_cast<int>(emitters.size()); ++i)
            {
                ImGui::PushID(i);
                bool en = emitters[static_cast<size_t>(i)].enabled;
                if (ImGui::Checkbox("##emitEn", &en))
                {
                    emitters[static_cast<size_t>(i)].enabled = en;
                    ps2xEmittersUpdate(i, emitters[static_cast<size_t>(i)]);
                }
                ImGui::SameLine();
                char elbl[128];
                std::snprintf(elbl, sizeof(elbl), "%s [%016llx]##emitSel",
                              emitters[static_cast<size_t>(i)].name.c_str(),
                              static_cast<unsigned long long>(emitters[static_cast<size_t>(i)].hash));
                if (ImGui::Selectable(elbl, i == s_selEmitter))
                    s_selEmitter = i;
                ImGui::PopID();
            }
            if (s_selEmitter >= 0 && s_selEmitter < static_cast<int>(emitters.size()))
            {
                RdEmitterEntry cur = emitters[static_cast<size_t>(s_selEmitter)];
                bool eChg = false;
                char nameBuf[64]{};
                std::snprintf(nameBuf, sizeof(nameBuf), "%s", cur.name.c_str());
                if (ImGui::InputText("Name##emitName", nameBuf, sizeof(nameBuf)))
                {
                    cur.name = nameBuf;
                    eChg = true;
                }
                eChg |= ImGui::Checkbox("Enabled##emitCurEn", &cur.enabled);
                eChg |= ImGui::Checkbox("Static (remember position)##emitCurStatic", &cur.isStatic);
                eChg |= ImGui::ColorEdit3("Color##emitCol", cur.color, ImGuiColorEditFlags_Float);
                eChg |= ImGui::SliderFloat("Intensity##emitInt", &cur.intensity, 0.0f, 8.0f);
                eChg |= ImGui::SliderFloat("Radius##emitRad", &cur.radius, 20.0f, 3000.0f, "%.1f", ImGuiSliderFlags_Logarithmic);
                eChg |= ImGui::SliderFloat("Glow##emitGlow", &cur.glow, 0.0f, 2.0f);
                eChg |= ImGui::SliderFloat("Merge dist##emitMerge", &cur.mergeDist, 0.0f, 300.0f, "%.1f");
                ImGui::TextDisabled("Template: %s", cur.tmpl.c_str());
                if (eChg)
                    ps2xEmittersUpdate(s_selEmitter, cur);
                if (ImGui::Button("Delete##emitDel"))
                {
                    ps2xEmittersDelete(s_selEmitter);
                    s_selEmitter = -1;
                }
            }
        }
        ImGui::PopID();
        if (::ps2xToolGet() == 5 && ::ps2xEmitPickGet()) // FEAT-T112 FEAT-T113
        {
            const ImGuiIO &io = ImGui::GetIO();
            if (!io.WantCaptureMouse && io.DisplaySize.x > 1.0f && io.DisplaySize.y > 1.0f &&
                ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            {
                ::ps2xEmitPickClick(io.MousePos.x / io.DisplaySize.x, io.MousePos.y / io.DisplaySize.y);
            }
        }

        if (group("Surface shading")) // FEAT-FORM
        {
            slider("Strength", s.form.strength, 0.0f, 1.0f);
            slider("Smooth normals", s.form.smooth, 0.0f, 1.0f);
            color("Sky color", s.form.skyColor);
            color("Ground color", s.form.groundColor);
            slider("Sun side", s.form.sun, 0.0f, 1.0f);
        }
        ImGui::PopID();

        if (group("Painted fog")) // FEAT-MIST
        {
            changed |= ImGui::Checkbox("On", &s.mist.on);
            slider("Wisp", s.mist.wisp, 0.0f, 1.0f);
            slider("Speed", s.mist.speed, 0.0f, 200.0f);
            slider("Angle", s.mist.angle, 0.0f, 360.0f);
            slider("Breath", s.mist.breath, 0.0f, 1.0f);
            slider("Steps", s.mist.steps, 4.0f, 16.0f);

            ImGui::Separator();
            const RdLampSnapshot mSnap = ps2xLampsSnapshot();
            RdMistBrush br = mSnap.brush;
            bool brChanged = false;
            brChanged |= ImGui::Checkbox("Brush mode (G)", &br.active);
            if (br.active) // FEAT-AREA
            {
                bool areaOn = mSnap.areaMode;
                ImGui::SameLine();
                if (ImGui::Checkbox("Area mode (P)##fogArea", &areaOn))
                    ps2xAreaSetMode(areaOn);
            }
            brChanged |= ImGui::SliderFloat("Brush radius", &br.radius, 30.0f, 1500.0f, "%.0f");
            brChanged |= ImGui::SliderFloat("Brush height", &br.height, 10.0f, 800.0f, "%.0f");
            brChanged |= ImGui::SliderFloat("Brush density", &br.density, 0.0f, 1.0f);
            brChanged |= ImGui::ColorEdit3("Brush colour", br.color, ImGuiColorEditFlags_Float);
            static const char *const kShapes[] = {"Circle", "Square", "Rectangle"}; // FEAT-SHAPE
            int fogShape = std::clamp(br.shape, 0, 2);
            if (ImGui::Combo("Shape (R)", &fogShape, kShapes, 3))
            {
                br.shape = fogShape;
                brChanged = true;
            }
            if (br.shape != kBrushCircle)
                brChanged |= ImGui::SliderFloat("Angle", &br.angle, 0.0f, 360.0f, "%.0f deg");
            if (br.shape == kBrushRectangle)
                brChanged |= ImGui::SliderFloat("Aspect", &br.aspect, 1.0f, 8.0f, "%.2f");
            ImGui::TextDisabled("Note: fog puffs are always round; shape affects erase only.");
            brChanged |= ImGui::Checkbox("No stacking (N)", &br.noStack); // FEAT-AIDS
            if (brChanged)
                ps2xMistBrushSet(br);
            if (br.active && mSnap.areaMode) // FEAT-AREA2: Stay level in fog area mode
            {
                RdGrassBrush gb = mSnap.grassBrush;
                bool lvlChanged = false;
                lvlChanged |= ImGui::Checkbox("Stay level (V)##fogAreaLevel", &gb.stayLevel);
                if (gb.stayLevel)
                {
                    lvlChanged |= ImGui::SliderFloat("Max slope##fogAreaSlope", &gb.maxSlopeDeg, 0.0f, 90.0f, "%.0f deg");
                    lvlChanged |= ImGui::SliderFloat("Height range##fogAreaHRange", &gb.heightRange, 5.0f, 300.0f, "%.0f");
                }
                if (lvlChanged)
                    ps2xGrassBrushSet(gb);
            }
            bool hlMist = mSnap.highlightMist; // FEAT-AIDS
            if (ImGui::Checkbox("Highlight fog (M)", &hlMist))
                ps2xMistSetHighlight(hlMist);
            ImGui::Text("Puffs: %zu / %u", mSnap.puffs.size(), kRdMaxPuffs);
            static bool s_confirmClear = false;
            if (!s_confirmClear)
            {
                if (ImGui::Button("Clear all"))
                    s_confirmClear = true;
            }
            else
            {
                if (ImGui::Button("Confirm clear all"))
                {
                    ps2xMistClearAll();
                    s_confirmClear = false;
                }
                ImGui::SameLine();
                if (ImGui::Button("Cancel"))
                    s_confirmClear = false;
            }
        }
        ImGui::PopID();

        if (group("Grass")) // FEAT-GRASS
        {
            changed |= ImGui::Checkbox("On", &s.grass.on);
            slider("Distance", s.grass.distance, 200.0f, 8000.0f);
            slider("Amount (all grass)##grassGlobal", s.grass.density, 0.0f, 3.0f); // FEAT-GRASS3
            if (ImGui::TreeNode("Look")) // FEAT-GRASSLOOK
            {
                slider("Shine", s.grass.shine, 0.0f, 2.0f);
                slider("Gloss", s.grass.gloss, 4.0f, 128.0f);
                slider("Translucency", s.grass.translucency, 0.0f, 2.0f);
                slider("Root blend", s.grass.rootBlend, 0.0f, 1.0f);
                slider("Tip bright", s.grass.tipBright, 0.8f, 1.6f);
                ImGui::TreePop();
            }
            if (ImGui::TreeNode("Wind")) // FEAT-GRASSLOOK FEAT-WIND2
            {
                auto setWind = [&](float str, float soft, float spd, float gst, float gsz, float lul) {
                    s.wind.strength = str;
                    s.wind.softness = soft;
                    s.wind.speed = spd;
                    s.wind.gust = gst;
                    s.wind.gustSize = gsz;
                    s.wind.lull = lul;
                    changed = true;
                };
                if (ImGui::SmallButton("Calm")) setWind(0.12f, 0.85f, 70.0f, 0.4f, 1400.0f, 0.5f);
                ImGui::SameLine();
                if (ImGui::SmallButton("Breeze")) setWind(0.35f, 0.6f, 180.0f, 0.6f, 900.0f, 0.35f);
                ImGui::SameLine();
                if (ImGui::SmallButton("Windy")) setWind(0.8f, 0.4f, 320.0f, 0.8f, 800.0f, 0.2f);
                ImGui::SameLine();
                if (ImGui::SmallButton("Storm")) setWind(1.5f, 0.2f, 600.0f, 1.0f, 650.0f, 0.1f);

                slider("Strength", s.wind.strength, 0.0f, 2.0f);
                slider("Softness", s.wind.softness, 0.0f, 1.0f);
                changed |= ImGui::SliderFloat("Speed", &s.wind.speed, 0.0f, 800.0f, "%.0f", ImGuiSliderFlags_Logarithmic); // FIX-WINDPHASE
                slider("Angle", s.wind.angle, 0.0f, 360.0f);
                slider("Gust", s.wind.gust, 0.0f, 1.0f);
                slider("Gust size", s.wind.gustSize, 200.0f, 4000.0f);
                slider("Lull", s.wind.lull, 0.0f, 0.8f);
                ImGui::TreePop();
            }
            if (ImGui::TreeNode("Character push")) // FEAT-GRASSPUSH
            {
                slider("Strength##grassPushStrength", s.grass.pushStrength, 0.0f, 2.0f);
                slider("Reach##grassPushReach", s.grass.pushReach, 0.5f, 3.0f);
                slider("Speed (Hz)##grassPushSpeed", s.grass.pushSpeed, 0.5f, 5.0f);
                slider("Wobble##grassPushWobble", s.grass.pushWobble, 0.0f, 1.0f);
                ImGui::TreePop();
            }

            ImGui::Separator();
            const RdLampSnapshot gSnap = ps2xLampsSnapshot();
            RdGrassBrush gb = gSnap.grassBrush;
            bool gbChanged = false;
            gbChanged |= ImGui::Checkbox("Brush mode (H)", &gb.active);
            if (gb.active) // FEAT-AREA
            {
                bool areaOn = gSnap.areaMode;
                ImGui::SameLine();
                if (ImGui::Checkbox("Area mode (P)##grassArea", &areaOn))
                    ps2xAreaSetMode(areaOn);
            }
            static const char *const kGrassPresets[] = {"Tuft", "Meadow", "Tall field"}; // FEAT-GRASSPRESET
            int presetIdx = std::clamp(gb.preset, 0, 2);
            if (ImGui::Combo("Preset (J)", &presetIdx, kGrassPresets, 3))
            {
                ps2xGrassSetPreset(presetIdx);
                gb = ps2xLampsSnapshot().grassBrush;
                gbChanged = false;
            }
            static const char *const kGrassTools[] = {
                "1 Plant", "2 Taller", "3 Shorter", "4 Thicker", "5 Thinner", "6 Recolour", "7 Trim"
            }; // FEAT-GRASS2 FEAT-GRASS3
            int toolIdx = std::clamp(gb.tool - 1, 0, 6);
            if (ImGui::Combo("Tool (1-7)", &toolIdx, kGrassTools, 7))
            {
                gb.tool = toolIdx + 1;
                gbChanged = true;
            }
            if (gb.tool != kGrassPlant && gb.tool != kGrassTrim)
                gbChanged |= ImGui::SliderFloat("Strength", &gb.strength, 0.05f, 1.0f, "%.2f");
            gbChanged |= ImGui::SliderFloat("Brush radius", &gb.radius, 3.0f, 1500.0f, "%.1f", ImGuiSliderFlags_Logarithmic); // FEAT-GRASS3
            static const char *const kGrassShapes[] = {"Circle", "Square", "Rectangle"}; // FEAT-SHAPE
            int grassShape = std::clamp(gb.shape, 0, 2);
            if (ImGui::Combo("Shape (R)", &grassShape, kGrassShapes, 3))
            {
                gb.shape = grassShape;
                gbChanged = true;
            }
            if (gb.shape != kBrushCircle)
                gbChanged |= ImGui::SliderFloat("Angle", &gb.angle, 0.0f, 360.0f, "%.0f deg");
            if (gb.shape == kBrushRectangle)
                gbChanged |= ImGui::SliderFloat("Aspect", &gb.aspect, 1.0f, 8.0f, "%.2f");
            gbChanged |= ImGui::SliderFloat("Centre height", &gb.height, 5.0f, 200.0f, "%.0f");
            gbChanged |= ImGui::SliderFloat("Edge height", &gb.edgeHeight, 0.0f, 200.0f, "%.0f");
            gbChanged |= ImGui::SliderFloat("Soft edge", &gb.softEdge, 0.0f, 1.0f, "%.2f");
            gbChanged |= ImGui::SliderFloat("Brush density##grassBrush", &gb.density, 10.0f, 4000.0f, "%.0f", ImGuiSliderFlags_Logarithmic); // FEAT-GRASS3 FEAT-GRASSSOFT
            gbChanged |= ImGui::ColorEdit3("Brush colour", gb.color, ImGuiColorEditFlags_Float);
            { // FEAT-COLOR
                const ImVec4 pCol = gb.hasPickedColor
                                        ? ImVec4(gb.pickedColor[0], gb.pickedColor[1], gb.pickedColor[2], 1.0f)
                                        : ImVec4(0.2f, 0.2f, 0.2f, 1.0f);
                ImGui::ColorButton("##grassPickedSwatch", pCol, ImGuiColorEditFlags_NoTooltip, ImVec2(18, 18));
                ImGui::SameLine();
                if (gb.hasPickedColor)
                    ImGui::Text("Picked: %.2f, %.2f, %.2f (Alt+LMB)", gb.pickedColor[0], gb.pickedColor[1], gb.pickedColor[2]);
                else
                    ImGui::TextDisabled("Picked: none (Alt+LMB to pick)");
                gbChanged |= ImGui::Checkbox("Match ground (C)", &gb.matchGround);
                if (gb.matchGround)
                    gbChanged |= ImGui::SliderFloat("Match strength", &gb.matchStrength, 0.0f, 1.0f, "%.2f");
                gbChanged |= ImGui::Checkbox("Skip other ground", &gb.skipOtherGround);
                if (gb.skipOtherGround)
                    gbChanged |= ImGui::SliderFloat("Skip tolerance", &gb.skipTolerance, 0.0f, 1.0f, "%.2f");
            }
            gbChanged |= ImGui::Checkbox("Place once", &gb.placeOnce);
            gbChanged |= ImGui::Checkbox("No stacking (N)", &gb.noStack); // FEAT-AIDS
            gbChanged |= ImGui::Checkbox("Stay level", &gb.stayLevel); // FEAT-GRASS3
            if (gb.stayLevel)
            {
                gbChanged |= ImGui::SliderFloat("Max slope", &gb.maxSlopeDeg, 0.0f, 90.0f, "%.0f deg"); // FEAT-GRASS3
                gbChanged |= ImGui::SliderFloat("Height range", &gb.heightRange, 5.0f, 300.0f, "%.0f"); // FEAT-GRASS3
            }
            if (gbChanged)
                ps2xGrassBrushSet(gb);
            ImGui::Text("Entries: %zu / %u", gSnap.grassStrokes.size(), kRdMaxGrassStrokes);
            { // FEAT-AREA: list grass area entries with blade count and Delete button
                int areaNum = 0;
                for (size_t i = 0; i < gSnap.grassStrokes.size(); ++i)
                {
                    if (!gSnap.grassStrokes[i].isArea)
                        continue;
                    ++areaNum;
                    const uint32_t blades = ps2xGrassGetAreaBlades(i);
                    ImGui::PushID(static_cast<int>(i));
                    ImGui::Text("Area %d (%u blades)", areaNum, blades);
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Delete"))
                        ps2xGrassDeleteEntry(static_cast<int>(i));
                    ImGui::PopID();
                }
            }
            static bool s_confirmClearGrass = false;
            if (!s_confirmClearGrass)
            {
                if (ImGui::Button("Clear all"))
                    s_confirmClearGrass = true;
            }
            else
            {
                if (ImGui::Button("Confirm clear all"))
                {
                    ps2xGrassClearAll();
                    s_confirmClearGrass = false;
                }
                ImGui::SameLine();
                if (ImGui::Button("Cancel"))
                    s_confirmClearGrass = false;
            }
        }
        ImGui::PopID();

        if (group("Volumetric fog")) // FEAT-VOLFOG
        {
            const Ps2FreeCamInfo fc = ps2xFreeCamGetInfo();
            auto applyFogPreset = [&](int p) { // FEAT-T8
                s.fogv.preset = p;
                s.fogv.on = true;
                if (p == 0) // Clear beach
                {
                    s.fogv.density = 0.00018f; s.fogv.start = 150.0f; s.fogv.base = 0.0f; s.fogv.falloff = 900.0f; s.fogv.range = 3500.0f;
                    s.fogv.color[0] = 0.74f; s.fogv.color[1] = 0.86f; s.fogv.color[2] = 0.98f;
                    s.fogv.sunColor[0] = 1.0f; s.fogv.sunColor[1] = 0.94f; s.fogv.sunColor[2] = 0.80f;
                    s.fogv.sunAmount = 0.75f; s.fogv.sunFocus = 0.55f; s.fogv.sky = 1.0f;
                    s.fogv.layer.on = false;
                    s.shafts.on = true; s.shafts.strength = 0.35f;
                }
                else if (p == 1) // Bay mist
                {
                    s.fogv.density = 0.00040f; s.fogv.start = 60.0f; s.fogv.base = 0.0f; s.fogv.falloff = 140.0f; s.fogv.range = 2500.0f;
                    s.fogv.color[0] = 0.80f; s.fogv.color[1] = 0.88f; s.fogv.color[2] = 0.94f;
                    s.fogv.sunColor[0] = 1.0f; s.fogv.sunColor[1] = 0.95f; s.fogv.sunColor[2] = 0.85f;
                    s.fogv.sunAmount = 0.50f; s.fogv.sunFocus = 0.45f; s.fogv.sky = 0.75f;
                    s.fogv.layer.on = true; s.fogv.layer.top = 35.0f; s.fogv.layer.soft = 35.0f; s.fogv.layer.density = 0.015f;
                    s.fogv.layer.billow = 20.0f; s.fogv.layer.size = 350.0f; s.fogv.layer.speed = 25.0f;
                }
                else if (p == 2) // Halloween
                {
                    s.fogv.density = 0.00220f; s.fogv.start = 40.0f; s.fogv.base = 20.0f; s.fogv.falloff = 180.0f; s.fogv.range = 1800.0f;
                    s.fogv.color[0] = 0.22f; s.fogv.color[1] = 0.32f; s.fogv.color[2] = 0.28f;
                    s.fogv.sunColor[0] = 0.42f; s.fogv.sunColor[1] = 0.28f; s.fogv.sunColor[2] = 0.55f;
                    s.fogv.sunAmount = 0.35f; s.fogv.sunFocus = 0.40f; s.fogv.sky = 0.35f;
                    s.fogv.layer.on = true; s.fogv.layer.top = 80.0f; s.fogv.layer.soft = 45.0f; s.fogv.layer.density = 0.035f;
                    s.fogv.layer.billow = 35.0f; s.fogv.layer.size = 280.0f; s.fogv.layer.speed = 35.0f;
                }
                else // 3: Mountain cloud sea
                {
                    s.fogv.density = 0.00015f; s.fogv.start = 80.0f; s.fogv.base = -200.0f; s.fogv.falloff = 400.0f; s.fogv.range = 4500.0f;
                    s.fogv.color[0] = 0.90f; s.fogv.color[1] = 0.94f; s.fogv.color[2] = 0.98f;
                    s.fogv.sunColor[0] = 1.0f; s.fogv.sunColor[1] = 0.96f; s.fogv.sunColor[2] = 0.88f;
                    s.fogv.sunAmount = 0.70f; s.fogv.sunFocus = 0.50f; s.fogv.sky = 0.85f;
                    s.fogv.layer.on = true; s.fogv.layer.top = 120.0f; s.fogv.layer.soft = 18.0f; s.fogv.layer.density = 0.090f;
                    s.fogv.layer.billow = 12.0f; s.fogv.layer.size = 550.0f; s.fogv.layer.speed = 30.0f;
                }
                changed = true;
            };
            const char *fogPresets[] = {"Clear beach", "Bay mist", "Halloween", "Mountain cloud sea"};
            if (ImGui::Combo("Preset##fogPreset", &s.fogv.preset, fogPresets, 4))
                applyFogPreset(s.fogv.preset);
            for (int pi = 0; pi < 4; ++pi)
            {
                if (pi > 0) ImGui::SameLine();
                if (ImGui::SmallButton(fogPresets[pi]))
                    applyFogPreset(pi);
            }
            const char *fogResNames[] = {"Half", "Third", "Quarter", "Full"};
            changed |= ImGui::Combo("Resolution##fogRes", &s.fogv.res, fogResNames, 4);
            changed |= ImGui::SliderInt("Steps##fogSteps", &s.fogv.steps, 8, 64);
            changed |= ImGui::Checkbox("On##fogvOn", &s.fogv.on);
            changed |= ImGui::SliderFloat("Density##fogvDensity", &s.fogv.density, 0.0f, 0.05f, "%.5f", ImGuiSliderFlags_Logarithmic);
            slider("Start##fogvStart", s.fogv.start, 0.0f, 1000.0f);
            slider("Base##fogvBase", s.fogv.base, -2000.0f, 2000.0f);
            if (fc.active)
            {
                if (ImGui::Button("Haze base = camera height##fogvBaseCam"))
                {
                    s.fogv.base = fc.pos[1];
                    changed = true;
                }
            }
            slider("Falloff##fogvFalloff", s.fogv.falloff, 20.0f, 4000.0f);
            slider("Range##fogvRange", s.fogv.range, 300.0f, 10000.0f);
            changed |= ImGui::ColorEdit3("Color##fogvColor", s.fogv.color);
            changed |= ImGui::ColorEdit3("Sun color##fogvSunColor", s.fogv.sunColor);
            slider("Sun amount##fogvSunAmount", s.fogv.sunAmount, 0.0f, 2.0f);
            slider("Sun focus##fogvSunFocus", s.fogv.sunFocus, 0.0f, 0.9f);
            slider("Sky amount##fogvSky", s.fogv.sky, 0.0f, 1.0f); // FEAT-VOLFOG2
            slider("Lamp glow##fogvLamp", s.fogv.lampAmount, 0.0f, 3.0f); // FEAT-VOLFOG3
            if (ImGui::TreeNode("Cloud layer##fogvLayer"))
            {
                changed |= ImGui::Checkbox("On##fogvLayerOn", &s.fogv.layer.on);
                slider("Layer top##fogvLayerTop", s.fogv.layer.top, -2000.0f, 2000.0f);
                if (fc.active)
                {
                    if (ImGui::Button("Layer top = camera height##fogvTopCam"))
                    {
                        s.fogv.layer.top = fc.pos[1];
                        changed = true;
                    }
                }
                slider("Layer soft##fogvLayerSoft", s.fogv.layer.soft, 1.0f, 400.0f);
                changed |= ImGui::SliderFloat("Layer density##fogvLayerDensity", &s.fogv.layer.density, 0.0f, 1.0f, "%.4f", ImGuiSliderFlags_Logarithmic);
                slider("Billow##fogvLayerBillow", s.fogv.layer.billow, 0.0f, 300.0f);
                slider("Size##fogvLayerSize", s.fogv.layer.size, 30.0f, 2000.0f);
                slider("Speed##fogvLayerSpeed", s.fogv.layer.speed, 0.0f, 400.0f);
                ImGui::TreePop();
            }
        }
        ImGui::PopID();

        if (group("Beam look")) // FEAT-BEAMRAYS
        {
            slider("Ray amount##beamLookRays", s.beams.rays, 0.0f, 1.0f);
            slider("Ray count##beamLookCount", s.beams.count, 3.0f, 30.0f);
            slider("Softness##beamLookSoft", s.beams.softness, 0.0f, 1.0f);
            slider("Shimmer##beamLookShim", s.beams.shimmer, 0.0f, 2.0f);
        }
        ImGui::PopID();

        if (group("Bounce light")) // FEAT-BOUNCE FEAT-BOUNCE2
        {
            changed |= ImGui::Checkbox("Bounce light on##bounceOn", &s.bounce.on);
            slider("Strength##bounceStrength", s.bounce.strength, 0.0f, 4.0f);
            slider("Saturation##bounceSat", s.bounce.sat, 0.0f, 2.0f);
            slider("Sky fill##bounceSky", s.bounce.sky, 0.0f, 1.0f);
        }
        ImGui::PopID();

        if (group("Surface relief")) // FEAT-RELIEF FEAT-RELIEF2 FEAT-RELIEF2b FEAT-RELIEF2d
        {
            changed |= ImGui::Checkbox("Relief on##reliefOn", &s.relief.on);
            slider("Depth##reliefDepth", s.relief.depth, 0.0f, 12.0f);
            slider("Distance##reliefDist", s.relief.distance, 200.0f, 6000.0f);
            slider("Sun on bumps##reliefStrength", s.relief.strength, 0.0f, 2.0f);
            slider("Groove darkening##reliefCavity", s.relief.cavity, 0.0f, 1.0f);
            slider("Bump smoothness##reliefSmooth", s.relief.smooth, 0.0f, 4.0f);
            slider("Only gaps (no dents)##reliefFlat", s.relief.flat, 0.0f, 1.0f);
        }
        ImGui::PopID();

        if (group("Water")) // FEAT-WATER1 FEAT-WATER2
        {
            if (ImGui::TreeNodeEx("Cost##waterCost", ImGuiTreeNodeFlags_DefaultOpen)) // FEAT-T68
            {
                if (rdgfx_vk::active())
                {
                    float wMs[8]{};
                    float wIdle = 0.0f;
                    uint32_t wCnt[4]{};
                    if (rdgfx_vk::waterGetPerfStats(wMs, wIdle, wCnt))
                    {
                        ImGui::Text("[waterperf] total=%.2f setup=%.2f ripple=%.2f foam=%.2f seethru=%.2f surf=%.2f splash=%.2f other=%.2f idle=%.0f%%",
                                    wMs[0], wMs[1], wMs[2], wMs[3], wMs[4], wMs[5], wMs[6], wMs[7], wIdle);
                        ImGui::Text("verts=%u tris=%u res=%ux%u", wCnt[0], wCnt[1], wCnt[2], wCnt[3]);
                    }
                    else
                    {
                        ImGui::Text("[waterperf] total=n/a idle=%.0f%%", wIdle);
                        ImGui::Text("verts=%u tris=%u res=%ux%u", wCnt[0], wCnt[1], wCnt[2], wCnt[3]);
                    }
                }
                else
                {
                    ImGui::TextDisabled("Vulkan renderer inactive");
                }
                ImGui::TreePop();
            }
            changed |= ImGui::Checkbox("Water on##waterOn", &s.water.on);
            slider("Height offset##waterOffset", s.water.offset, -10.0f, 10.0f);
            color("Shallow colour##waterShallow", s.water.shallow);
            color("Deep colour##waterDeep", s.water.deep);
            slider("Clarity##waterClarity", s.water.clarity, 0.0f, 1.0f);
            slider("Waves##waterWaves", s.water.waves, 0.0f, 2.0f);
            slider("Sparkle##waterSparkle", s.water.sparkle, 0.0f, 2.0f);
            color("Sky reflection##waterSky", s.water.sky);
            slider("Wave runup##waterRunup", s.water.runup, 0.0f, 4.0f); // FEAT-WATER3
            slider("Wave rhythm##waterRhythm", s.water.rhythm, 2.0f, 12.0f); // FEAT-WATER3
            slider("Wet sand##waterWet", s.water.wet, 0.0f, 1.0f); // FEAT-WATER3
            slider("Wet sand scale##waterWetSand", s.water.wetsand, 0.0f, 2.0f); // FEAT-T58
            slider("Caustics##waterCaustics", s.water.caustics, 0.0f, 2.0f); // FEAT-WATER4
            slider("Reflections##waterReflect", s.water.reflect, 0.0f, 1.0f); // FEAT-WATER4
            slider("Open sea##waterWild", s.water.wild, 0.0f, 2.0f); // FEAT-WATER4c
            static bool s_showRippleActors = false; // FEAT-T66
            if (ImGui::TreeNode("Character reaction##waterCharReact")) // FEAT-T6 FEAT-T19 FEAT-T66
            {
                slider("React strength##waterReact", s.water.react, 0.0f, 1.0f);
                slider("Wake foam##waterReactFoam", s.water.reactfoam, 0.0f, 2.0f);
                slider("React size##waterReactSize", s.water.reactsize, 0.3f, 2.5f);
                slider("React wave spd##waterReactWave", s.water.reactwave, 0.2f, 2.5f);
                slider("React damp##waterReactDamp", s.water.reactdamp, 0.90f, 0.999f);
                slider("React disp##waterReactDisp", s.water.reactdisp, 0.0f, 2.5f);
                slider("Splash droplets##waterSplash", s.water.splash, 0.0f, 2.0f);
                ImGui::Checkbox("Show actors##waterShowActors", &s_showRippleActors);
                ImGui::TreePop();
            }
            if (s_showRippleActors && rdgfx_vk::active())
            {
                float posRad[16][4]{};
                float spdImm[16][2]{};
                uint8_t flags[16]{};
                const size_t nAct = rdgfx_vk::waterGetTrackedActors(posRad, spdImm, flags, 16u);
                const ImGuiIO &ioAct = ImGui::GetIO();
                ImDrawList *dlAct = ImGui::GetBackgroundDrawList();
                for (size_t ai = 0u; ai < nAct; ++ai)
                {
                    float nxy[2]{};
                    if (!ps2xWaterProjectWorld(posRad[ai], nxy))
                        continue;
                    const ImVec2 pt(nxy[0] * ioAct.DisplaySize.x, nxy[1] * ioAct.DisplaySize.y);
                    const bool inW = (flags[ai] & 1u) != 0u;
                    const bool isPl = (flags[ai] & 2u) != 0u;
                    const ImU32 col = inW ? IM_COL32(60, 255, 90, 240) : IM_COL32(255, 65, 65, 240);
                    dlAct->AddCircleFilled(pt, isPl ? 7.0f : 5.5f, col);
                    dlAct->AddCircle(pt, isPl ? 11.0f : 9.0f, col, 0, 2.0f);
                    char lbl[48];
                    std::snprintf(lbl, sizeof(lbl), "%s v=%.0f i=%.2f", isPl ? "P" : "A", spdImm[ai][0], spdImm[ai][1]);
                    dlAct->AddText(ImVec2(pt.x + 12.0f, pt.y - 7.0f), col, lbl);
                }
            }
            slider("Ocean wind##waterWind", s.water.wind, 1.0f, 35.0f); // FEAT-T21
            if (s.water.winddir < 0.0f) s.water.winddir = std::fmod(s.water.winddir + 360.0f, 360.0f); // FEAT-T30
            slider("Wave direction##waterWindDir", s.water.winddir, 0.0f, 360.0f); // FEAT-T21 FEAT-T30
            slider("Swell size##waterSwellSize", s.water.swellsize, 0.4f, 2.5f); // FEAT-T19
            slider("Swell speed##waterSwellSpd", s.water.swellspeed, 0.0f, 2.5f); // FEAT-T19
            slider("Far sun glitter##waterFarSun", s.water.farsun, 0.0f, 2.5f); // FEAT-T19
            slider("Far chop##waterFarChop", s.water.farchop, 0.0f, 2.5f); // FEAT-T19
            slider("Far haze##waterFarHaze", s.water.farhaze, 0.0f, 1.5f); // FEAT-T19
            slider("Far foam##waterFarFoam", s.water.farfoam, 0.0f, 2.0f); // FEAT-T21
            slider("Far FFT mix##waterFarMix", s.water.farmix, 0.0f, 1.0f); // FEAT-T27
            slider("Far wave height##waterFarHeight", s.water.farheight, 0.0f, 3.0f); // FEAT-T29
            slider("Shore bend##waterShoreBend", s.water.shorebend, 20.0f, 600.0f); // FEAT-T30
            slider("Shore waves##waterShoreWaves", s.water.shorewaves, 0.0f, 2.0f); // FEAT-T30
            slider("Obstacle block##waterObstBlock", s.water.obstblock, 0.0f, 1.0f); // FEAT-T30
            slider("Caustic net##waterNet", s.water.net, 0.0f, 2.0f); // FEAT-T33
            slider("Fine detail##waterDetail", s.water.detail, 0.0f, 2.0f); // FEAT-T35
            if (ImGui::TreeNode("Foam tuning##waterFoamTuning")) // FEAT-T57
            {
                slider("Sand amount##foamSandAmt", s.foam.sandamount, 0.0f, 8.0f);
                slider("Sand width##foamSandWidth", s.foam.sandwidth, 1.0f, 20.0f);
                slider("Sand life (s)##foamSandLife", s.foam.sandlife, 0.5f, 15.0f);
                slider("Rock amount##foamRockAmt", s.foam.rockamount, 0.0f, 8.0f);
                slider("Rock reach##foamRockReach", s.foam.rockreach, 2.0f, 30.0f);
                slider("Rock life (s)##foamRockLife", s.foam.rocklife, 0.5f, 15.0f);
                slider("Patch size##foamPatch", s.foam.patch, 0.3f, 4.0f);
                slider("Holes (porosity)##foamHoles", s.foam.holes, 0.0f, 1.0f);
                slider("Opacity##foamOpacity", s.foam.opacity, 0.0f, 1.0f);
                slider("Coverage##foamCoverage", s.foam.coverage, 0.2f, 3.0f);
                slider("Sea whitecaps##foamSea", s.foam.sea, 0.0f, 2.0f);
                changed |= ImGui::Checkbox("Foam test##waterFoamTest", &s.foam.test);
                ImGui::TextUnformatted(ps2xWaterFoamStatsText()); // FEAT-T52
                ImGui::TreePop();
            }
            slider("Wave spread##waterSpread", s.water.spread, 0.0f, 2.0f); // FEAT-T37
            slider("Wave groups##waterGroups", s.water.groups, 0.0f, 2.0f); // FEAT-T37
            slider("Two-tone##waterTwoTone", s.water.twotone, 0.0f, 1.0f); // FEAT-T40
            slider("Shore speed##waterShoreSpeed", s.water.shorespeed, 0.0f, 3.0f); // FEAT-T43
            slider("Wave crash##waterCrash", s.water.crash, 0.0f, 2.0f); // FEAT-T44
            slider("Reflected wave##waterReflectWave", s.water.reflectwave, 0.0f, 2.0f); // FEAT-T44
            slider("Beach backwash##waterBackwash", s.water.backwash, 0.0f, 1.0f); // FEAT-T44
            static const char *const kWaterModes[] = {"Sea (waves)", "Still water"}; // FEAT-T43
            int wMode = std::clamp(s.water.mode, 0, 1);
            if (ImGui::Combo("Water mode##waterMode", &wMode, kWaterModes, 2))
            {
                s.water.mode = wMode;
                changed = true;
            }
            static const char *const kWaterQualities[] = {"Low", "Medium", "High"}; // FEAT-T34
            int wq = std::clamp(s.water.quality, 0, 2);
            if (ImGui::Combo("Water quality##waterQuality", &wq, kWaterQualities, 3))
            {
                s.water.quality = wq;
                changed = true;
            }
            changed |= ImGui::Checkbox("Auto rocks##waterAutoRocks", &s.water.autorocks); // FEAT-T30
            changed |= ImGui::Checkbox("Draw behind see-through objects##waterSeeThrough", &s.water.seethrough); // FEAT-T60
            { // FEAT-T65
                int cutoutThresh = ::ps2xWaterCutoutDepthThreshold();
                if (ImGui::SliderInt("Cutout depth threshold##waterCutoutThresh", &cutoutThresh, 0, 96))
                    ::ps2xWaterSetCutoutDepthThreshold(cutoutThresh);
            }
            { // PROBE-T63: 3D draw order dump & draw limit probe
                if (ImGui::Button("Dump draw order (1 frame)##probeDrawOrder"))
                    ::ps2xProbeRequestDrawOrderDump();
                int drawLimit = ::ps2xProbeGetDrawLimit();
                if (ImGui::SliderInt("Draw limit (probe)##probeDrawLimit", &drawLimit, 0, 4000))
                    ::ps2xProbeSetDrawLimit(drawLimit);
                ImGui::SameLine();
                if (ImGui::SmallButton("-1##probeDrawLimDec"))
                    ::ps2xProbeSetDrawLimit(std::max(0, drawLimit - 1));
                ImGui::SameLine();
                if (ImGui::SmallButton("+1##probeDrawLimInc"))
                    ::ps2xProbeSetDrawLimit(std::min(4000, drawLimit + 1));
                ImGui::SameLine();
                ImGui::Text("(%u 3D)", ::ps2xProbeGetLast3dDrawCount());
            }
            static bool s_waveDirArrow = true; // FEAT-T30
            ImGui::SameLine();
            ImGui::Checkbox("Wave dir arrow##waterDirArrow", &s_waveDirArrow);
            bool dbg13 = (ps2xEnhanceDebugView() == 13); // FEAT-T21
            if (ImGui::Checkbox("Debug view 13 (Ripple/Energy)##waterDbg13", &dbg13))
                ps2xEnhanceSetDebugView(dbg13 ? 13 : 0);

            { // FEAT-T39: runtime-only water layer toggles & diagnostic show mode
                static const char *const kWaterShowModes[] = {
                    "Final", "Normal (RGB)", "Water depth (grey)", "Reflection only",
                    "Floor only", "Shore distance (grey)", "Level height (grey)",
                    "Arrival time", "Shelter", "Reflected arrival", "Impact points",
                    "Foam density", "Beach mask", "See-through mask"
                }; // FEAT-T43 FEAT-T44 FEAT-T45 FEAT-T49 FEAT-T59 FEAT-T60
                int showMode = ps2xWaterDebugShowMode();
                if (ImGui::Combo("Water show##waterShowMode", &showMode, kWaterShowModes, 14))
                    ps2xWaterDebugSetShowMode(showMode);

                if (ImGui::TreeNode("Water layers (debug)##waterDbgLayers"))
                {
                    uint32_t mask = ps2xWaterDebugMask();
                    if (ImGui::SmallButton("All on##waterDbgAllOn"))
                        mask = 0x1FFFFu;
                    ImGui::SameLine();
                    if (ImGui::SmallButton("All off##waterDbgAllOff"))
                        mask = 0u;

                    static const char *const kLayerNames[17] = {
                        "0 Near wave grad normals",
                        "1 Scrolling normal layers",
                        "2 Detail normal map",
                        "3 Large wave normals",
                        "4 Large wave geometry",
                        "5 Ripple field",
                        "6 Refraction / sea floor",
                        "7 Depth absorption / scatter",
                        "8 Deep light net & caustics",
                        "9 Reflection SSR",
                        "10 Sky reflection (Fresnel)",
                        "11 Two-tone deep blend",
                        "12 Sun glitter & sparks",
                        "13 Haze / far fade",
                        "14 Foam (all kinds)",
                        "15 Swell / shore height & runup",
                        "16 Obstacle/coast/level maps"
                    };
                    for (int bi = 0; bi < 17; ++bi)
                    {
                        bool on = ((mask >> bi) & 1u) != 0u;
                        if (ImGui::Checkbox(kLayerNames[bi], &on))
                        {
                            if (on) mask |= (1u << bi);
                            else mask &= ~(1u << bi);
                        }
                    }
                    ps2xWaterDebugSetMask(mask);
                    ImGui::TreePop();
                }
            }

            { // FEAT-T30: Obstacles polygon editor + outlines + wave direction debug arrow
                static bool s_obstDrawing = false;
                static WaterObstacleShape s_obstDraft{};
                static int s_obstSelected = -1;
                static std::string s_obstSaveMsg;
                std::vector<WaterObstacleShape> shapes = ps2xWaterObstaclesGet();
                bool shapesEdited = false;

                ImGui::Separator();
                ImGui::Text("Obstacles (%zu)", shapes.size());
                if (!s_obstDrawing)
                {
                    if (ImGui::Button("New shape##waterObstNew"))
                    {
                        s_obstDrawing = true;
                        s_obstDraft = WaterObstacleShape{};
                        s_obstSaveMsg.clear();
                    }
                }
                else
                {
                    ImGui::Text("Drawing (%zu/16 pts): LMB add, RMB undo", s_obstDraft.ptsXz.size() / 2u);
                    if (s_obstDraft.ptsXz.size() >= 6u)
                    {
                        if (ImGui::Button("Finish##waterObstFinish"))
                        {
                            shapes.push_back(s_obstDraft);
                            s_obstSelected = static_cast<int>(shapes.size()) - 1;
                            s_obstDrawing = false;
                            s_obstDraft.ptsXz.clear();
                            shapesEdited = true;
                        }
                        ImGui::SameLine();
                    }
                    if (ImGui::Button("Cancel##waterObstCancel"))
                    {
                        s_obstDrawing = false;
                        s_obstDraft.ptsXz.clear();
                    }

                    const ImGuiIO &io = ImGui::GetIO();
                    if (!io.WantCaptureMouse && io.DisplaySize.x > 1.0f && io.DisplaySize.y > 1.0f)
                    {
                        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && s_obstDraft.ptsXz.size() < 32u)
                        {
                            float xz[2]{};
                            if (ps2xWaterUnprojectToPlane(io.MousePos.x / io.DisplaySize.x, io.MousePos.y / io.DisplaySize.y, xz))
                            {
                                s_obstDraft.ptsXz.push_back(xz[0]);
                                s_obstDraft.ptsXz.push_back(xz[1]);
                            }
                        }
                        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && s_obstDraft.ptsXz.size() >= 2u)
                        {
                            s_obstDraft.ptsXz.pop_back();
                            s_obstDraft.ptsXz.pop_back();
                        }
                    }
                }
                ImGui::SameLine();
                if (ImGui::Button("Save for zone##waterObstSave"))
                    s_obstSaveMsg = ps2xWaterObstaclesSaveForZone() ? "Saved .water.ini" : "Save failed";
                if (!s_obstSaveMsg.empty())
                {
                    ImGui::SameLine();
                    ImGui::TextDisabled("%s", s_obstSaveMsg.c_str());
                }

                for (int i = 0; i < static_cast<int>(shapes.size()); ++i)
                {
                    ImGui::PushID(i);
                    const bool sel = (s_obstSelected == i);
                    char label[64];
                    std::snprintf(label, sizeof(label), "%s #%d (%zu pts)",
                                  shapes[i].type == 0 ? "Rock" : (shapes[i].type == 2 ? "Sand" : "Calm"), i + 1, shapes[i].ptsXz.size() / 2u); // FEAT-T59
                    if (ImGui::Selectable(label, sel, ImGuiSelectableFlags_AllowOverlap, ImVec2(170.0f, 0.0f)))
                        s_obstSelected = sel ? -1 : i;
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Delete"))
                    {
                        shapes.erase(shapes.begin() + i);
                        if (s_obstSelected == i) s_obstSelected = -1;
                        else if (s_obstSelected > i) --s_obstSelected;
                        shapesEdited = true;
                        ImGui::PopID();
                        break;
                    }
                    ImGui::PopID();
                }

                if (s_obstSelected >= 0 && s_obstSelected < static_cast<int>(shapes.size()))
                {
                    WaterObstacleShape &selSh = shapes[static_cast<size_t>(s_obstSelected)];
                    static const char *const kObstTypes[] = {"0 Rock (force rock)", "1 Calm area (damps)", "2 Sand (force beach)"}; // FEAT-T59
                    if (ImGui::Combo("Shape type##waterObstType", &selSh.type, kObstTypes, 3))
                        shapesEdited = true;
                    if (ImGui::SliderFloat("Shape strength##waterObstStr", &selSh.strength, 0.0f, 1.0f, "%.2f"))
                        shapesEdited = true;
                    if (ImGui::SliderFloat("Shape foam##waterObstFm", &selSh.foam, 0.0f, 2.0f, "%.2f"))
                        shapesEdited = true;
                }
                if (shapesEdited)
                    ps2xWaterObstaclesSet(shapes);

                // Draw polygon outlines and wave direction debug arrow while Water group is open
                const ImGuiIO &ioDraw = ImGui::GetIO();
                ImDrawList *dl = ImGui::GetBackgroundDrawList();
                const float dispW = ioDraw.DisplaySize.x;
                const float dispH = ioDraw.DisplaySize.y;
                const float wy = ps2xWaterGetBaseY();
                auto projPt = [&](float wx, float wz, ImVec2 &out) -> bool {
                    const float p3[3] = {wx, wy, wz};
                    float nxy[2]{};
                    if (!ps2xWaterProjectWorld(p3, nxy))
                        return false;
                    out = ImVec2(nxy[0] * dispW, nxy[1] * dispH);
                    return true;
                };
                auto drawPoly = [&](const WaterObstacleShape &sh, ImU32 col, bool closed) {
                    const size_t n = sh.ptsXz.size() / 2u;
                    for (size_t i = 0u; i < n; ++i)
                    {
                        ImVec2 a, b;
                        if (projPt(sh.ptsXz[i * 2u], sh.ptsXz[i * 2u + 1u], a))
                        {
                            dl->AddCircleFilled(a, 4.0f, col);
                            if (i + 1u < n || (closed && n >= 2u))
                            {
                                const size_t j = (i + 1u < n) ? (i + 1u) : 0u;
                                if (projPt(sh.ptsXz[j * 2u], sh.ptsXz[j * 2u + 1u], b))
                                    dl->AddLine(a, b, col, 2.0f);
                            }
                        }
                    }
                };
                for (int i = 0; i < static_cast<int>(shapes.size()); ++i)
                {
                    const ImU32 col = (i == s_obstSelected)
                                          ? IM_COL32(255, 240, 60, 240)
                                          : (shapes[i].type == 0 ? IM_COL32(255, 95, 70, 210)
                                                                 : (shapes[i].type == 2 ? IM_COL32(255, 220, 140, 210) : IM_COL32(80, 220, 255, 210))); // FEAT-T59
                    drawPoly(shapes[i], col, true);
                }
                if (s_obstDrawing)
                    drawPoly(s_obstDraft, IM_COL32(120, 255, 120, 240), false);

                if (s_waveDirArrow)
                {
                    float centerXz[2]{};
                    if (ps2xWaterUnprojectToPlane(0.5f, 0.55f, centerXz))
                    {
                        const float rad = s.water.winddir * (3.14159265358979323846f / 180.0f);
                        const float dx = std::cos(rad), dz = std::sin(rad);
                        const float len = 85.0f;
                        ImVec2 p0, p1, hL, hR;
                        if (projPt(centerXz[0], centerXz[1], p0) &&
                            projPt(centerXz[0] + dx * len, centerXz[1] + dz * len, p1))
                        {
                            dl->AddLine(p0, p1, IM_COL32(255, 255, 80, 240), 3.0f);
                            const float px = -dz, pz = dx;
                            if (projPt(centerXz[0] + dx * (len - 20.0f) + px * 12.0f, centerXz[1] + dz * (len - 20.0f) + pz * 12.0f, hL))
                                dl->AddLine(p1, hL, IM_COL32(255, 255, 80, 240), 3.0f);
                            if (projPt(centerXz[0] + dx * (len - 20.0f) - px * 12.0f, centerXz[1] + dz * (len - 20.0f) - pz * 12.0f, hR))
                                dl->AddLine(p1, hR, IM_COL32(255, 255, 80, 240), 3.0f);
                        }
                    }
                }
            }
            slider("Wall caustics##waterCaustOut", s.water.caustout, 0.0f, 2.0f); // FEAT-T7
            slider("Cau height##waterCauHeight", s.water.cauheight, 10.0f, 400.0f); // FEAT-T7
            slider("Cau reach##waterCauReach", s.water.caureach, 20.0f, 1200.0f); // FEAT-T7
            slider("Cau scale##waterCauScale", s.water.causcale, 0.25f, 4.0f); // FEAT-T7
            changed |= ImGui::Checkbox("Keep original foam##waterFoam", &s.water.foam);
            bool hideWater = ps2xHideGameWater();
            if (ImGui::Checkbox("Hide game water##hideGameWater", &hideWater))
                ps2xSetHideGameWater(hideWater);
        }
        ImGui::PopID();

        if (group("Time of day")) // FEAT-T10 FEAT-T11
        {
            static bool s_todPreview = false;
            static float s_todSpeed = 1.0f; // hours per real second
            changed |= ImGui::Checkbox("On##todOn", &s.tod.on);

            int mode = ps2xTodMode();
            const char *modeItems = "Fixed\0Cycle\0Random on level entry\0Global clock\0";
            if (ImGui::Combo("Mode##todMode", &mode, modeItems))
            {
                ps2xTodSetMode(mode);
                ps2xTodSaveConfig();
            }

            const float curH = ps2xTodCurrentHour();
            const int curMin = static_cast<int>(curH * 60.0f + 0.5f) % (24 * 60);
            ImGui::Text("Current hour: %02d:%02d (%.2f)", curMin / 60, curMin % 60, curH);

            float setNowH = curH;
            if (ImGui::SliderFloat("Set hour now##todSetNow", &setNowH, 0.0f, 24.0f, "%.2f"))
            {
                ps2xTodSetCurrentHour(setNowH);
                if (mode == 0)
                    s.tod.hour = setNowH;
            }

            if (mode == 1 || mode == 3)
            {
                float cycMin = ps2xTodCycleMin();
                if (ImGui::SliderFloat("Minutes per day##todCycMin", &cycMin, 0.5f, 120.0f, "%.1f min"))
                {
                    ps2xTodSetCycleMin(cycMin);
                    ps2xTodSaveConfig();
                }
            }
            if (mode == 2)
            {
                float randDay = ps2xTodRandDay();
                if (ImGui::SliderFloat("Random day weight##todRandDay", &randDay, 0.0f, 1.0f, "%.2f"))
                {
                    ps2xTodSetRandDay(randDay);
                    ps2xTodSaveConfig();
                }
            }

            slider("Fixed/start hour##todHour", s.tod.hour, 0.0f, 24.0f);
            float hWrap = std::fmod(s.tod.hour, 24.0f);
            if (hWrap < 0.0f) hWrap += 24.0f;
            const int totalMin = static_cast<int>(hWrap * 60.0f + 0.5f) % (24 * 60);
            ImGui::SameLine();
            ImGui::Text("%02d:%02d", totalMin / 60, totalMin % 60);

            ImGui::Checkbox("Preview speed test##todPrev", &s_todPreview);
            if (s_todPreview)
            {
                ImGui::SliderFloat("Preview speed (hr/s)##todSpd", &s_todSpeed, 0.05f, 6.0f, "%.2f");
                if (s.tod.on)
                {
                    float nextH = std::fmod(ps2xTodCurrentHour() + s_todSpeed * ImGui::GetIO().DeltaTime, 24.0f);
                    if (nextH < 0.0f) nextH += 24.0f;
                    ps2xTodSetCurrentHour(nextH);
                    if (mode == 0)
                    {
                        s.tod.hour = nextH;
                        changed = true;
                    }
                }
            }
            changed |= ImGui::Checkbox("Allow in zone##todAllow", &s.tod.allow);
            if (!s.tod.allow)
                slider("Zone fixed hour##todFixedHour", s.tod.fixedhour, 0.0f, 24.0f);
            slider("North yaw##todYaw", s.tod.northyaw, -180.0f, 180.0f);
            slider("Moonlight##todMoon", s.tod.moonlight, 0.0f, 1.0f);
            slider("Lamp night boost##todLampNight", s.tod.lampnight, 0.0f, 2.0f);
        }
        ImGui::PopID();

        if (group("Weather")) // FEAT-T12
        {
            int wMode = ps2xWeatherMode();
            const char *wModes = "Off\0Fixed\0Random on level entry\0";
            if (ImGui::Combo("Mode##wMode", &wMode, wModes))
            {
                ps2xWeatherSetMode(wMode);
                ps2xWeatherSaveConfig();
            }
            int wType = ps2xWeatherType();
            const char *wTypes = "Sunny\0Cloudy\0Rain\0Windy\0Storm\0";
            if (ImGui::Combo("Type##wType", &wType, wTypes))
            {
                ps2xWeatherSetType(wType);
                ps2xWeatherSaveConfig();
            }
            float wInt = ps2xWeatherIntensity();
            if (ImGui::SliderFloat("Intensity##wInt", &wInt, 0.0f, 1.0f, "%.2f"))
            {
                ps2xWeatherSetIntensity(wInt);
                ps2xWeatherSaveConfig();
            }
            const int effType = ps2xWeatherEffectiveType(s.weather.allow);
            const char *typeNames[5] = {"Sunny", "Cloudy", "Rain", "Windy", "Storm"};
            ImGui::Text("Active: %s (%.2f)%s", typeNames[std::clamp(effType, 0, 4)],
                        ps2xWeatherEffectiveIntensity(s.weather.allow),
                        s.weather.allow ? "" : " [zone blocked]");

            ImGui::TextUnformatted("Preview:");
            for (int b = 0; b < 5; ++b)
            {
                if (b > 0) ImGui::SameLine();
                if (ImGui::SmallButton(typeNames[b]))
                {
                    ps2xWeatherSetMode(1);
                    ps2xWeatherSetType(b);
                    ps2xWeatherSaveConfig();
                }
            }
            changed |= ImGui::Checkbox("Allow in zone##weatherAllow", &s.weather.allow);
        }
        ImGui::PopID();

        if (group("Ground reaction")) // FEAT-T13
        {
            const char *gTypes = "None\0Snow\0Sand\0";
            if (ImGui::Combo("Ground type##groundType", &s.ground.type, gTypes))
                changed = true;
            slider("Depth##groundDepth", s.ground.depth, 0.0f, 2.0f);
            slider("Recover##groundRecover", s.ground.recover, 0.0f, 2.0f);
            slider("Size##groundSize", s.ground.size, 0.2f, 3.0f);
            slider("Sparkle##groundSparkle", s.ground.sparkle, 0.0f, 2.0f);
            slider("Mask lum##groundMaskLum", s.ground.masklum, 0.0f, 1.0f);
            slider("Mask sat##groundMaskSat", s.ground.masksat, 0.0f, 1.0f);
            slider("Mask hue##groundMaskHue", s.ground.maskhue, -0.5f, 0.5f);
        }
        ImGui::PopID();

        if (group("Reflective ground")) // FEAT-T14
        {
            changed |= ImGui::Checkbox("On##refOn", &s.ref.on);
            slider("Strength##refStr", s.ref.strength, 0.0f, 1.5f);
            slider("Fresnel##refFres", s.ref.fresnel, 0.0f, 1.0f);
            if (ImGui::SliderInt("Steps##refSteps", &s.ref.steps, 4, 32))
                changed = true;
            slider("Roughness##refRough", s.ref.rough, 0.0f, 1.0f);
            slider("Wet darken##refWetDark", s.ref.wetdark, 0.0f, 1.0f);

            bool dbg12 = (ps2xEnhanceDebugView() == 12);
            if (ImGui::Checkbox("Debug view 12 (Gloss map)##refDbg12", &dbg12))
                ps2xEnhanceSetDebugView(dbg12 ? 12 : 0);

            if (ImGui::TreeNode("Gloss paint##glossPaint"))
            {
                RdGlossBrush gb = ps2xGlossBrushGet();
                bool gbChg = false;
                gbChg |= ImGui::Checkbox("Brush active (free cam LMB)##gbAct", &gb.active);
                const char *gbModes = "Paint\0Erase\0";
                gbChg |= ImGui::Combo("Mode##gbMode", &gb.mode, gbModes);
                gbChg |= ImGui::SliderFloat("Radius##gbRad", &gb.radius, 10.0f, 800.0f, "%.0f");
                gbChg |= ImGui::SliderFloat("Strength##gbStr", &gb.strength, 0.05f, 1.0f, "%.2f");
                if (gbChg)
                    ps2xGlossBrushSet(gb);

                if (ImGui::Button("Paint##gbBtnP")) { gb.mode = 0; gb.active = true; ps2xGlossBrushSet(gb); }
                ImGui::SameLine();
                if (ImGui::Button("Erase##gbBtnE")) { gb.mode = 1; gb.active = true; ps2xGlossBrushSet(gb); }
                ImGui::SameLine();
                if (ImGui::Button("Fill##gbBtnF")) ps2xGlossFill(255u);
                ImGui::SameLine();
                if (ImGui::Button("Clear##gbBtnC")) ps2xGlossFill(0u);
                if (ImGui::Button("Wet shore preset##gbWetShore")) ps2xGlossPresetWetShore();
                ImGui::SameLine();
                if (ImGui::Button(ps2xGlossUnsaved() ? "Save .gloss*##gbSave" : "Save .gloss##gbSave"))
                    ps2xGlossSave();
                ImGui::TreePop();
            }
        }
        ImGui::PopID();

        if (group("Clouds")) // FEAT-T9
        {
            changed |= ImGui::Checkbox("On##cloudsOn", &s.clouds.on);
            slider("Coverage##cloudsCov", s.clouds.coverage, 0.0f, 1.0f);
            slider("Density##cloudsDens", s.clouds.density, 0.0f, 3.0f);
            slider("Base height##cloudsBase", s.clouds.base, -500.0f, 4000.0f);
            slider("Thickness##cloudsThick", s.clouds.thickness, 20.0f, 2000.0f);
            slider("Speed##cloudsSpeed", s.clouds.speed, 0.0f, 200.0f);
            slider("Wind dir##cloudsDir", s.clouds.dir, -180.0f, 180.0f);
            slider("Softness##cloudsSoft", s.clouds.softness, 0.05f, 1.0f);
            color("Tint##cloudsTint", s.clouds.tint);
            slider("Sunlight##cloudsSun", s.clouds.sunlight, 0.0f, 2.0f);
            if (ImGui::InputText("Hide list##cloudsHide", s.clouds.hide, sizeof(s.clouds.hide)))
                changed = true;
            if (ImGui::TreeNode("Sky pieces##skyPieces"))
            {
                const Ps2FreeCamInfo fc = ps2xFreeCamGetInfo();
                float camPos[3] = {fc.pos[0], fc.pos[1], fc.pos[2]};
                ps2xEnhGetCameraPos(camPos);
                static std::vector<RdSkyPieceInfo> s_skyPieces(256u);
                const size_t nSky = ps2xScenerySkyPieces(s_skyPieces.data(), s_skyPieces.size());
                struct SkyRow { std::string name; float dist; bool visible; };
                std::vector<SkyRow> rows;
                rows.reserve(nSky);
                for (size_t i = 0; i < nSky; ++i)
                {
                    const float dx = s_skyPieces[i].pos[0] - camPos[0];
                    const float dy = s_skyPieces[i].pos[1] - camPos[1];
                    const float dz = s_skyPieces[i].pos[2] - camPos[2];
                    rows.push_back(SkyRow{s_skyPieces[i].name, std::sqrt(dx * dx + dy * dy + dz * dz), s_skyPieces[i].visible});
                }
                std::sort(rows.begin(), rows.end(), [](const SkyRow &a, const SkyRow &b) { return a.dist < b.dist; });
                auto lowStr = [](const std::string &in) {
                    std::string out = in;
                    for (char &ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                    return out;
                };
                auto parseHideTokens = [&]() {
                    std::vector<std::string> toks;
                    std::stringstream ss(s.clouds.hide);
                    std::string item;
                    while (std::getline(ss, item, ','))
                    {
                        size_t a = 0;
                        while (a < item.size() && std::isspace(static_cast<unsigned char>(item[a]))) ++a;
                        size_t b = item.size();
                        while (b > a && std::isspace(static_cast<unsigned char>(item[b - 1]))) --b;
                        if (b > a) toks.push_back(item.substr(a, b - a));
                    }
                    return toks;
                };
                ImGui::BeginChild("skyPiecesList", ImVec2(0.0f, 140.0f), true);
                for (size_t i = 0; i < rows.size(); ++i)
                {
                    std::vector<std::string> toks = parseHideTokens();
                    const std::string lowName = lowStr(rows[i].name);
                    bool isHidden = false;
                    for (const std::string &tk : toks)
                        if (lowName.find(lowStr(tk)) != std::string::npos) { isHidden = true; break; }
                    char lbl[128];
                    std::snprintf(lbl, sizeof(lbl), "%s (%.0f) [%s]##sky%zu",
                                  rows[i].name.c_str(), rows[i].dist, rows[i].visible ? "vis" : "hid", i);
                    bool hideCb = isHidden;
                    if (ImGui::Checkbox(lbl, &hideCb))
                    {
                        if (hideCb)
                            toks.push_back(rows[i].name);
                        else
                        {
                            toks.erase(std::remove_if(toks.begin(), toks.end(), [&](const std::string &tk) {
                                return lowName.find(lowStr(tk)) != std::string::npos;
                            }), toks.end());
                        }
                        std::string joined;
                        for (size_t ti = 0; ti < toks.size(); ++ti)
                        {
                            if (ti > 0) joined += ",";
                            joined += toks[ti];
                        }
                        std::snprintf(s.clouds.hide, sizeof(s.clouds.hide), "%s", joined.c_str());
                        changed = true;
                    }
                }
                ImGui::EndChild();
                ImGui::TreePop();
            }
        }
        ImGui::PopID();

        if (changed)
        {
            ps2xEnhanceSetSettings(s);
        }

        if (group("Lamps")) // FEAT-LAMP
        {
            const RdLampSnapshot snap = ps2xLampsSnapshot();
            const Ps2FreeCamInfo fc = ps2xFreeCamGetInfo();
            { // FEAT-UNDO
                char undoLabel[32], redoLabel[32];
                std::snprintf(undoLabel, sizeof(undoLabel), "Undo (%d)", snap.undoCount);
                std::snprintf(redoLabel, sizeof(redoLabel), "Redo (%d)", snap.redoCount);
                ImGui::BeginDisabled(snap.undoCount <= 0);
                if (ImGui::Button(undoLabel))
                    ps2xLampsUndo();
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::BeginDisabled(snap.redoCount <= 0);
                if (ImGui::Button(redoLabel))
                    ps2xLampsRedo();
                ImGui::EndDisabled();
            }
            ImGui::BeginDisabled(!fc.active || snap.lamps.size() >= kRdMaxLamps);
            if (ImGui::Button("Add at camera"))
            {
                ps2xLampsAddAt(fc.pos);
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(snap.stage.empty());
            if (ImGui::Button("Save lamps"))
            {
                ps2xLampsSave();
            }
            ImGui::EndDisabled();
            if (snap.unsaved)
            {
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "unsaved");
            }
            float placeH = ps2xLampsGetPlaceHeight(); // FEAT-PICK
            if (ImGui::SliderFloat("Place height", &placeH, 0.0f, 300.0f, "%.0f"))
            {
                ps2xLampsSetPlaceHeight(placeH);
            }
            for (int i = 0; i < static_cast<int>(snap.lamps.size()); ++i)
            {
                char label[96];
                std::snprintf(label, sizeof(label), "Lamp %d (%.0f, %.0f, %.0f)##lamp%d",
                              i + 1, snap.lamps[i].pos[0], snap.lamps[i].pos[1], snap.lamps[i].pos[2], i);
                if (ImGui::Selectable(label, i == snap.selected))
                {
                    ps2xLampsSelect(i);
                }
            }
            if (snap.selected >= 0 && snap.selected < static_cast<int>(snap.lamps.size()))
            {
                RdLamp cur = snap.lamps[snap.selected];
                bool lampChanged = false;
                bool lampActivated = false;   // FEAT-UNDO
                bool lampDeactivated = false; // FEAT-UNDO
                auto trackLampEdit = [&](bool changedItem) {
                    lampChanged |= changedItem;
                    lampActivated |= ImGui::IsItemActivated();
                    lampDeactivated |= ImGui::IsItemDeactivated();
                };
                trackLampEdit(ImGui::ColorEdit3("Color##lamp", cur.color, ImGuiColorEditFlags_Float));
                trackLampEdit(ImGui::SliderFloat("Intensity##lamp", &cur.intensity, 0.0f, 8.0f));
                trackLampEdit(ImGui::SliderFloat("Radius##lamp", &cur.radius, 20.0f, 3000.0f, "%.1f", ImGuiSliderFlags_Logarithmic));
                const char *lampTypes[] = {"Point", "Cone / Spot", "Directional", "Rectangle"}; // FEAT-T1
                trackLampEdit(ImGui::Combo("Type##lampType", &cur.type, lampTypes, 4));
                if (cur.type != kLampPoint)
                {
                    trackLampEdit(ImGui::SliderFloat("Yaw##lampYaw", &cur.yaw, -180.0f, 180.0f, "%.1f deg"));
                    trackLampEdit(ImGui::SliderFloat("Pitch##lampPitch", &cur.pitch, -89.0f, 89.0f, "%.1f deg"));
                }
                if (cur.type == kLampCone)
                {
                    trackLampEdit(ImGui::SliderFloat("Cone angle##lampAngle", &cur.coneAngle, 5.0f, 170.0f, "%.1f deg"));
                    trackLampEdit(ImGui::SliderFloat("Edge softness##lampSoft", &cur.softness, 0.01f, 1.0f));
                    trackLampEdit(ImGui::Checkbox("Show beam##lampBeam", &cur.showBeam));
                }
                else if (cur.type == kLampDirectional)
                {
                    trackLampEdit(ImGui::SliderFloat("Edge softness##lampSoft", &cur.softness, 0.01f, 1.0f));
                }
                else if (cur.type == kLampRect)
                {
                    trackLampEdit(ImGui::SliderFloat("Width##lampW", &cur.width, 5.0f, 1000.0f, "%.1f"));
                    trackLampEdit(ImGui::SliderFloat("Height##lampH", &cur.height, 5.0f, 1000.0f, "%.1f"));
                    trackLampEdit(ImGui::SliderFloat("Edge softness##lampSoft", &cur.softness, 0.01f, 1.0f));
                }
                trackLampEdit(ImGui::Checkbox("Night only##lampNight", &cur.nightOnly)); // FEAT-T10
                trackLampEdit(ImGui::SliderFloat("Glow##lamp", &cur.glow, 0.0f, 2.0f)); // FEAT-GLOW
                trackLampEdit(ImGui::SliderFloat("Glow size##lamp", &cur.glowSize, 5.0f, 300.0f, "%.1f", ImGuiSliderFlags_Logarithmic)); // FEAT-GLOW
                trackLampEdit(ImGui::SliderFloat("Flicker##lamp", &cur.flicker, 0.0f, 1.0f)); // FEAT-GLOW
                const char *lampAnims[] = {"Steady", "Candle flicker", "Broken lamp", "Pulse", "Magic shimmer", "Strobe"}; // FEAT-T2
                trackLampEdit(ImGui::Combo("Anim##lampAnim", &cur.anim, lampAnims, 6));
                if (cur.anim != kLampAnimSteady)
                {
                    trackLampEdit(ImGui::SliderFloat("Anim speed##lampAnimSpd", &cur.animSpeed, 0.1f, 5.0f));
                    trackLampEdit(ImGui::SliderFloat("Anim amount##lampAnimAmt", &cur.animAmount, 0.0f, 1.0f));
                    trackLampEdit(ImGui::SliderFloat("Anim seed##lampAnimSeed", &cur.animSeed, 0.0f, 100.0f, "%.1f"));
                    if (cur.anim == kLampAnimMagic)
                        trackLampEdit(ImGui::ColorEdit3("Color 2##lampCol2", cur.color2, ImGuiColorEditFlags_Float));
                }
                if (lampActivated)
                    ps2xLampsBeginUndoGroup(); // FEAT-UNDO
                if (lampChanged)
                {
                    ps2xLampsUpdate(snap.selected, cur);
                }
                if (lampDeactivated)
                    ps2xLampsEndUndoGroup(); // FEAT-UNDO
                if (ImGui::Button("Torch preset##lamp")) // FEAT-GLOW
                {
                    cur.color[0] = 1.0f;
                    cur.color[1] = 0.55f;
                    cur.color[2] = 0.2f;
                    cur.intensity = 1.8f;
                    cur.radius = 220.0f;
                    cur.glow = 0.8f;
                    cur.glowSize = 30.0f;
                    cur.flicker = 0.5f;
                    ps2xLampsUpdate(snap.selected, cur);
                }
                ImGui::BeginDisabled(!fc.active);
                if (ImGui::Button("Move to camera"))
                {
                    cur.pos[0] = fc.pos[0];
                    cur.pos[1] = fc.pos[1];
                    cur.pos[2] = fc.pos[2];
                    ps2xLampsUpdate(snap.selected, cur);
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button("Delete##lamp"))
                {
                    ps2xLampsDelete(snap.selected);
                }
            }
            // FEAT-T4: Object picker & attached lamps
            ImGui::Separator();
            static bool s_objPicker = false;
            ImGui::Checkbox("Object picker##objPicker", &s_objPicker);
            if (s_objPicker)
            {
                float camPos[3] = {fc.pos[0], fc.pos[1], fc.pos[2]};
                ps2xEnhGetCameraPos(camPos);
                static std::vector<RdNamedObject> s_pickObjs(256u);
                const size_t nObjs = ps2xSceneryNamedObjects(s_pickObjs.data(), s_pickObjs.size());
                struct NearObj { std::string name; float dist; };
                std::vector<NearObj> nearObjs;
                nearObjs.reserve(32u);
                for (size_t oi = 0; oi < nObjs; ++oi)
                {
                    const float dx = s_pickObjs[oi].matrix[3][0] - camPos[0];
                    const float dy = s_pickObjs[oi].matrix[3][1] - camPos[1];
                    const float dz = s_pickObjs[oi].matrix[3][2] - camPos[2];
                    const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
                    if (d <= 400.0f)
                        nearObjs.push_back(NearObj{s_pickObjs[oi].name, d});
                }
                std::sort(nearObjs.begin(), nearObjs.end(), [](const NearObj &a, const NearObj &b) {
                    return a.dist < b.dist;
                });
                static auto s_lastPickLog = std::chrono::steady_clock::now() - std::chrono::seconds(3);
                const auto nowTp = std::chrono::steady_clock::now();
                if (std::chrono::duration<double>(nowTp - s_lastPickLog).count() >= 2.0)
                {
                    s_lastPickLog = nowTp;
                    for (const NearObj &no : nearObjs)
                        ps2xSafeLog("[objpick] %s %.1f\n", no.name.c_str(), no.dist);
                }
                if (nearObjs.empty())
                {
                    ImGui::TextDisabled("No objects within 400 units");
                }
                else
                {
                    ImGui::BeginChild("objPickerList", ImVec2(0.0f, 120.0f), true);
                    for (size_t oi = 0; oi < nearObjs.size(); ++oi)
                    {
                        char itemLabel[96];
                        std::snprintf(itemLabel, sizeof(itemLabel), "%s (%.1f)##pick%zu",
                                      nearObjs[oi].name.c_str(), nearObjs[oi].dist, oi);
                        if (ImGui::Selectable(itemLabel, false))
                            ps2xAttachedLampsAdd(nearObjs[oi].name);
                    }
                    ImGui::EndChild();
                }
            }
            for (int i = 0; i < static_cast<int>(snap.attachedLamps.size()); ++i)
            {
                char alabel[96];
                std::snprintf(alabel, sizeof(alabel), "Attach: %s##att%d",
                              snap.attachedLamps[i].pattern.c_str(), i);
                if (ImGui::Selectable(alabel, i == snap.selectedAttached))
                    ps2xAttachedLampsSelect(i);
            }
            if (snap.selectedAttached >= 0 && snap.selectedAttached < static_cast<int>(snap.attachedLamps.size()))
            {
                RdAttachedLamp al = snap.attachedLamps[snap.selectedAttached];
                bool alChanged = false;
                char patBuf[64]{};
                std::snprintf(patBuf, sizeof(patBuf), "%s", al.pattern.c_str());
                if (ImGui::InputText("Pattern##attPat", patBuf, sizeof(patBuf)))
                {
                    al.pattern = patBuf;
                    alChanged = true;
                }
                alChanged |= ImGui::DragFloat3("Offset##attOff", al.offset, 1.0f, -500.0f, 500.0f, "%.1f");
                alChanged |= ImGui::ColorEdit3("Color##attCol", al.color, ImGuiColorEditFlags_Float);
                alChanged |= ImGui::SliderFloat("Intensity##attInt", &al.intensity, 0.0f, 8.0f);
                alChanged |= ImGui::SliderFloat("Radius##attRad", &al.radius, 20.0f, 3000.0f, "%.1f", ImGuiSliderFlags_Logarithmic);
                const char *attTypes[] = {"Point", "Cone / Spot", "Directional", "Rectangle"};
                alChanged |= ImGui::Combo("Type##attType", &al.type, attTypes, 4);
                if (al.type != kLampPoint)
                {
                    alChanged |= ImGui::SliderFloat("Yaw##attYaw", &al.yaw, -180.0f, 180.0f, "%.1f deg");
                    alChanged |= ImGui::SliderFloat("Pitch##attPitch", &al.pitch, -89.0f, 89.0f, "%.1f deg");
                }
                if (al.type == kLampCone)
                {
                    alChanged |= ImGui::SliderFloat("Cone angle##attAng", &al.coneAngle, 5.0f, 170.0f, "%.1f deg");
                    alChanged |= ImGui::SliderFloat("Edge softness##attSoft", &al.softness, 0.01f, 1.0f);
                    alChanged |= ImGui::Checkbox("Show beam##attBeam", &al.showBeam);
                }
                else if (al.type == kLampDirectional)
                {
                    alChanged |= ImGui::SliderFloat("Edge softness##attSoft", &al.softness, 0.01f, 1.0f);
                }
                else if (al.type == kLampRect)
                {
                    alChanged |= ImGui::SliderFloat("Width##attW", &al.width, 5.0f, 1000.0f, "%.1f");
                    alChanged |= ImGui::SliderFloat("Height##attH", &al.height, 5.0f, 1000.0f, "%.1f");
                    alChanged |= ImGui::SliderFloat("Edge softness##attSoft", &al.softness, 0.01f, 1.0f);
                }
                alChanged |= ImGui::Checkbox("Night only##attNight", &al.nightOnly); // FEAT-T10
                const char *attAnims[] = {"Steady", "Candle flicker", "Broken lamp", "Pulse", "Magic shimmer", "Strobe"};
                alChanged |= ImGui::Combo("Anim##attAnim", &al.anim, attAnims, 6);
                if (al.anim != kLampAnimSteady)
                {
                    alChanged |= ImGui::SliderFloat("Anim speed##attAnimSpd", &al.animSpeed, 0.1f, 5.0f);
                    alChanged |= ImGui::SliderFloat("Anim amount##attAnimAmt", &al.animAmount, 0.0f, 1.0f);
                    if (al.anim == kLampAnimMagic)
                        alChanged |= ImGui::ColorEdit3("Color 2##attCol2", al.color2, ImGuiColorEditFlags_Float);
                }
                if (alChanged)
                    ps2xAttachedLampsUpdate(snap.selectedAttached, al);
                if (ImGui::Button("Delete attached##attDel"))
                    ps2xAttachedLampsDelete(snap.selectedAttached);
            }
        }
        ImGui::PopID();

        if (group("Clones")) // FEAT-T5
        {
            const RdLampSnapshot snap = ps2xLampsSnapshot();
            const Ps2FreeCamInfo fc = ps2xFreeCamGetInfo();
            float camPos[3] = {fc.pos[0], fc.pos[1], fc.pos[2]};
            ps2xEnhGetCameraPos(camPos);

            static char s_cloneFilter[64] = "";
            ImGui::InputText("Filter##cloneFilter", s_cloneFilter, sizeof(s_cloneFilter));
            static std::vector<RdNamedObject> s_cloneObjs(256u);
            const size_t nObjs = ps2xSceneryNamedObjects(s_cloneObjs.data(), s_cloneObjs.size());
            struct NearPiece { std::string name; float dist; };
            std::vector<NearPiece> nearPieces;
            nearPieces.reserve(32u);
            size_t tmpPi = 0;
            for (size_t oi = 0; oi < nObjs; ++oi)
            {
                if (!ps2xSceneryFindPieceIndex(s_cloneObjs[oi].name, tmpPi))
                    continue;
                if (s_cloneFilter[0] != '\0')
                {
                    std::string ns = s_cloneObjs[oi].name, fs = s_cloneFilter;
                    for (char &ch : ns) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                    for (char &ch : fs) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                    if (ns.find(fs) == std::string::npos)
                        continue;
                }
                const float dx = s_cloneObjs[oi].matrix[3][0] - camPos[0];
                const float dy = s_cloneObjs[oi].matrix[3][1] - camPos[1];
                const float dz = s_cloneObjs[oi].matrix[3][2] - camPos[2];
                nearPieces.push_back(NearPiece{s_cloneObjs[oi].name, std::sqrt(dx * dx + dy * dy + dz * dz)});
            }
            std::sort(nearPieces.begin(), nearPieces.end(), [](const NearPiece &a, const NearPiece &b) {
                return a.dist < b.dist;
            });
            static int s_srcIdx = 0;
            if (s_srcIdx >= static_cast<int>(nearPieces.size())) s_srcIdx = 0;
            if (!nearPieces.empty())
            {
                ImGui::BeginChild("cloneSrcList", ImVec2(0.0f, 110.0f), true);
                const size_t nShow = std::min<size_t>(nearPieces.size(), 40u);
                for (size_t i = 0; i < nShow; ++i)
                {
                    char lbl[96];
                    std::snprintf(lbl, sizeof(lbl), "%s (%.0f)##csrc%zu", nearPieces[i].name.c_str(), nearPieces[i].dist, i);
                    if (ImGui::Selectable(lbl, static_cast<int>(i) == s_srcIdx))
                        s_srcIdx = static_cast<int>(i);
                }
                ImGui::EndChild();
            }
            else
            {
                ImGui::TextDisabled("No scenery pieces loaded");
            }
            ImGui::BeginDisabled(nearPieces.empty() || snap.clones.size() >= kRdMaxClones);
            if (ImGui::Button("Add in front of camera##cloneAdd"))
            {
                const float fl = std::sqrt(fc.fwd[0] * fc.fwd[0] + fc.fwd[1] * fc.fwd[1] + fc.fwd[2] * fc.fwd[2]);
                const float fx = (fl > 1e-4f) ? (fc.fwd[0] / fl) : 0.0f;
                const float fy = (fl > 1e-4f) ? (fc.fwd[1] / fl) : 0.0f;
                const float fz = (fl > 1e-4f) ? (fc.fwd[2] / fl) : 1.0f;
                const float placePos[3] = {
                    camPos[0] + fx * 120.0f,
                    camPos[1] + fy * 120.0f,
                    camPos[2] + fz * 120.0f};
                ps2xClonesAdd(nearPieces[s_srcIdx].name, placePos, 0.0f);
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(snap.stage.empty());
            if (ImGui::Button("Save for zone##cloneSave"))
                ps2xClonesSave();
            ImGui::EndDisabled();
            if (snap.clonesUnsaved)
            {
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "unsaved");
            }
            for (int i = 0; i < static_cast<int>(snap.clones.size()); ++i)
            {
                char clbl[96];
                std::snprintf(clbl, sizeof(clbl), "Clone %d: %s##clone%d", i + 1, snap.clones[i].source.c_str(), i);
                if (ImGui::Selectable(clbl, i == snap.selectedClone))
                    ps2xClonesSelect(i);
            }
            if (snap.selectedClone >= 0 && snap.selectedClone < static_cast<int>(snap.clones.size()))
            {
                RdClone cur = snap.clones[snap.selectedClone];
                bool cChanged = false;
                cChanged |= ImGui::DragFloat("X##cloneX", &cur.pos[0], 1.0f, -20000.0f, 20000.0f, "%.1f");
                cChanged |= ImGui::DragFloat("Y##cloneY", &cur.pos[1], 1.0f, -20000.0f, 20000.0f, "%.1f");
                cChanged |= ImGui::DragFloat("Z##cloneZ", &cur.pos[2], 1.0f, -20000.0f, 20000.0f, "%.1f");
                if (ImGui::Button("Drop to ground##cloneDrop"))
                {
                    float gy = cur.pos[1];
                    if (ps2xSceneryGroundY(cur.pos[0], cur.pos[2], cur.pos[1], gy))
                    {
                        cur.pos[1] = gy;
                        cChanged = true;
                    }
                }
                cChanged |= ImGui::SliderFloat("Yaw##cloneYaw", &cur.yaw, -180.0f, 180.0f, "%.1f deg");
                cChanged |= ImGui::SliderFloat("Scale##cloneScale", &cur.scale, 0.1f, 5.0f, "%.2f");
                cChanged |= ImGui::ColorEdit3("Tint##cloneTint", cur.tint, ImGuiColorEditFlags_Float);
                if (cChanged)
                    ps2xClonesUpdate(snap.selectedClone, cur);
                ImGui::BeginDisabled(snap.clones.size() >= kRdMaxClones);
                if (ImGui::Button("Duplicate##cloneDup"))
                    ps2xClonesDuplicate(snap.selectedClone);
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button("Delete##cloneDel"))
                    ps2xClonesDelete(snap.selectedClone);
            }
        }
        ImGui::PopID();

        if (group("Beams")) // FEAT-BEAM
        {
            const RdLampSnapshot snap = ps2xLampsSnapshot();
            const Ps2FreeCamInfo fc = ps2xFreeCamGetInfo();
            bool showBeams = snap.showBeams;
            if (ImGui::Checkbox("Show beams", &showBeams))
            {
                ps2xBeamsSetShow(showBeams);
            }
            ImGui::BeginDisabled(!fc.active || snap.beams.size() >= kRdMaxBeams);
            if (ImGui::Button("Add at camera##beam"))
            {
                ps2xBeamsAddAt(fc.pos, fc.fwd);
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(snap.stage.empty());
            if (ImGui::Button("Save lamps##beam"))
            {
                ps2xLampsSave();
            }
            ImGui::EndDisabled();
            if (snap.unsaved)
            {
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "unsaved");
            }
            if (snap.beamDraft.active) // FEAT-BEAMDRAFT FEAT-BEAMSUN
            {
                RdBeamDraft d = snap.beamDraft;
                bool dChanged = false;
                static bool s_draftSunRefused = false;
                const RdEnhanceSettings esSun = ps2xEnhanceSettings();
                const float sunL = std::sqrt(esSun.sunDir[0] * esSun.sunDir[0] + esSun.sunDir[1] * esSun.sunDir[1] + esSun.sunDir[2] * esSun.sunDir[2]);
                const bool sunAboveHorizon = (sunL > 1e-4f && (esSun.sunDir[1] / sunL) > 0.05f);
                ImGui::SeparatorText(d.editIndex >= 0 ? "Editing beam in world" : "New beam draft");
                bool fromSun = d.fromSun;
                if (ImGui::Checkbox("From the sun (U)##beamDraftSun", &fromSun))
                {
                    if (!ps2xBeamDraftSetFromSun(fromSun))
                        s_draftSunRefused = true;
                    else
                    {
                        s_draftSunRefused = false;
                        d.fromSun = fromSun;
                        if (fromSun)
                        {
                            d.selectedHandle = 1;
                            if (d.intensity == 0.6f) d.intensity = 0.1f; // FIX-BEAMFLARE
                        }
                        else if (d.intensity == 0.1f)
                        {
                            d.intensity = 0.6f; // FIX-BEAMFLARE
                        }
                    }
                }
                if (s_draftSunRefused && !sunAboveHorizon)
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), "Our sun is below the horizon.");
                }
                dChanged |= ImGui::ColorEdit3("Color##beamDraft", d.color, ImGuiColorEditFlags_Float);
                dChanged |= ImGui::SliderFloat("Intensity##beamDraft", &d.intensity, 0.0f, 4.0f);
                dChanged |= ImGui::SliderFloat("Width##beamDraft", &d.width, 5.0f, 500.0f);
                dChanged |= ImGui::SliderFloat("Spread##beamDraft", &d.spread, 0.0f, 3.0f);
                if (!d.fromSun)
                {
                    dChanged |= ImGui::Checkbox("Stop at target##beamDraft", &d.stopAtTarget);
                    if (d.stopAtTarget)
                    {
                        const float dx = d.target[0] - d.source[0];
                        const float dy = d.target[1] - d.source[1];
                        const float dz = d.target[2] - d.source[2];
                        float distLen = std::sqrt(dx * dx + dy * dy + dz * dz);
                        ImGui::BeginDisabled(true);
                        ImGui::SliderFloat("Length##beamDraft", &distLen, 50.0f, 5000.0f);
                        ImGui::EndDisabled();
                    }
                    else
                    {
                        dChanged |= ImGui::SliderFloat("Length##beamDraft", &d.length, 50.0f, 5000.0f);
                    }
                }
                if (dChanged)
                    ps2xBeamDraftSet(d);
                if (ImGui::Button("Confirm##beamDraft"))
                {
                    s_draftSunRefused = false;
                    ps2xBeamDraftConfirm();
                }
                ImGui::SameLine();
                if (ImGui::Button("Cancel##beamDraft"))
                {
                    s_draftSunRefused = false;
                    ps2xBeamDraftCancel();
                }
                ImGui::TextDisabled(d.fromSun
                    ? "Click/drag: move target  Alt+Wheel: height  Ctrl+Wheel: width  Shift+Wheel: spread  U: sun  Enter: confirm  Esc: cancel"
                    : "Click/drag: move handle  Alt+Wheel: height  Ctrl+Wheel: width  Shift+Wheel: spread  U: sun  Enter: confirm  Esc: cancel");
            }
            for (int i = 0; i < static_cast<int>(snap.beams.size()); ++i)
            {
                char label[96];
                std::snprintf(label, sizeof(label), "Beam %d (%.0f, %.0f, %.0f)##beam%d",
                              i + 1, snap.beams[i].pos[0], snap.beams[i].pos[1], snap.beams[i].pos[2], i);
                if (ImGui::Selectable(label, i == snap.selectedBeam))
                {
                    ps2xBeamsSelect(i);
                }
            }
            if (snap.selectedBeam >= 0 && snap.selectedBeam < static_cast<int>(snap.beams.size()))
            {
                RdBeam cur = snap.beams[snap.selectedBeam];
                bool beamChanged = false;
                bool beamActivated = false;   // FEAT-UNDO
                bool beamDeactivated = false; // FEAT-UNDO
                auto trackBeamEdit = [&](bool changedItem) {
                    beamChanged |= changedItem;
                    beamActivated |= ImGui::IsItemActivated();
                    beamDeactivated |= ImGui::IsItemDeactivated();
                };
                trackBeamEdit(ImGui::ColorEdit3("Color##beam", cur.color, ImGuiColorEditFlags_Float));
                trackBeamEdit(ImGui::SliderFloat("Strength##beam", &cur.intensity, 0.0f, 4.0f));
                trackBeamEdit(ImGui::SliderFloat("Width##beam", &cur.width, 5.0f, 500.0f));
                if (!cur.fromSun)
                    trackBeamEdit(ImGui::SliderFloat("Length##beam", &cur.length, 50.0f, 5000.0f));
                trackBeamEdit(ImGui::SliderFloat("Spread##beam", &cur.spread, 0.0f, 3.0f));
                static bool s_savedSunRefused = false;
                const RdEnhanceSettings esSavedSun = ps2xEnhanceSettings();
                const float sSunL = std::sqrt(esSavedSun.sunDir[0] * esSavedSun.sunDir[0] + esSavedSun.sunDir[1] * esSavedSun.sunDir[1] + esSavedSun.sunDir[2] * esSavedSun.sunDir[2]);
                const bool sSunAbove = (sSunL > 1e-4f && (esSavedSun.sunDir[1] / sSunL) > 0.05f);
                bool bFromSun = cur.fromSun;
                if (ImGui::Checkbox("From the sun##beamSun", &bFromSun))
                {
                    if (bFromSun && !sSunAbove)
                    {
                        s_savedSunRefused = true;
                        ps2xSafeLog("[beam] fromSun refused: our sun is below the horizon\n");
                    }
                    else
                    {
                        s_savedSunRefused = false;
                        cur.fromSun = bFromSun;
                        beamChanged = true;
                    }
                }
                if (s_savedSunRefused && !sSunAbove)
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), "Our sun is below the horizon.");
                }
                if (beamActivated)
                    ps2xLampsBeginUndoGroup(); // FEAT-UNDO
                if (beamChanged)
                {
                    ps2xBeamsUpdate(snap.selectedBeam, cur);
                }
                if (beamDeactivated)
                    ps2xLampsEndUndoGroup(); // FEAT-UNDO
                ImGui::BeginDisabled(!fc.active);
                if (ImGui::Button("Move to camera##beam"))
                {
                    cur.pos[0] = fc.pos[0]; cur.pos[1] = fc.pos[1]; cur.pos[2] = fc.pos[2];
                    const float dl = std::sqrt(fc.fwd[0] * fc.fwd[0] + fc.fwd[1] * fc.fwd[1] + fc.fwd[2] * fc.fwd[2]);
                    if (dl > 1e-6f)
                    {
                        cur.dir[0] = fc.fwd[0] / dl; cur.dir[1] = fc.fwd[1] / dl; cur.dir[2] = fc.fwd[2] / dl;
                    }
                    ps2xBeamsUpdate(snap.selectedBeam, cur);
                }
                ImGui::SameLine();
                if (ImGui::Button("Edit in world##beam")) // FEAT-BEAMDRAFT
                {
                    ps2xBeamDraftStartEdit(snap.selectedBeam);
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button("Delete##beam"))
                {
                    ps2xBeamsDelete(snap.selectedBeam);
                }
            }
        }
        ImGui::PopID();
    }

    // FIX-P3
    static void drawGraphicsTab()
    {
        if (!ps2xSdlActive())
        {
            ImGui::TextUnformatted("Graphics controls need the SDL/Vulkan frontend (PS2X_FRONTEND=sdl)");
            return;
        }

        int aspect = ps2xGfxGetAspectMode();
        const char *aspectItems[] = { "4:3 original (black bars)", "Widescreen (shows more)", "16:9 (stretched)", "16:10 (stretched)", "Raw pixels (unscaled shape)" }; // FIX-WS3
        if (ImGui::Combo("Aspect", &aspect, aspectItems, IM_ARRAYSIZE(aspectItems)))
        {
            ps2xGfxSetAspectMode(aspect);
        }

        const float capValues[] = { 0.0f, 16.0f / 9.0f, 21.0f / 9.0f, 32.0f / 9.0f };
        const char *capItems[] = { "none", "16:9", "21:9", "32:9" };
        float curCap = ps2xGfxGetAspectMax();
        int capIdx = 0;
        if (curCap > 0.0f)
        {
            float bestDiff = 1e9f;
            for (int i = 1; i < 4; ++i)
            {
                float diff = std::abs(curCap - capValues[i]);
                if (diff < bestDiff)
                {
                    bestDiff = diff;
                    capIdx = i;
                }
            }
        }
        if (ImGui::Combo("Widest widescreen", &capIdx, capItems, IM_ARRAYSIZE(capItems))) // FIX-WS3
        {
            ps2xGfxSetAspectMax(capValues[capIdx]);
        }

        const float hudValues[] = { 0.0f, 21.0f / 9.0f, 16.0f / 9.0f, 4.0f / 3.0f };
        const char *hudItems[] = { "screen corners", "within 21:9", "within 16:9", "within 4:3" }; // FIX-WS3
        float curHud = ps2xGfxGetHudSafeAspect();
        int hudIdx = 0;
        if (curHud > 0.0f)
        {
            float bestDiff = 1e9f;
            for (int i = 1; i < 4; ++i)
            {
                float diff = std::abs(curHud - hudValues[i]);
                if (diff < bestDiff)
                {
                    bestDiff = diff;
                    hudIdx = i;
                }
            }
        }
        if (ImGui::Combo("HUD position", &hudIdx, hudItems, IM_ARRAYSIZE(hudItems))) // FIX-WS3
        {
            ps2xGfxSetHudSafeAspect(hudValues[hudIdx]);
        }

        int scale = rdgfx_vk::getRenderScalePercent();
        if (ImGui::SliderInt("Render scale", &scale, 25, 400, "%d%%"))
        {
            rdgfx_vk::setRenderScalePercent(scale);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("50%"))
        {
            rdgfx_vk::setRenderScalePercent(50);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("100%"))
        {
            rdgfx_vk::setRenderScalePercent(100);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("150%"))
        {
            rdgfx_vk::setRenderScalePercent(150);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("200%"))
        {
            rdgfx_vk::setRenderScalePercent(200);
        }

        bool fullscreen = ps2xSdlGetFullscreen();
        if (ImGui::Checkbox("Fullscreen (F11)", &fullscreen))
        {
            ps2xSdlSetFullscreen(fullscreen);
        }

        // FEAT-ENH1: Enhanced graphics checkbox, disabled unless rdgfx_vk::active()
        const bool vkActive = rdgfx_vk::active();
        if (!vkActive)
        {
            ImGui::BeginDisabled();
        }
        bool enhanced = ps2xEnhanceOn();
        if (ImGui::Checkbox("Enhanced graphics", &enhanced))
        {
            ps2xEnhanceSetOn(enhanced);
        }
        int debugView = ps2xEnhanceDebugView(); // FEAT-ENH2
        if (ImGui::Combo("Enhanced debug view", &debugView, "None\0Depth\0Grid\0Motion\0Scenery\0Characters\0Shadows\0Bounce light\0Relief\0Focus\0Water\0Shore\0")) // FEAT-ENH2 FEAT-FSR1 FEAT-SCN2 FEAT-SCN7 FIX-SCN16 FEAT-BOUNCE FEAT-RELIEF FEAT-DOF1 FEAT-WATER1 FEAT-WATER3b
        {
            ps2xEnhanceSetDebugView(debugView);
        }
        if (!vkActive)
        {
            ImGui::EndDisabled();
        }
        if (ps2xFreeCamEnabled()) // FEAT-FREECAM
        {
            ImGui::SeparatorText("Free camera (F2)");
            const Ps2FreeCamInfo fc = ps2xFreeCamGetInfo();
            ImGui::Text("State: %s", fc.active ? "ON" : "OFF");
            ImGui::Text("Pos: %.1f, %.1f, %.1f", fc.pos[0], fc.pos[1], fc.pos[2]);
            ImGui::Text("Speed: %.0f", fc.speed);
        }
        if (ps2xEnhanceOn()) // FEAT-ENH3
        {
            drawEnhanceProfileControls();
        }

        int framegen = ps2xFramegenSetting(); // FEAT-FSR2
        if (ImGui::Combo("Frame generation", &framegen, "Off\0FSR 3.1\0"))
        {
            ps2xFramegenSetSetting(framegen);
        }
        ImGui::Text("Frame generation: %s", ps2xFramegenStatus().c_str());
        ImGui::TextDisabled("Save to ps2x.ini and restart to change. Needs renderer = new.");

        int curPresent = ps2xSdlGetPresentMode();
        const char *presentNames[] = { "On (FIFO)", "Mailbox", "Off (Immediate)", "Relaxed" };
        const char *previewPresent = (curPresent >= 0 && curPresent < 4) ? presentNames[curPresent] : "Unknown";
        if (ImGui::BeginCombo("VSync", previewPresent))
        {
            for (int i = 0; i < 4; ++i)
            {
                bool supported = ps2xSdlPresentModeSupported(i);
                bool isSelected = (curPresent == i);
                if (!supported)
                {
                    ImGui::BeginDisabled();
                }
                if (ImGui::Selectable(presentNames[i], isSelected) && supported)
                {
                    ps2xSdlSetPresentMode(i);
                }
                if (isSelected)
                {
                    ImGui::SetItemDefaultFocus();
                }
                if (!supported)
                {
                    ImGui::EndDisabled();
                }
            }
            ImGui::EndCombo();
        }

        int winW = 0, winH = 0;
        ps2xSdlGetWindowPixelSize(&winW, &winH);
        ImGui::Text("Window pixels: %dx%d", winW, winH);

        int rtW = 0, rtH = 0;
        rdgfx::getBackbufferSize(rtW, rtH);
        ImGui::Text("Render target pixels: %dx%d", rtW, rtH);

        const char *msaaEnv = std::getenv("PS2X_MSAA");
        ImGui::Text("MSAA: %s (restart to change)", (msaaEnv && *msaaEnv) ? msaaEnv : "off");

        static double s_saveTime = -10.0;
        static bool s_saveOk = false;
        if (ImGui::Button("Save to ps2x.ini"))
        {
            s_saveOk = ps2xGfxSaveIni(rdgfx_vk::getRenderScalePercent(), ps2xSdlGetPresentMode(), ps2xSdlGetFullscreen() ? 1 : 0);
            s_saveTime = ImGui::GetTime();
        }
        if (ImGui::GetTime() - s_saveTime < 3.0)
        {
            ImGui::SameLine();
            if (s_saveOk)
            {
                ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.2f, 1.0f), "saved");
            }
            else
            {
                ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "FAILED");
            }
        }

        ImGui::TextDisabled("Aspect/cap/HUD apply to the new renderer; classic frames (intro, FMV) use a 4:3 box except 16:9/16:10/native.");
    }
#endif
}
void PS2DebugPanel::initialize()
{
#if defined(PS2X_ENABLE_DEBUG_UI) && !defined(PLATFORM_VITA)
    if (!m_initialized)
    {
        if (ps2xSdlActive()) // DBG1
        {
            m_initialized = ps2xSdlImGuiInit();
        }
        else
        {
            rlImGuiSetup(true);
            m_initialized = true;
        }
    }
#endif
}

void PS2DebugPanel::shutdown()
{
#if defined(PS2X_ENABLE_DEBUG_UI) && !defined(PLATFORM_VITA)
    if (m_initialized)
    {
        if (ps2xSdlActive()) // DBG1
        {
            ps2xSdlImGuiShutdown();
        }
        else
        {
            rlImGuiShutdown();
        }
        m_initialized = false;
    }
#endif
}

void PS2DebugPanel::draw(PS2Runtime &runtime)
{
#if defined(PS2X_ENABLE_DEBUG_UI) && !defined(PLATFORM_VITA)
    if (!m_initialized)
    {
        return;
    }

    if (ps2xSdlActive() ? g_ps2xF1Pressed.exchange(false) : IsKeyPressed(KEY_F1)) // FIX-WS3
    {
        toggleVisible();
    }

    const bool perfOn = ps2xSdlActive() && ps2xPerfHudEnabled(); // FEAT-PERFHUD
    const RdLampSnapshot hudBrushSnap = ps2xSdlActive() ? ps2xLampsSnapshot() : RdLampSnapshot{}; // FEAT-GRASS3
    const bool showOurSunHint = ps2xSdlActive() && ps2xFreeCamActive() && ps2xShowOurSun(); // FEAT-OURSUN
    const bool brushHintOn = (ps2xSdlActive() && ps2xFreeCamActive() &&
                             (hudBrushSnap.brush.active || hudBrushSnap.grassBrush.active)) || showOurSunHint; // FEAT-GRASS3 FEAT-OURSUN
    if (!m_visible && !perfOn && !brushHintOn)
    {
        return;
    }

    if (ps2xSdlActive()) // DBG1
    {
        ps2xSdlImGuiNewFrame();
    }
    else
    {
        rlImGuiBegin();
    }

    if (m_visible) // FEAT-PERFHUD: keep panel behaviour unchanged when hidden
    {
    ImGui::SetNextWindowSize(ImVec2(780.0f, 620.0f), ImGuiCond_FirstUseEver);
    // FIX-P3b
    static const bool s_panelOpen = []() {
        const char *e = std::getenv("PS2X_PANEL_OPEN");
        return e && (e[0] == '1' || std::strcmp(e, "true") == 0);
    }();
    if (s_panelOpen)
    {
        ImGui::SetNextWindowCollapsed(false, ImGuiCond_Once);
        ImGui::SetNextWindowSize(ImVec2(520, 560), ImGuiCond_Once);
    }
    if (ImGui::Begin("Runtime Debugger", &m_visible, ImGuiWindowFlags_MenuBar))
    {
        if (ImGui::BeginMenuBar())
        {
            ImGui::MenuItem("Registers", nullptr, &m_showRegisters);
            ImGui::EndMenuBar();
        }

        if (ImGui::BeginTabBar("debug-tabs"))
        {
            // FIX-P3
            if (ImGui::BeginTabItem("Graphics"))
            {
                drawGraphicsTab();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("CPU"))
            {
                drawCpuTab(runtime, m_showRegisters);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Threads"))
            {
                drawThreadsTab(runtime);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Kernel"))
            {
                drawKernelTab(runtime);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("IOP/SIF"))
            {
                drawIopTab(runtime);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("RPC History"))
            {
                drawRpcHistoryTab(runtime);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("PAD"))
            {
                drawPadTab();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("File/CD"))
            {
                drawFileCdTab(runtime);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("GS"))
            {
                drawGsTab(runtime);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("DMA/IO"))
            {
                drawIoTab(runtime);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Logs"))
            {
                drawLogsTab();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Memory"))
            {
                uint32_t bytes = m_memoryBytes;
                ImGui::InputScalar("Address", ImGuiDataType_U32, &m_memoryAddress, nullptr, nullptr, "%08X", ImGuiInputTextFlags_CharsHexadecimal);
                ImGui::InputScalar("Bytes", ImGuiDataType_U32, &bytes, nullptr, nullptr, "%u");
                m_memoryBytes = std::clamp<unsigned int>(bytes, 16u, 0x1000u);
                ImGui::SameLine();
                if (ImGui::Button("PC"))
                    m_memoryAddress = runtime.m_debugPc.load(std::memory_order_relaxed);
                ImGui::SameLine();
                if (ImGui::Button("SP"))
                    m_memoryAddress = runtime.m_debugSp.load(std::memory_order_relaxed);
                ImGui::SameLine();
                if (ImGui::Button("GP"))
                    m_memoryAddress = runtime.m_debugGp.load(std::memory_order_relaxed);
                ImGui::Separator();
                drawHexDump(runtime.memory().getRDRAM(), m_memoryAddress, m_memoryBytes);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
    } // end if (m_visible)

    if (perfOn) // FEAT-PERFHUD
    {
        RdPerfHudData ph{};
        ps2xPerfHudGet(ph);
        const ImGuiIO &io = ImGui::GetIO();
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.28f, 10.0f), ImGuiCond_Always, ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowBgAlpha(0.65f);
        constexpr ImGuiWindowFlags kHudFlags = ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                                               ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoDecoration |
                                               ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
        if (ImGui::Begin("##PerfHud", nullptr, kHudFlags))
        {
            ImGui::Text("FPS %.1f  avg %.2f ms  worst %.2f ms  1%% low %.1f",
                        ph.fps, ph.avgMs, ph.worstMs, ph.low1Fps);
            if (ps2xCadenceActive()) // PROBE-T85
            {
                uint32_t cadGame = 0, cadSlow = 0, cadHalf = 0, cadRep = 0, cadSkip = 0;
                ps2xCadenceHudGet(cadGame, cadSlow, cadHalf, cadRep, cadSkip);
                uint32_t picRep = 0, picSkip = 0; // FIX-T88
                ps2xCadencePicHudGet(picRep, picSkip); // FIX-T88
                ImGui::Text("game %u  slow %u (d2+)  half %u  rep %u  skip %u  | pic rep %u skip %u  ORDER %s",
                            cadGame, cadSlow, cadHalf, cadRep, cadSkip,
                            picRep, picSkip, ps2xRdOrderGet() ? "ON" : "OFF"); // FIX-T88
            }
            if (ph.hasGameFps)
                ImGui::Text("Game (3D) %.1f fps", ph.gameFps);
            if (ph.gpuValid)
            {
                ImGui::Text("GPU %.2f ms  fx %.2f  bloom %.2f  shadow %.2f  dof %.2f  water %.2f  fog %.2f",
                            ph.gpuFrameMs, ph.gpuFxMs, ph.gpuBloomMs, ph.gpuShadowMs, ph.gpuDofMs, ph.gpuWaterMs, ph.gpuFogMs); // FEAT-WATER2b FEAT-T8
            }
            else
            {
                ImGui::Text("GPU n/a  fx n/a  bloom n/a  shadow n/a  dof n/a  water n/a  fog n/a"); // FEAT-WATER2b FEAT-T8
            }
            if (ph.frameTimeCount > 0)
            {
                float maxMs = 33.3f;
                for (int i = 0; i < ph.frameTimeCount; ++i)
                    if (ph.frameTimesMs[i] > maxMs) maxMs = ph.frameTimesMs[i];
                ImGui::PlotLines("##ft", ph.frameTimesMs, ph.frameTimeCount, 0, nullptr, 0.0f, maxMs, ImVec2(280.0f, 40.0f));
            }
            ImGui::Text("Lamps %d  Beams %d  Fog puffs %d  Grass blades %d",
                        ph.lampCount, ph.beamCount, ph.puffCount, ph.grassBladesDrawn); // FEAT-GRASS
        }
        ImGui::End();
    }

    if (brushHintOn) // FEAT-GRASS3: bottom-left non-interactive brush hotkey hint box
    {
        const ImGuiIO &io = ImGui::GetIO();
        ImGui::SetNextWindowPos(ImVec2(10.0f, io.DisplaySize.y - 10.0f), ImGuiCond_Always, ImVec2(0.0f, 1.0f));
        ImGui::SetNextWindowBgAlpha(0.65f);
        constexpr ImGuiWindowFlags kHintFlags = ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                                                ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoDecoration |
                                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
        if (ImGui::Begin("##BrushHint", nullptr, kHintFlags))
        {
            static const char *const kShapeNames[] = {"Circle", "Square", "Rect"}; // FEAT-SHAPE
            if (hudBrushSnap.grassBrush.active)
            {
                static const char *const kNames[] = {
                    "1 Plant", "2 Taller", "3 Shorter", "4 Thicker", "5 Thinner", "6 Recolour", "7 Trim"
                };
                static const char *const kPresetNames[] = {"Tuft", "Meadow", "Tall"}; // FEAT-GRASSPRESET
                const int ti = std::clamp(hudBrushSnap.grassBrush.tool - 1, 0, 6);
                const int si = std::clamp(hudBrushSnap.grassBrush.shape, 0, 2);
                const int pi = std::clamp(hudBrushSnap.grassBrush.preset, 0, 2);
                ImGui::Text("Grass: %s  [%s]  Shape=%s(%.0f deg)  R=%.0f  D=%.0f  H=%.0f  Soft=%.2f%s%s%s%s",
                            kNames[ti], kPresetNames[pi], kShapeNames[si], hudBrushSnap.grassBrush.angle,
                            hudBrushSnap.grassBrush.radius, hudBrushSnap.grassBrush.density,
                            hudBrushSnap.grassBrush.height, hudBrushSnap.grassBrush.softEdge,
                            hudBrushSnap.grassBrush.placeOnce ? "  [Once]" : "",
                            hudBrushSnap.grassBrush.stayLevel ? "  [Level]" : "",
                            hudBrushSnap.grassBrush.noStack ? "  [NoStack]" : "",
                            hudBrushSnap.areaMode ? "  [AREA]" : "");
                if (hudBrushSnap.areaMode) // FEAT-AREA FEAT-AREA2 FEAT-COLOR FEAT-GRASSPRESET
                    ImGui::Text("Area (%zu/%u pts%s): LMB add  Backspace undo pt  Enter fill  Esc clear  V level  C match  J preset  Alt+LMB pick  Ctrl+LMB del area  P exit",
                                hudBrushSnap.areaPts.size() / 3u, kRdMaxAreaPoints,
                                hudBrushSnap.grassBrush.stayLevel ? "  Level" : "");
                else
                    ImGui::Text("LMB paint  Ctrl+LMB erase  Alt+LMB pick  1-7 tool  J preset  R shape  Shift+Whl rot  F size  Shift+F dens  [/] size  Shift+[/] soft  Ctrl+Whl size  Alt+Whl H  T once  V level  C match  N no-stack  M highlight  P area");
            }
            else if (hudBrushSnap.brush.active)
            {
                const int si = std::clamp(hudBrushSnap.brush.shape, 0, 2);
                ImGui::Text("Fog brush  Shape=%s(%.0f deg)  R=%.0f  H=%.0f (top = %.0f units above ground)  D=%.2f%s%s%s%s",
                            kShapeNames[si], hudBrushSnap.brush.angle,
                            hudBrushSnap.brush.radius, hudBrushSnap.brush.height, hudBrushSnap.brush.height * 1.5f,
                            hudBrushSnap.brush.density,
                            hudBrushSnap.brush.noStack ? "  [NoStack]" : "",
                            hudBrushSnap.highlightMist ? "  [Highlight]" : "",
                            hudBrushSnap.areaMode ? "  [AREA]" : "",
                            (hudBrushSnap.areaMode && hudBrushSnap.grassBrush.stayLevel) ? "  [Level]" : "");
                if (hudBrushSnap.areaMode) // FEAT-AREA FEAT-AREA2
                    ImGui::Text("Area (%zu/%u pts%s): LMB add  Backspace undo pt  Enter fill  Esc clear  V level  P exit",
                                hudBrushSnap.areaPts.size() / 3u, kRdMaxAreaPoints,
                                hudBrushSnap.grassBrush.stayLevel ? "  Level" : "");
                else
                    ImGui::Text("LMB paint  Ctrl+LMB erase  R shape  Shift+Whl rot  F size  Shift+F dens  [/] size  Ctrl+Whl size  Alt+Whl H  N no-stack  M highlight  P area");
            }
            if (showOurSunHint) // FEAT-OURSUN
            {
                const RdEnhanceSettings curEnh = ps2xEnhanceSettings();
                const float dl = std::sqrt(curEnh.sunDir[0] * curEnh.sunDir[0] + curEnh.sunDir[1] * curEnh.sunDir[1] + curEnh.sunDir[2] * curEnh.sunDir[2]);
                const float ny = (dl > 1e-6f) ? std::clamp(curEnh.sunDir[1] / dl, -1.0f, 1.0f) : 1.0f;
                const float hDeg = std::asin(ny) * (180.0f / 3.14159265358979323846f);
                float cDeg = (dl > 1e-6f) ? (std::atan2(curEnh.sunDir[0], curEnh.sunDir[2]) * (180.0f / 3.14159265358979323846f)) : 0.0f;
                if (cDeg < 0.0f) cDeg += 360.0f;
                ImGui::Text("Our sun: height %.0f deg, compass %.0f deg  (O hide)", hDeg, cDeg);
            }
        }
        ImGui::End();
    }

    if (ps2xSdlActive()) // DBG1
    {
        ps2xSdlImGuiEndFrame();
    }
    else
    {
        rlImGuiEnd();
    }
#else
    (void)runtime;
#endif
}
