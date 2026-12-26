// FEAT-PM2: new characters with their own body folder (mods/players/players.txt).
// The files are read once from disk; VfiArchive adds the folders, the hook below hands out their names.
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "ps2_dcall.h" // FEAT-SAV1: g_currentExecutingFunction

#include <algorithm>
#include <cmath> // GAD2
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

extern void ps2xSafeLog(const char *fmt, ...);
extern std::string ps2xGetVoiceSet(); // IsoDisc.cpp
extern const char *ps2xCurrentWho(const uint8_t *rdram); // FEAT-ITM1: dev_console.cpp
extern bool ps2xApplyWhoNow(uint8_t *rdram, const char *name); // FEAT-SAV1: dev_console.cpp

// Same type as in VfiArchive.h: {file name in the folder, contents}.
using Ps2xPlayerFiles = std::vector<std::pair<std::string, std::shared_ptr<const std::vector<uint8_t>>>>;

namespace
{
constexpr uint32_t kBodyNameFnAddr = 0x0034A7FCu;
constexpr uint32_t kBodyNameAddr = 0x00742250u;
constexpr uint32_t kBodyNameSetAddr = 0x00742240u;
constexpr uint32_t kBodyMainCharAddr = 0x00649910u;
constexpr size_t kBodyNameBytes = 32u;
constexpr uint64_t kMaxBodyFileBytes = 16ull * 1024 * 1024;

// FEAT-ITM1: the item maker, the life jacket's number and the model name the game looks up for it.
constexpr uint32_t kItemMakeAddr = 0x004D3474u;
constexpr uint32_t kItemLifeJacket = 9u;
constexpr uint32_t kJacketNameAddr = 0x006DEA38u;
constexpr char kJacketBoy[] = "itm_1up_boy";
constexpr char kJacketSpike[] = "itm_1up_spk";
constexpr char kJacketJimmy[] = "itm_1up_jim";
constexpr uint32_t kHeapPtrAddr = 0x00744DB4u;
constexpr uint32_t kHeapLow = 0x00100000u;
constexpr uint32_t kHeapHigh = 0x01FFFFFFu;
constexpr uint32_t kHeapMaxNodes = 20000u;
constexpr uint64_t kHeapUnit = 128u;

// FEAT-MOR1: "point a file slot at a folder" and the slot's layout.
constexpr uint32_t kSlotRequestAddr = 0x00255284u;
constexpr uint32_t kSlotStateOffset = 0x00u;
constexpr uint32_t kSlotDirOffset = 0x20u;
constexpr uint32_t kSlotNameOffset = 0x30u;
constexpr uint32_t kSlotNameBytes = 32u;
constexpr uint32_t kSlotLoading = 2u;
constexpr uint32_t kSlotLoaded = 3u;
constexpr char kSlotPlayerDir[] = "/player";

// FX3: "find a loaded effect by name" and the shared effect names a character's own set may repeat.
constexpr uint32_t kEffectFindAddr = 0x0015FDB0u;
constexpr uint32_t kEffectNameBytes = 32u;
constexpr uint32_t kEffectMaxNodes = 4096u;
constexpr char kSharedEffectPrefix[] = "fx_pl_com_";

// FEAT-SAV1: save slot buffers, the save screen's row and close functions, and the picture step call.
constexpr uint32_t kSavePackAddr = 0x005319A8u;
constexpr uint32_t kSaveRowAddr = 0x00530544u;
constexpr uint32_t kSaveFrameAddr = 0x002B4904u;
constexpr uint32_t kSaveFinishAddr = 0x0052F9DCu;
constexpr uint32_t kSaveFaceName = 0x006F1DB0u;
constexpr uint32_t kSaveJacketName = 0x006F2170u;
constexpr uint32_t kSaveBytes = 0x2800u;
constexpr uint32_t kSaveMagic = 0x00334753u;
constexpr uint32_t kSaveMaxPacked = 0x27E0u;
constexpr uint32_t kSaveTagOffset = 0x27F0u;
constexpr uint32_t kSaveTagMagic = 0x57334541u; // "AE3W"
constexpr uint32_t kSaveTagVersion = 1u;
constexpr uint32_t kSaveSlots = 6u;
// Ids are stored in saves: id = index + 1, never renumber.
constexpr const char *kSaveWho[] = {"kei", "yumi", "spike", "spike_ae2", "jimmy", "helga"}; // FEAT-HEL1
constexpr uint32_t kSaveWhoCount = static_cast<uint32_t>(sizeof(kSaveWho) / sizeof(kSaveWho[0]));

struct Body
{
    std::string character;
    std::string base;
    std::string newName;
    Ps2xPlayerFiles files;
    bool bad = false;
};

// FEAT-SEL1: single files of existing folders, swapped for a file of the package.
struct Replacement
{
    std::string folder;
    std::string file;
    std::shared_ptr<const std::vector<uint8_t>> data;
};

// FEAT-HEL3: a game file with these contents only while its character is chosen.
struct OwnFile
{
    std::string character;
    std::string folder;
    std::string file;
    std::shared_ptr<const std::vector<uint8_t>> data;
};

std::once_flag s_loadOnce;
std::vector<OwnFile> s_ownFiles;         // FEAT-HEL3: read only after s_loadOnce
std::vector<Replacement> s_replacements; // FEAT-SEL1: read only after s_loadOnce
std::set<std::string> s_replaced;        // FEAT-SEL1: folders with a replaced file, under s_installedMutex
std::vector<Body> s_bodies; // read only after s_loadOnce

std::mutex s_installedMutex;
std::set<std::string> s_installed; // new names whose folder the archive really has

PS2Runtime::RecompiledFunction s_origBodyName = nullptr;
std::string s_lastAnswer = "b_nrm"; // guest thread only

// FEAT-ITM1: guest thread only.
PS2Runtime::RecompiledFunction s_origItemMake = nullptr;
const char *s_lastJacket = nullptr;
bool s_jacketOddLogged = false;
uint64_t s_smallestLargestFree = UINT64_MAX;

// FEAT-MOR1: guest thread only.
PS2Runtime::RecompiledFunction s_origSlotRequest = nullptr;

// FX3: guest thread only.
PS2Runtime::RecompiledFunction s_origEffectFind = nullptr;

// FEAT-SAV1: guest thread only.
PS2Runtime::RecompiledFunction s_origSavePack = nullptr;
PS2Runtime::RecompiledFunction s_origSaveRow = nullptr;
PS2Runtime::RecompiledFunction s_origSaveFinish = nullptr;
int s_rowSlot = -1;     // slot under the cursor, -1 when empty or unknown
std::string s_rowWho;   // that slot's tag, empty when it has none

bool validName(const std::string &name)
{
    return !name.empty() && name.size() < kBodyNameBytes &&
           name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") == std::string::npos;
}

bool validFileName(const std::string &name)
{
    return !name.empty() && name != "." && name.find("..") == std::string::npos &&
           name.find_first_of("/\\:") == std::string::npos;
}

bool validPath(const std::string &path)
{
    return !path.empty() && path.front() != '/' && path.find("..") == std::string::npos &&
           path.find_first_of("\\:") == std::string::npos;
}

// Returns nullptr on success, otherwise why the file is refused.
const char *readBodyFile(const std::filesystem::path &file, uint64_t size,
                         std::shared_ptr<const std::vector<uint8_t>> &out)
{
    if (size == 0 || size > kMaxBodyFileBytes)
    {
        return "size out of range";
    }
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    if (!in)
    {
        return "cannot open the file";
    }
    if (static_cast<std::streamoff>(in.tellg()) != static_cast<std::streamoff>(size))
    {
        return "file length differs from listed size";
    }
    auto data = std::make_shared<std::vector<uint8_t>>(static_cast<size_t>(size));
    in.seekg(0, std::ios::beg);
    if (!in.read(reinterpret_cast<char *>(data->data()), static_cast<std::streamsize>(size)))
    {
        return "cannot read the file";
    }
    out = std::move(data);
    return nullptr;
}

// FEAT-UIS1: the chosen look of the user interface, empty for none (Ape Escape 3's own).
std::string chosenLook()
{
    const char *env = std::getenv("PS2X_UI_SET");
    const std::string look = env ? env : "";
    return look == "ae3" ? std::string() : look;
}

// FEAT-GAD1: the chosen gadget look, empty for none. Independent of the UI look.
std::string chosenGadgets()
{
    const char *env = std::getenv("PS2X_GADGET_SET");
    const std::string set = env ? env : "";
    return set == "ae3" ? std::string() : set;
}

// FEAT-HEL3: reads and checks the fields after `own`. Returns nullptr on success, otherwise why the line is refused.
const char *readOwnLine(std::istringstream &fields, const std::filesystem::path &dir, OwnFile &own,
                        const std::function<bool(const OwnFile &)> &listed) // FEAT-GAD1: shared with applySetLines
{
    std::string path, extra;
    uint64_t size = 0;
    fields >> own.character;
    if (!(fields >> own.folder >> own.file >> path >> size) || (fields >> extra))
        return "malformed own line";
    if (!validName(own.character))
        return "bad character name";
    if (!validPath(own.folder))
        return "unsafe folder";
    if (!validFileName(own.file))
        return "unsafe file name";
    if (!validPath(path))
        return "unsafe path";
    if (listed(own))
        return "file listed twice";
    return readBodyFile(dir / path, size, own.data);
}

bool sameOwnTarget(const OwnFile &a, const OwnFile &b) // FEAT-GAD1
{
    return a.character == b.character && a.folder == b.folder && a.file == b.file;
}

// FEAT-UIS1: an active `set` line: the plain line after the look's name, and the whole text for the log.
// FEAT-GAD1: active `gadgets` lines are kept the same way.
struct SetLine
{
    std::string inner, text;
};

// FEAT-UIS1: checks the active `set` lines like plain ones and lays them over what the plain lines gave.
// A bad one is dropped on its own. Returns how many were used.
size_t applySetLines(const std::filesystem::path &dir, const std::vector<SetLine> &lines, std::vector<Body> &bodies,
                     std::vector<Replacement> &replacements, const std::set<std::string> &badFolders)
{
    std::set<std::pair<std::string, std::string>> usedFiles, usedReplacements;
    std::set<std::pair<std::string, std::string>> usedOwn; // FEAT-GAD1: {character/folder, file}
    size_t used = 0;
    for (const SetLine &line : lines)
    {
        std::istringstream fields(line.inner);
        std::string kind, owner, fileName, path, extra;
        uint64_t size = 0;
        std::shared_ptr<const std::vector<uint8_t>> data;
        fields >> kind;
        if (kind == "own") // FEAT-GAD1: replaces the plain entry of the same target, or adds one
        {
            OwnFile own;
            const char *why = readOwnLine(fields, dir, own, [&](const OwnFile &o)
                                          { return usedOwn.count({o.character + "/" + o.folder, o.file}) != 0; });
            if (why)
            {
                ps2xSafeLog("[player] dropped line '%s': %s\n", line.text.c_str(), why);
                continue;
            }
            usedOwn.insert({own.character + "/" + own.folder, own.file});
            const auto old = std::find_if(s_ownFiles.begin(), s_ownFiles.end(),
                                          [&](const OwnFile &o) { return sameOwnTarget(o, own); });
            if (old != s_ownFiles.end())
                old->data = std::move(own.data);
            else
                s_ownFiles.push_back(std::move(own));
            ++used;
            continue;
        }
        fields >> owner;
        const bool whole = static_cast<bool>(fields >> fileName >> path >> size) && !(fields >> extra);
        const std::pair<std::string, std::string> target(owner, fileName);
        const char *why = nullptr;
        if (kind == "file")
        {
            const auto body = std::find_if(bodies.begin(), bodies.end(),
                                           [&](const Body &b) { return b.newName == owner; });
            if (!whole)
                why = "malformed file line";
            else if (body == bodies.end())
                why = "no such body";
            else if (body->bad)
                why = "its body is dropped";
            else if (!validFileName(fileName))
                why = "unsafe file name";
            else if (!validPath(path))
                why = "unsafe path";
            else if (usedFiles.count(target) != 0)
                why = "file listed twice";
            else
                why = readBodyFile(dir / path, size, data);

            if (!why)
            {
                const auto old = std::find_if(body->files.begin(), body->files.end(),
                                              [&](const auto &f) { return f.first == fileName; });
                if (old != body->files.end())
                    old->second = std::move(data);
                else
                    body->files.emplace_back(fileName, std::move(data));
                usedFiles.insert(target);
            }
        }
        else if (kind == "replace")
        {
            if (!whole)
                why = "malformed replace line";
            else if (!validPath(owner))
                why = "unsafe folder";
            else if (!validFileName(fileName))
                why = "unsafe file name";
            else if (!validPath(path))
                why = "unsafe path";
            else if (badFolders.count(owner) != 0)
                why = "the folder's replacements are dropped";
            else if (usedReplacements.count(target) != 0)
                why = "file listed twice";
            else
                why = readBodyFile(dir / path, size, data);

            if (!why)
            {
                const auto old = std::find_if(replacements.begin(), replacements.end(), [&](const Replacement &r)
                                              { return r.folder == owner && r.file == fileName; });
                if (old != replacements.end())
                    old->data = std::move(data);
                else
                    replacements.push_back(Replacement{owner, fileName, std::move(data)});
                usedReplacements.insert(target);
            }
        }
        else
        {
            why = "unknown keyword";
        }

        if (why)
        {
            ps2xSafeLog("[player] dropped line '%s': %s\n", line.text.c_str(), why);
            continue;
        }
        ++used;
    }
    return used;
}

void loadRegistry()
{
    const char *env = std::getenv("PS2X_PLAYERMODEL");
    if (env && std::strcmp(env, "0") == 0)
    {
        ps2xSafeLog("[player] off: PS2X_PLAYERMODEL=0\n");
        return;
    }

    const std::filesystem::path dir = std::filesystem::path("mods") / "players";
    const std::string look = chosenLook(); // FEAT-UIS1
    const std::string gadgets = chosenGadgets(); // FEAT-GAD1
    std::ifstream list(dir / "players.txt");
    if (!list)
    {
        if (!look.empty())
        {
            ps2xSafeLog("[player] look '%s': 0 files\n", look.c_str());
        }
        if (!gadgets.empty()) // FEAT-GAD1
        {
            ps2xSafeLog("[player] gadgets '%s': no players.txt, game's own gadgets\n", gadgets.c_str());
        }
        return;
    }

    struct FileLine
    {
        std::string newName, fileName, path;
        uint64_t size = 0;
        bool malformed = false;
        std::string text;
    };
    std::vector<Body> bodies;
    std::vector<FileLine> fileLines;
    std::vector<Replacement> replacements; // FEAT-SEL1
    std::set<std::string> badFolders;      // FEAT-SEL1
    std::vector<SetLine> setLines;         // FEAT-UIS1: those of the chosen look
    std::vector<SetLine> gadgetLines;      // FEAT-GAD1: those of the chosen gadget look

    std::string line;
    while (std::getline(list, line))
    {
        const size_t start = line.find_first_not_of(" \t\r");
        if (start == std::string::npos || line[start] == '#')
        {
            continue;
        }

        std::istringstream fields(line);
        std::string kind, extra;
        fields >> kind;
        if (kind == "set" || kind == "gadgets") // FEAT-UIS1 / FEAT-GAD1: <kind> <name> <file, replace or own line>
        {
            const std::string &chosen = kind == "set" ? look : gadgets;
            std::string name, inner;
            fields >> name;
            if (validName(chosen) && name == chosen)
            {
                std::getline(fields, inner);
                (kind == "set" ? setLines : gadgetLines).push_back(SetLine{std::move(inner), line});
            }
        }
        else if (kind == "body")
        {
            Body body;
            if (!(fields >> body.character >> body.base >> body.newName) || (fields >> extra) ||
                !validName(body.character) || !validName(body.base) || !validName(body.newName))
            {
                ps2xSafeLog("[player] dropped line '%s': malformed body line\n", line.c_str());
                continue;
            }
            if (body.newName == body.base)
            {
                ps2xSafeLog("[player] dropped body '%s': same name as the base\n", body.newName.c_str());
                continue;
            }
            const bool duplicate = std::any_of(bodies.begin(), bodies.end(),
                                               [&](const Body &b) { return b.newName == body.newName; });
            if (duplicate)
            {
                ps2xSafeLog("[player] dropped line '%s': duplicate new name\n", line.c_str());
                continue;
            }
            bodies.push_back(std::move(body));
        }
        else if (kind == "file")
        {
            FileLine file;
            file.text = line;
            fields >> file.newName;
            file.malformed = !(fields >> file.fileName >> file.path >> file.size) || (fields >> extra);
            fileLines.push_back(std::move(file));
        }
        else if (kind == "replace") // FEAT-SEL1: replace <folder> <file> <path> <size>
        {
            Replacement rep;
            std::string path;
            uint64_t size = 0;
            const char *why = nullptr;
            fields >> rep.folder;
            if (!(fields >> rep.file >> path >> size) || (fields >> extra))
            {
                why = "malformed replace line";
            }
            else if (!validPath(rep.folder))
            {
                why = "unsafe folder";
            }
            else if (!validFileName(rep.file))
            {
                why = "unsafe file name";
            }
            else if (!validPath(path))
            {
                why = "unsafe path";
            }
            else if (std::any_of(replacements.begin(), replacements.end(), [&](const Replacement &r)
                                 { return r.folder == rep.folder && r.file == rep.file; }))
            {
                why = "file listed twice";
            }
            else
            {
                why = readBodyFile(dir / path, size, rep.data);
            }

            if (why)
            {
                badFolders.insert(rep.folder);
                ps2xSafeLog("[player] dropped replacements of '%s': %s (line '%s')\n",
                            rep.folder.c_str(), why, line.c_str());
                continue;
            }
            replacements.push_back(std::move(rep));
        }
        else if (kind == "own") // FEAT-HEL3: own <character> <folder> <file> <path> <size>
        {
            OwnFile own;
            const char *why = readOwnLine(fields, dir, own, [&](const OwnFile &entry) // FEAT-GAD1
                                          { return std::any_of(s_ownFiles.begin(), s_ownFiles.end(), [&](const OwnFile &o)
                                                               { return sameOwnTarget(o, entry); }); });

            if (why)
            {
                ps2xSafeLog("[player] dropped own file of '%s': %s (line '%s')\n",
                            own.character.c_str(), why, line.c_str());
                continue;
            }
            s_ownFiles.push_back(std::move(own));
        }
        else
        {
            ps2xSafeLog("[player] dropped line '%s': unknown keyword\n", line.c_str());
        }
    }

    for (const FileLine &file : fileLines)
    {
        const auto body = std::find_if(bodies.begin(), bodies.end(),
                                       [&](const Body &b) { return b.newName == file.newName; });
        if (body == bodies.end())
        {
            ps2xSafeLog("[player] dropped line '%s': no such body\n", file.text.c_str());
            continue;
        }
        if (body->bad)
        {
            continue;
        }

        const char *why = nullptr;
        std::shared_ptr<const std::vector<uint8_t>> data;
        if (file.malformed)
        {
            why = "malformed file line";
        }
        else if (!validFileName(file.fileName))
        {
            why = "unsafe file name";
        }
        else if (!validPath(file.path))
        {
            why = "unsafe path";
        }
        else if (std::any_of(body->files.begin(), body->files.end(),
                             [&](const auto &f) { return f.first == file.fileName; }))
        {
            why = "file listed twice";
        }
        else
        {
            why = readBodyFile(dir / file.path, file.size, data);
        }

        if (why)
        {
            body->bad = true;
            ps2xSafeLog("[player] dropped body '%s': %s (line '%s')\n",
                        body->newName.c_str(), why, file.text.c_str());
            continue;
        }
        body->files.emplace_back(file.fileName, std::move(data));
    }

    // FEAT-UIS1
    const size_t lookFiles = applySetLines(dir, setLines, bodies, replacements, badFolders);
    if (!look.empty())
    {
        ps2xSafeLog("[player] look '%s': %zu files\n", look.c_str(), lookFiles);
    }

    // FEAT-GAD1: after the `set` lines, so a `gadgets` line wins for the same target.
    const size_t gadgetFiles = applySetLines(dir, gadgetLines, bodies, replacements, badFolders);
    if (!gadgets.empty())
    {
        if (gadgetLines.empty())
            ps2xSafeLog("[player] gadgets '%s': no lines for it, game's own gadgets\n", gadgets.c_str());
        else
            ps2xSafeLog("[player] gadgets '%s': %zu files\n", gadgets.c_str(), gadgetFiles);
    }

    for (Body &body : bodies)
    {
        if (body.bad)
        {
            continue;
        }
        if (body.files.empty())
        {
            ps2xSafeLog("[player] dropped body '%s': no files listed\n", body.newName.c_str());
            continue;
        }
        ps2xSafeLog("[player] registered body '%s' for '%s' (base '%s', %zu files)\n",
                    body.newName.c_str(), body.character.c_str(), body.base.c_str(), body.files.size());
        s_bodies.push_back(std::move(body));
    }

    for (Replacement &rep : replacements) // FEAT-SEL1
    {
        if (badFolders.count(rep.folder) == 0)
        {
            s_replacements.push_back(std::move(rep));
        }
    }
}

const std::vector<Body> &registeredBodies()
{
    std::call_once(s_loadOnce, loadRegistry);
    return s_bodies;
}
} // namespace

void ps2xPlayerBodiesVisit(const std::function<void(const std::string &base, const std::string &newName,
                                                    const Ps2xPlayerFiles &files)> &visit)
{
    for (const Body &body : registeredBodies())
    {
        visit(body.base, body.newName, body.files);
    }
}

void ps2xPlayerBodyInstalled(const std::string &newName)
{
    std::lock_guard<std::mutex> lock(s_installedMutex);
    s_installed.insert(newName);
}

// FEAT-SEL1
void ps2xPlayerReplacementsVisit(const std::function<void(const std::string &folder, const std::string &file,
                                                          const std::shared_ptr<const std::vector<uint8_t>> &data)> &visit)
{
    registeredBodies(); // reads players.txt once
    const char *env = std::getenv("PS2X_SELECTROOM");
    const bool roomOff = env && std::strcmp(env, "0") == 0;
    for (const Replacement &rep : s_replacements)
    {
        // With the room off its menu files stay the disc's.
        if (roomOff && rep.folder == "etc/charselect")
        {
            continue;
        }
        visit(rep.folder, rep.file, rep.data);
    }
}

void ps2xReplacementApplied(const std::string &folder) // FEAT-SEL1
{
    std::lock_guard<std::mutex> lock(s_installedMutex);
    s_replaced.insert(folder);
}

bool ps2xReplacementInstalled(const std::string &folder) // FEAT-SEL1
{
    std::lock_guard<std::mutex> lock(s_installedMutex);
    return s_replaced.count(folder) != 0;
}

// FEAT-HEL3
void ps2xPlayerOwnFilesVisit(const std::function<void(const std::string &character, const std::string &folder,
                                                      const std::string &file,
                                                      const std::shared_ptr<const std::vector<uint8_t>> &data)> &visit)
{
    registeredBodies(); // reads players.txt once
    for (const OwnFile &own : s_ownFiles)
    {
        visit(own.character, own.folder, own.file, own.data);
    }
}

bool ps2xVoiceSetIs(const std::string &character) // FEAT-HEL3: is this character the chosen one
{
    const std::string set = ps2xGetVoiceSet();
    return set == character || set.rfind(character + "_", 0) == 0;
}

std::string ps2xPlayerBody(const std::string &base)
{
    for (const Body &body : registeredBodies())
    {
        if (body.base == base && ps2xVoiceSetIs(body.character))
        {
            return body.newName;
        }
    }
    return std::string();
}

namespace
{
void bodyNameHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    uint32_t mainChar = 0;
    std::memcpy(&mainChar, rdram + kBodyMainCharAddr, sizeof(mainChar));
    if (ctx->pc != kBodyNameFnAddr || mainChar > 1u)
    {
        s_origBodyName(rdram, ctx, runtime);
        return;
    }

    const char *base = mainChar == 1u ? "g_nrm" : "b_nrm"; // FEAT-HEL1
    std::string name = ps2xPlayerBody(base);
    if (!name.empty())
    {
        std::lock_guard<std::mutex> lock(s_installedMutex);
        if (s_installed.count(name) == 0)
        {
            name.clear();
        }
    }

    const std::string answer = name.empty() ? std::string(base) : name;
    if (answer != s_lastAnswer)
    {
        s_lastAnswer = answer;
        ps2xSafeLog("[player] body '%s' for set '%s'\n", answer.c_str(), ps2xGetVoiceSet().c_str());
    }

    if (name.empty())
    {
        s_origBodyName(rdram, ctx, runtime);
        return;
    }

    char padded[kBodyNameBytes]{};
    std::memcpy(padded, name.data(), name.size()); // validName keeps it below 32
    std::memcpy(rdram + kBodyNameAddr, padded, sizeof(padded));
    rdram[kBodyNameSetAddr] = 1u;
    SET_GPR_S32(ctx, 2, static_cast<int32_t>(kBodyNameAddr));
    ctx->pc = GPR_U32(ctx, 31);
}

// FEAT-ITM1: a word of the game's heap list; false when the pointer is outside it.
bool readHeapWord(const uint8_t *rdram, uint32_t addr, uint32_t &out)
{
    if (addr < kHeapLow || addr > kHeapHigh - 3u)
    {
        return false;
    }
    std::memcpy(&out, rdram + addr, sizeof(out));
    return true;
}

// FEAT-ITM1: read only. Logs when the largest free block reaches a new low by 64 KB or more.
void logLargestFreeBlock(const uint8_t *rdram)
{
    uint32_t head = 0u, node = 0u;
    std::memcpy(&head, rdram + kHeapPtrAddr, sizeof(head));
    if (!readHeapWord(rdram, head, node))
    {
        return;
    }
    uint64_t largest = 0u;
    for (uint32_t steps = 0u; node != head; ++steps)
    {
        uint32_t next = 0u, units = 0u;
        // A walk that cannot be finished gives no figure.
        if (steps >= kHeapMaxNodes || !readHeapWord(rdram, node, next) || !readHeapWord(rdram, node + 8u, units))
        {
            return;
        }
        largest = std::max(largest, static_cast<uint64_t>(units) * kHeapUnit);
        node = next;
    }
    if (s_smallestLargestFree == UINT64_MAX || largest + 64u * 1024u <= s_smallestLargestFree)
    {
        s_smallestLargestFree = largest;
        ps2xSafeLog("[item] memory: largest free block %llu KB\n", static_cast<unsigned long long>(largest / 1024u));
    }
}

// FEAT-ITM1: puts the current character's jacket model name in place before the item maker looks it up.
void setJacketName(uint8_t *rdram)
{
    uint8_t *at = rdram + kJacketNameAddr;
    if (std::memcmp(at, kJacketBoy, sizeof(kJacketBoy)) != 0 &&
        std::memcmp(at, kJacketSpike, sizeof(kJacketSpike)) != 0 &&
        std::memcmp(at, kJacketJimmy, sizeof(kJacketJimmy)) != 0)
    {
        if (!s_jacketOddLogged)
        {
            s_jacketOddLogged = true;
            ps2xSafeLog("[item] life jacket name is not as expected, left alone\n");
        }
        return;
    }

    const char *name = kJacketBoy;
    const char *who = ps2xCurrentWho(rdram);
    if (who && ps2xReplacementInstalled("static/character.pck.sz"))
    {
        if (std::strcmp(who, "spike") == 0 || std::strcmp(who, "spike_ae2") == 0)
        {
            name = kJacketSpike;
        }
        else if (std::strcmp(who, "jimmy") == 0)
        {
            name = kJacketJimmy;
        }
    }
    std::memcpy(at, name, sizeof(kJacketBoy) - 1u);
    if (name != s_lastJacket)
    {
        s_lastJacket = name;
        ps2xSafeLog("[item] life jacket '%s'\n", name);
    }
}

void itemMakeHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (ctx->pc == kItemMakeAddr && GPR_U32(ctx, 5) == kItemLifeJacket)
    {
        setJacketName(rdram);
        logLargestFreeBlock(rdram);
    }
    s_origItemMake(rdram, ctx, runtime);
}

// FEAT-SAV1: rdram offset of a guest block, or false when it does not lie in main memory.
bool saveRange(uint32_t addr, uint32_t size, uint32_t &out)
{
    out = addr & 0x1FFFFFFFu;
    return out >= kHeapLow && out <= kHeapHigh && size <= kHeapHigh + 1u - out;
}

bool saveWord(const uint8_t *rdram, uint32_t addr, uint32_t &out)
{
    uint32_t at = 0u;
    if (!saveRange(addr, 4u, at))
    {
        return false;
    }
    std::memcpy(&out, rdram + at, sizeof(out));
    return true;
}

// FEAT-MOR1: the chosen character whose own files lie in this folder, empty when the folder is the shared one.
std::string ownerOfFolder(const std::string &folder)
{
    std::string owner;
    for (const OwnFile &own : s_ownFiles)
    {
        if (own.folder == folder && own.character.size() > owner.size() && ps2xVoiceSetIs(own.character))
        {
            owner = own.character;
        }
    }
    return owner;
}

// FEAT-MOR1: the game keeps a file slot's files when asked for the folder name it already holds, although `own`
// lines give each character other files under that name. Forgetting the name makes the game release and reload.
void slotRequestHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (ctx->pc == kSlotRequestAddr)
    {
        uint32_t slot = 0u, state = 0u, dir = 0u;
        uint32_t slotAt = 0u, dirAt = 0u, wantedAt = 0u;
        if (saveWord(rdram, GPR_U32(ctx, 4), slot) && saveRange(slot, kSlotNameOffset + kSlotNameBytes, slotAt) &&
            saveWord(rdram, slot + kSlotStateOffset, state) && saveWord(rdram, slot + kSlotDirOffset, dir) &&
            saveRange(dir, sizeof(kSlotPlayerDir), dirAt) &&
            std::memcmp(rdram + dirAt, kSlotPlayerDir, sizeof(kSlotPlayerDir)) == 0 &&
            saveRange(GPR_U32(ctx, 5), kSlotNameBytes, wantedAt) && rdram[wantedAt] != 0u)
        {
            const char *wanted = reinterpret_cast<const char *>(rdram + wantedAt);
            const std::string name(wanted, std::find(wanted, wanted + kSlotNameBytes, '\0'));
            const std::string owner = ownerOfFolder("player/" + name);
            // Slot address -> owner of its last request. Guest thread only.
            static std::map<uint32_t, std::string> lastOwner;
            const auto last = lastOwner.find(slot);
            uint8_t *held = rdram + slotAt + kSlotNameOffset;
            if ((state == kSlotLoading || state == kSlotLoaded) &&
                std::memcmp(held, wanted, kSlotNameBytes) == 0 && last != lastOwner.end() && last->second != owner)
            {
                ps2xSafeLog("[player] morph '%s' reloaded: files of '%s' -> '%s'\n", name.c_str(),
                            last->second.empty() ? "shared" : last->second.c_str(),
                            owner.empty() ? "shared" : owner.c_str());
                std::memset(held, 0, kSlotNameBytes);
            }
            lastOwner[slot] = owner;
        }
    }
    s_origSlotRequest(rdram, ctx, runtime);
}

// Reflected CRC-32 without the final inversion, as the game stores it.
uint32_t saveChecksum(const uint8_t *data, size_t size)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; ++i)
    {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit)
        {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return crc;
}

// Runs a hooked original until it is back at its caller (same loop as char_select.cpp).
bool runOriginal(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, PS2Runtime::RecompiledFunction first,
                 uint32_t entry)
{
    const uint32_t ra = GPR_U32(ctx, 31);
    const uint32_t savedExecFn = g_currentExecutingFunction;
    ctx->pc = entry;
    g_currentExecutingFunction = entry;
    first(rdram, ctx, runtime);
    if (ctx->pc == entry)
    {
        ctx->pc = ra;
    }
    uint32_t steps = 0;
    while (ctx->pc != ra && ctx->pc != 0u && !runtime->isStopRequested() && steps < 200000u)
    {
        const uint32_t pc = ctx->pc;
        if (!runtime->hasFunction(pc))
        {
            break;
        }
        auto fn = runtime->lookupFunction(pc);
        if (!fn)
        {
            break;
        }
        ++steps;
        g_currentExecutingFunction = pc;
        fn(rdram, ctx, runtime);
    }
    g_currentExecutingFunction = savedExecFn;
    return ctx->pc == ra;
}

// Picture step of a named part of a layout; scratch stack below sp, the context is restored afterwards.
void setPictureStep(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t layout, uint32_t name,
                    float step)
{
    if (!runtime->hasFunction(kSaveFrameAddr))
    {
        return;
    }
    auto fn = runtime->lookupFunction(kSaveFrameAddr);
    if (!fn)
    {
        return;
    }
    const R5900Context saved = *ctx;
    const uint32_t sp = (GPR_U32(ctx, 29) - 0x200u) & ~0xFu;
    SET_GPR_S32(ctx, 29, static_cast<int32_t>(sp));
    SET_GPR_S32(ctx, 4, static_cast<int32_t>(layout));
    SET_GPR_S32(ctx, 5, static_cast<int32_t>(name));
    ctx->f[12] = step;
    runOriginal(rdram, ctx, runtime, fn, kSaveFrameAddr);
    *ctx = saved;
}

void savePackHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (ctx->pc != kSavePackAddr)
    {
        s_origSavePack(rdram, ctx, runtime);
        return;
    }
    const uint32_t buffer = GPR_U32(ctx, 4);
    const uint32_t data = GPR_U32(ctx, 5);
    if (!runOriginal(rdram, ctx, runtime, s_origSavePack, kSavePackAddr))
    {
        ps2xSafeLog("[save] not tagged: pack did not return\n");
        return;
    }
    uint32_t at = 0u, used = 0u, packed = 0u;
    if (data == 0u || !saveRange(buffer, kSaveBytes, at))
    {
        return;
    }
    std::memcpy(&used, rdram + at + 8u, sizeof(used));
    std::memcpy(&packed, rdram + at + 0xCu, sizeof(packed));
    const char *who = ps2xCurrentWho(rdram);
    if (used == 0u || packed > kSaveMaxPacked || !who)
    {
        return;
    }
    for (uint32_t i = 0; i < kSaveWhoCount; ++i)
    {
        if (std::strcmp(who, kSaveWho[i]) != 0)
        {
            continue;
        }
        const uint32_t tag[4] = {kSaveTagMagic, kSaveTagVersion, i + 1u, 0u};
        std::memcpy(rdram + at + kSaveTagOffset, tag, sizeof(tag));
        const uint32_t crc = saveChecksum(rdram + at + 4u, kSaveBytes - 4u);
        std::memcpy(rdram + at, &crc, sizeof(crc));
        ps2xSafeLog("[save] tagged '%s'\n", who);
        return;
    }
}

// Remembers the slot under the cursor and shows the face and jacket of its tag.
void showRowCharacter(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t obj)
{
    s_rowSlot = -1;
    s_rowWho.clear();

    uint32_t slot = 0u, list = 0u, buffer = 0u, at = 0u;
    if (!saveWord(rdram, obj + 0x70u, slot) || slot >= kSaveSlots || !saveWord(rdram, obj + 4u, list) ||
        list == 0u || !saveWord(rdram, list + slot * 0x10u + 0x48u, buffer) || !saveRange(buffer, kSaveBytes, at))
    {
        return;
    }
    uint32_t magic = 0u, used = 0u, tag[3]{};
    std::memcpy(&magic, rdram + at + 4u, sizeof(magic));
    std::memcpy(&used, rdram + at + 8u, sizeof(used));
    if (magic != kSaveMagic || used == 0u)
    {
        return;
    }
    s_rowSlot = static_cast<int>(slot);
    std::memcpy(tag, rdram + at + kSaveTagOffset, sizeof(tag));
    const uint32_t id = tag[2];
    if (tag[0] != kSaveTagMagic || tag[1] != kSaveTagVersion || id == 0u || id > kSaveWhoCount)
    {
        return;
    }
    s_rowWho = kSaveWho[id - 1u];

    // Steps: 2 = Spike, 3 = Jimmy. The others keep what the game set.
    if (id < 3u || id == 6u || !ps2xReplacementInstalled("etc/memorycard/ui.pck.sz")) // FEAT-HEL1: 6 = Helga
    {
        return;
    }
    const float step = id == 5u ? 3.0f : 2.0f;
    uint32_t face = 0u, jacket = 0u;
    if (saveWord(rdram, obj + 0xCu, face) && face != 0u)
    {
        setPictureStep(rdram, ctx, runtime, face, kSaveFaceName, step);
    }
    if (saveWord(rdram, obj + 0x10u, jacket) && jacket != 0u)
    {
        setPictureStep(rdram, ctx, runtime, jacket, kSaveJacketName, step);
    }
}

void saveRowHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (ctx->pc != kSaveRowAddr)
    {
        s_origSaveRow(rdram, ctx, runtime);
        return;
    }
    const uint32_t obj = GPR_U32(ctx, 4);
    if (runOriginal(rdram, ctx, runtime, s_origSaveRow, kSaveRowAddr))
    {
        showRowCharacter(rdram, ctx, runtime, obj);
    }
}

void saveFinishHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (ctx->pc != kSaveFinishAddr)
    {
        s_origSaveFinish(rdram, ctx, runtime);
        return;
    }
    // Read before the original closes the screen.
    const uint32_t card = GPR_U32(ctx, 4);
    uint32_t open = 0u, flagAddr = 0u, flagAt = 0u;
    const bool loaded = card != 0u && saveWord(rdram, card + 0x10u, open) && open != 0u &&
                        saveWord(rdram, card + 0x34u, flagAddr) && flagAddr != 0u &&
                        saveRange(flagAddr, 1u, flagAt) && rdram[flagAt] != 0u;

    const bool returned = runOriginal(rdram, ctx, runtime, s_origSaveFinish, kSaveFinishAddr);
    if (returned && loaded)
    {
        uint32_t mc = 0u;
        std::memcpy(&mc, rdram + kBodyMainCharAddr, sizeof(mc));
        std::string who = s_rowWho;
        if (who.empty() || (who == "yumi" || who == "helga") != (mc == 1u)) // FEAT-HEL1
        {
            who = mc == 1u ? "yumi" : "kei";
        }
        const bool applied = ps2xApplyWhoNow(rdram, who.c_str());
        ps2xSafeLog("[save] loaded slot %d tag '%s' -> '%s'%s\n", s_rowSlot,
                    s_rowWho.empty() ? "none" : s_rowWho.c_str(), who.c_str(), applied ? "" : " (not applied)");
    }
    else if (!returned)
    {
        ps2xSafeLog("[save] close did not return, character left as is\n");
    }
    s_rowSlot = -1;
    s_rowWho.clear();
}

bool installSaveHook(PS2Runtime &rt, uint32_t addr, PS2Runtime::RecompiledFunction &orig,
                     PS2Runtime::RecompiledFunction hook)
{
    orig = rt.hasFunction(addr) ? rt.lookupFunction(addr) : nullptr;
    if (!orig || !rt.replaceFunction(addr, hook))
    {
        ps2xSafeLog("[save] not installed: hook 0x%x failed\n", addr);
        return false;
    }
    return true;
}

void installSaveHooks(PS2Runtime &rt)
{
    const char *env = std::getenv("PS2X_SAVE_WHO");
    if (env && std::strcmp(env, "0") == 0)
    {
        ps2xSafeLog("[save] off: PS2X_SAVE_WHO=0\n");
        return;
    }
    const bool pack = installSaveHook(rt, kSavePackAddr, s_origSavePack, &savePackHook);
    const bool row = installSaveHook(rt, kSaveRowAddr, s_origSaveRow, &saveRowHook);
    const bool finish = installSaveHook(rt, kSaveFinishAddr, s_origSaveFinish, &saveFinishHook);
    if (pack && row && finish)
    {
        ps2xSafeLog("[save] install ok\n");
    }
}

void installMorphOwnerHook(PS2Runtime &rt) // FEAT-MOR1
{
    const char *env = std::getenv("PS2X_MORPH_OWNER");
    if (env && std::strcmp(env, "0") == 0)
    {
        ps2xSafeLog("[player] morph owner check off: PS2X_MORPH_OWNER=0\n");
        return;
    }
    s_origSlotRequest = rt.hasFunction(kSlotRequestAddr) ? rt.lookupFunction(kSlotRequestAddr) : nullptr;
    if (!s_origSlotRequest || !rt.replaceFunction(kSlotRequestAddr, &slotRequestHook))
    {
        ps2xSafeLog("[player] morph owner check not installed\n");
        return;
    }
    ps2xSafeLog("[player] morph owner check ok\n");
}

// FX3: the game returns the first effect of a name. A character's folder loads after the shared set, so for the
// shared names search backwards and return the last one. false = leave the lookup to the game.
bool findLastEffect(const uint8_t *rdram, uint32_t owner, uint32_t nameAddr, uint32_t &result)
{
    uint32_t nameAt = 0u;
    if (!saveRange(nameAddr, kEffectNameBytes, nameAt) ||
        std::memcmp(rdram + nameAt, kSharedEffectPrefix, sizeof(kSharedEffectPrefix) - 1u) != 0)
    {
        return false;
    }
    uint32_t manager = 0u, head = 0u, node = 0u;
    if (!saveWord(rdram, owner, manager) || manager == 0u || !saveWord(rdram, manager + 8u, head) || head == 0u ||
        !saveWord(rdram, head + 4u, node))
    {
        return false;
    }
    result = 0u;
    bool earlier = false; // another effect of this name lies before the one returned
    for (uint32_t i = 0u; node != head; ++i)
    {
        uint32_t effect = 0u;
        if (i >= kEffectMaxNodes || node == 0u || !saveWord(rdram, node + 8u, effect))
        {
            return false;
        }
        uint32_t effectAt = 0u;
        if (effect != 0u)
        {
            if (!saveRange(effect, kEffectNameBytes, effectAt))
            {
                return false;
            }
            if (std::memcmp(rdram + effectAt, rdram + nameAt, kEffectNameBytes) == 0)
            {
                if (result != 0u)
                {
                    earlier = true;
                    break;
                }
                result = effect;
            }
        }
        if (!saveWord(rdram, node + 4u, node))
        {
            return false;
        }
    }
    if (earlier)
    {
        static std::set<std::string> logged; // guest thread only
        const char *text = reinterpret_cast<const char *>(rdram + nameAt);
        const std::string name(text, std::find(text, text + kEffectNameBytes, '\0'));
        if (logged.insert(name).second)
        {
            ps2xSafeLog("[player] own effect '%s'\n", name.c_str());
        }
    }
    return true;
}

void effectFindHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    uint32_t effect = 0u;
    if (ctx->pc != kEffectFindAddr || !findLastEffect(rdram, GPR_U32(ctx, 4), GPR_U32(ctx, 5), effect))
    {
        s_origEffectFind(rdram, ctx, runtime);
        return;
    }
    SET_GPR_S32(ctx, 2, static_cast<int32_t>(effect));
    ctx->pc = GPR_U32(ctx, 31);
}

void installEffectFindHook(PS2Runtime &rt) // FX3
{
    const char *env = std::getenv("PS2X_OWN_EFFECTS");
    if (env && std::strcmp(env, "0") == 0)
    {
        ps2xSafeLog("[player] own effects off: PS2X_OWN_EFFECTS=0\n");
        return;
    }
    s_origEffectFind = rt.hasFunction(kEffectFindAddr) ? rt.lookupFunction(kEffectFindAddr) : nullptr;
    if (!s_origEffectFind || !rt.replaceFunction(kEffectFindAddr, &effectFindHook))
    {
        ps2xSafeLog("[player] own effects not installed: hook 0x%x failed\n", kEffectFindAddr);
        return;
    }
    ps2xSafeLog("[player] own effects install ok\n");
}

// GAD2/GAD3: the PS1 flyer is one piece, so the held size (0.2) makes it tiny. Only the function that places it sees
// size 1.0; the game's own value is put back afterwards.
constexpr uint32_t kFlyerPlaceAddr = 0x00333F84u;
constexpr uint32_t kFlyerSizeOffset = 0x9Cu;
constexpr uint32_t kFlyerVecOffset = 0xB0u;
PS2Runtime::RecompiledFunction s_origFlyerPlace = nullptr;

struct FlyerSizeRestore // puts the size back exactly once, however the original is left
{
    uint8_t *sizeAt;
    uint8_t *vecAt;
    float size;
    ~FlyerSizeRestore()
    {
        const float vec[4] = {size, 1.95f * size, size, 0.0f};
        std::memcpy(sizeAt, &size, sizeof(size));
        std::memcpy(vecAt, vec, sizeof(vec));
    }
};

// GAD3: the model holds two shapes, the held flyer on the propeller joint P (9 or 14) and the spinning blades on its
// parent Q (7 or 10). One is shown, the other shrunk to nothing. Every value written is absolute.
void showFlyerLook(uint8_t *rdram, uint32_t self, float t)
{
    uint32_t owner = 0u, model = 0u, skel = 0u, joints = 0u, dirtyAt = 0u;
    if (!saveWord(rdram, self + 4u, owner) || owner == 0u || !saveWord(rdram, owner, model) || model == 0u ||
        !saveWord(rdram, model + 0xFCu, skel) || skel == 0u || !saveWord(rdram, skel + 0x68u, joints) ||
        joints == 0u || !saveRange(skel + 8u, 4u, dirtyAt))
    {
        return;
    }
    struct Propeller
    {
        uint32_t joint;
        uint32_t parent;
        float rest;
    };
    constexpr float kGone = 0.002f;     // scale of the hidden shape
    constexpr float kParentHeight = 4.0f; // rest height of Q
    for (const Propeller &prop : {Propeller{9u, 7u, 0.87f}, Propeller{14u, 10u, 0.75f}})
    {
        uint32_t at = 0u, parentAt = 0u;
        if (!saveRange(joints + prop.joint * 64u, 64u, at) || !saveRange(joints + prop.parent * 64u, 64u, parentAt))
        {
            continue;
        }
        float mat[16];
        std::memcpy(mat, rdram + at, sizeof(mat));
        const float row0 = std::sqrt(mat[0] * mat[0] + mat[1] * mat[1] + mat[2] * mat[2]);
        const float row1 = std::sqrt(mat[4] * mat[4] + mat[5] * mat[5] + mat[6] * mat[6]);
        // Written so that a NaN fails the test.
        if (!(std::fabs(row0 - 0.7f) < 0.01f && std::fabs(row1 - 1.0f) < 0.01f && std::fabs(mat[12]) < 0.05f &&
              std::fabs(mat[14]) < 0.05f))
        {
            continue;
        }
        const bool spinning = t > 0.25f;
        float own[16] = {kGone, 0.0f, 0.0f, 0.0f, 0.0f, kGone, 0.0f, 0.0f,
                         0.0f, 0.0f, kGone, 0.0f, 0.0f, prop.rest, 0.0f, 1.0f};
        float parent[16] = {kGone, 0.0f, 0.0f, 0.0f, 0.0f, kGone, 0.0f, 0.0f,
                            0.0f, 0.0f, kGone, 0.0f, 0.0f, kParentHeight, 0.0f, 1.0f};
        if (spinning)
        {
            uint32_t spinAt = 0u;
            float spin = 0.0f;
            if (saveRange(self + 0x90u, 4u, spinAt))
            {
                std::memcpy(&spin, rdram + spinAt, sizeof(spin));
            }
            const float angle = std::isfinite(spin) ? 2.5f * spin : 0.0f;
            const float c = std::cos(angle), s = std::sin(angle);
            const float turn[12] = {c, 0.0f, s, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, -s, 0.0f, c, 0.0f};
            std::memcpy(parent, turn, sizeof(turn));
        }
        else
        {
            // Q shrinks everything below it, so P is enlarged by the same amount and stays as it was.
            for (uint32_t i = 0u; i < 12u; ++i)
            {
                own[i] = (i % 4u == 3u) ? 0.0f : mat[i] / kGone;
            }
            own[13] = prop.rest / kGone;
        }
        std::memcpy(rdram + at, own, sizeof(own));
        std::memcpy(rdram + parentAt, parent, sizeof(parent));
        const uint32_t zero = 0u; // as 0x0023CF80: joint positions are worked out again when next needed
        std::memcpy(rdram + dirtyAt, &zero, sizeof(zero));
        static bool logged[2] = {false, false}; // guest thread only
        if (!logged[spinning])
        {
            logged[spinning] = true;
            ps2xSafeLog("[player] flyer look: %s, joint %u/%u\n", spinning ? "spinning" : "held", prop.joint,
                        prop.parent);
        }
        return;
    }
    static bool missed = false; // guest thread only
    if (!missed)
    {
        missed = true;
        ps2xSafeLog("[player] flyer look: no propeller joint fits, left as is\n");
    }
}

void flyerPlaceHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t self = GPR_U32(ctx, 4);
    uint32_t sizeAt = 0u, vecAt = 0u;
    float size = 0.0f;
    if (ctx->pc != kFlyerPlaceAddr || !saveRange(self + kFlyerSizeOffset, 4u, sizeAt) ||
        !saveRange(self + kFlyerVecOffset, 16u, vecAt))
    {
        s_origFlyerPlace(rdram, ctx, runtime);
        return;
    }
    std::memcpy(&size, rdram + sizeAt, sizeof(size));
    if (!std::isfinite(size))
    {
        s_origFlyerPlace(rdram, ctx, runtime);
        return;
    }
    static bool logged = false; // guest thread only
    if (!logged)
    {
        logged = true;
        ps2xSafeLog("[player] flyer size: first run, size %.2f\n", size);
    }
    const float drawn = 1.0f; // GAD3: full size, held or in flight
    std::memcpy(rdram + sizeAt, &drawn, sizeof(drawn));
    bool finished = false;
    {
        const FlyerSizeRestore restore{rdram + sizeAt, rdram + vecAt, size};
        // Runs until the original is back at its caller, so the put-back cannot come before its callees are done.
        finished = runOriginal(rdram, ctx, runtime, s_origFlyerPlace, kFlyerPlaceAddr);
    }
    if (finished)
    {
        showFlyerLook(rdram, self, size); // GAD3
    }
}

void installFlyerSizeHook(PS2Runtime &rt) // GAD2
{
    if (chosenGadgets() != "ae1")
    {
        return;
    }
    s_origFlyerPlace = rt.hasFunction(kFlyerPlaceAddr) ? rt.lookupFunction(kFlyerPlaceAddr) : nullptr;
    if (!s_origFlyerPlace || !rt.replaceFunction(kFlyerPlaceAddr, &flyerPlaceHook))
    {
        ps2xSafeLog("[player] flyer size: not installed, hook 0x%x failed\n", kFlyerPlaceAddr);
        return;
    }
    ps2xSafeLog("[player] flyer size: ae1 ok\n");
}

// SWM1: PS1 faster swimming while jump is held. 0x5A26D8 is the swim steering, under water and at the surface; only
// under water are the two calls it makes changed: the per-frame acceleration and the speed limit it gives 0x3455A4
// (both times 32/21, the PS1 strengths) and the choice of swim loop in 0x5A3260. A jump press also ends the dive (0x5A1F00), which is held off while the stick moves.
constexpr uint32_t kSwimSteerAddr = 0x005A26D8u;
constexpr uint32_t kSwimSpeedAddr = 0x003455A4u;
constexpr uint32_t kSwimSoundAddr = 0x005A3260u;
constexpr uint32_t kSwimPadHeldAddr = 0x006496F8u;
constexpr uint32_t kSwimJumpMask = 0x6000u; // R1 | R2, the pair tested by the game's button query 9
constexpr uint32_t kSwimFastSoundOffset = 0x3Fu;
constexpr uint32_t kSwimSoundStateOffset = 0x44u;
constexpr uint32_t kSwimRiseAddr = 0x005A1F00u;
constexpr uint32_t kSwimDiveFirst = 0x005A1D14u; // the dive state, 0x5A1D14 up to 0x5A1F00
constexpr uint32_t kSwimDiveEnd = 0x005A1F00u;
constexpr uint32_t kSwimRisingOffset = 0x40u;
constexpr uint32_t kSwimActorOffset = 0x20u;
constexpr uint32_t kSwimStickOffset = 0x840u;  // in the actor, written by the dive state: 8 moved, 2 at rest
constexpr uint32_t kSwimPressOffset = 0x82Cu;  // in the actor, set to 4 by a jump press and counted down
constexpr uint32_t kSwimStickMoved = 8u;
constexpr float kSwimAccel = 4.2f; // f12 of the dive's 0x3455A4 call, which tells it apart; f13 is the speed limit
constexpr uint32_t kSwimVelocityOffset = 0x210u; // in the actor, three floats
constexpr int kSwimSettledFrames = 60;
PS2Runtime::RecompiledFunction s_origSwimSteer = nullptr;
PS2Runtime::RecompiledFunction s_origSwimSpeed = nullptr;
PS2Runtime::RecompiledFunction s_origSwimSound = nullptr;
PS2Runtime::RecompiledFunction s_origSwimRise = nullptr;
bool s_swimInside = false;   // guest thread only, as are the three below
bool s_swimBoosting = false; // this run of 0x5A26D8 raised the speed
bool s_swimMoving = false;   // this run of 0x5A26D8 accelerated
int s_swimBoostedFrames = 0; // consecutive
int s_swimNormalFrames = 0;  // consecutive
uint32_t s_swimLastSelf = 0u;
bool s_swimLastBoosting = false;

struct SwimInsideScope // clears the mark however the original is left
{
    const bool was = s_swimInside;
    SwimInsideScope()
    {
        s_swimInside = true;
        s_swimBoosting = false;
    }
    ~SwimInsideScope()
    {
        s_swimInside = was;
    }
};

struct SwimByteRestore // puts the sound choice byte back, when one was changed
{
    uint8_t *at;
    uint8_t value;
    ~SwimByteRestore()
    {
        if (at)
        {
            *at = value;
        }
    }
};

void swimSteerHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (ctx->pc != kSwimSteerAddr)
    {
        s_origSwimSteer(rdram, ctx, runtime);
        return;
    }
    uint32_t diveAt = 0u;
    if (!saveRange(GPR_U32(ctx, 4) + kSwimFastSoundOffset, 1u, diveAt) || rdram[diveAt] == 0u) // at the surface
    {
        s_swimInside = false;
        s_swimBoosting = false;
        s_swimBoostedFrames = 0;
        s_swimNormalFrames = 0;
        s_origSwimSteer(rdram, ctx, runtime);
        return;
    }
    const SwimInsideScope inside;
    s_swimMoving = false;
    runOriginal(rdram, ctx, runtime, s_origSwimSteer, kSwimSteerAddr);
    if (!s_swimMoving) // stick at rest
    {
        s_swimBoostedFrames = 0;
        s_swimNormalFrames = 0;
    }
}

// Evidence for the log: the speed the actor really has after many frames in a row, once per kind and run.
void logSwimSpeed(const uint8_t *rdram, uint32_t actor, bool boosted)
{
    int &frames = boosted ? s_swimBoostedFrames : s_swimNormalFrames;
    (boosted ? s_swimNormalFrames : s_swimBoostedFrames) = 0;
    static bool logged[2] = {false, false}; // guest thread only
    uint32_t at = 0u;
    if (logged[boosted] || ++frames < kSwimSettledFrames || !saveRange(actor + kSwimVelocityOffset, 12u, at))
    {
        return;
    }
    float v[3];
    std::memcpy(v, rdram + at, sizeof(v));
    const float speed = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (std::isfinite(speed))
    {
        logged[boosted] = true;
        ps2xSafeLog("[player] fast swim: %s %.1f\n", boosted ? "speed held" : "normal", speed);
    }
}

void swimSpeedHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) // also used by all walking code
{
    if (!s_swimInside || ctx->pc != kSwimSpeedAddr || !(std::fabs(ctx->f[12] - kSwimAccel) <= 0.01f))
    {
        s_origSwimSpeed(rdram, ctx, runtime);
        return;
    }
    const uint32_t actor = GPR_U32(ctx, 4);
    uint32_t held = 0u;
    std::memcpy(&held, rdram + kSwimPadHeldAddr, sizeof(held));
    const bool boost = (held & kSwimJumpMask) != 0u;
    if (boost)
    {
        // 0x3455A4 adds the step to the velocity and then cuts its length to f13: both have to grow.
        ctx->f[12] *= 32.0f / 21.0f;
        ctx->f[13] *= 32.0f / 21.0f;
        s_swimBoosting = true;
        static bool logged = false; // guest thread only
        if (!logged)
        {
            logged = true;
            ps2xSafeLog("[player] fast swim: first boost, step %.2f limit %.1f\n", ctx->f[12], ctx->f[13]);
        }
    }
    s_swimMoving = true;
    runOriginal(rdram, ctx, runtime, s_origSwimSpeed, kSwimSpeedAddr);
    logSwimSpeed(rdram, actor, boost);
}
void swimSoundHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t self = GPR_U32(ctx, 4);
    uint32_t fastAt = 0u, stateAt = 0u;
    if (!s_swimInside || ctx->pc != kSwimSoundAddr || (GPR_U32(ctx, 5) & 0xFFu) == 0u ||
        !saveRange(self + kSwimFastSoundOffset, 1u, fastAt) || !saveRange(self + kSwimSoundStateOffset, 4u, stateAt))
    {
        s_swimLastSelf = 0u;
        s_swimLastBoosting = false;
        s_origSwimSound(rdram, ctx, runtime);
        return;
    }
    const bool last = self == s_swimLastSelf && s_swimLastBoosting;
    if (s_swimBoosting != last)
    {
        // The game skips the start while the state is unchanged. Its start call (0x349C1C -> 0x347F6C) stops the
        // sound still in that slot, so the two loops do not overlap.
        const uint32_t none = 0u;
        std::memcpy(rdram + stateAt, &none, sizeof(none));
    }
    s_swimLastSelf = self;
    s_swimLastBoosting = s_swimBoosting;
    SwimByteRestore restore{nullptr, rdram[fastAt]};
    if (s_swimBoosting && chosenGadgets() == "ae1")
    {
        restore.at = rdram + fastAt;
        rdram[fastAt] = 0u;
    }
    runOriginal(rdram, ctx, runtime, s_origSwimSound, kSwimSoundAddr);
}

// A jump press ends the dive; while the stick moves it only boosts. At rest the game's own check runs, so it rises.
void swimRiseHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t self = GPR_U32(ctx, 4);
    const uint32_t ra = GPR_U32(ctx, 31);
    uint32_t diveAt = 0u, risingAt = 0u, actor = 0u, stick = 0u, pressAt = 0u;
    if (ctx->pc != kSwimRiseAddr || ra < kSwimDiveFirst || ra >= kSwimDiveEnd ||
        !saveRange(self + kSwimFastSoundOffset, 1u, diveAt) || rdram[diveAt] == 0u ||
        !saveRange(self + kSwimRisingOffset, 1u, risingAt) || rdram[risingAt] != 0u ||
        !saveWord(rdram, self + kSwimActorOffset, actor) || !saveWord(rdram, actor + kSwimStickOffset, stick) ||
        stick != kSwimStickMoved || !saveRange(actor + kSwimPressOffset, 4u, pressAt))
    {
        s_origSwimRise(rdram, ctx, runtime);
        return;
    }
    // Dropped, so that letting go of the stick in the next frames does not make this press end the dive after all.
    const uint32_t none = 0u;
    std::memcpy(rdram + pressAt, &none, sizeof(none));
    SET_GPR_S32(ctx, 2, 0);
    ctx->pc = ra;
}

void installFastSwimHooks(PS2Runtime &rt) // SWM1
{
    const char *env = std::getenv("PS2X_FAST_SWIM");
    const std::string set = env ? env : "";
    if (set == "0" || (set != "1" && chosenGadgets() != "ae1"))
    {
        return;
    }
    const bool steer = installSaveHook(rt, kSwimSteerAddr, s_origSwimSteer, &swimSteerHook);
    const bool speed = steer && installSaveHook(rt, kSwimSpeedAddr, s_origSwimSpeed, &swimSpeedHook);
    const bool sound = speed && installSaveHook(rt, kSwimSoundAddr, s_origSwimSound, &swimSoundHook);
    const bool rise = sound && installSaveHook(rt, kSwimRiseAddr, s_origSwimRise, &swimRiseHook);
    if (!rise)
    {
        if (sound)
        {
            rt.replaceFunction(kSwimSoundAddr, s_origSwimSound);
        }
        if (speed)
        {
            rt.replaceFunction(kSwimSpeedAddr, s_origSwimSpeed);
        }
        if (steer)
        {
            rt.replaceFunction(kSwimSteerAddr, s_origSwimSteer);
        }
        ps2xSafeLog("[player] fast swim: not installed, hook failed\n");
        return;
    }
    ps2xSafeLog("[player] fast swim: install ok\n");
}
} // namespace

void ps2xPlayerRegistryInstall(PS2Runtime &rt)
{
    if (!registeredBodies().empty())
    {
        s_origBodyName = rt.hasFunction(kBodyNameFnAddr) ? rt.lookupFunction(kBodyNameFnAddr) : nullptr;
        if (!s_origBodyName || !rt.replaceFunction(kBodyNameFnAddr, &bodyNameHook))
        {
            ps2xSafeLog("[player] not installed: hook 0x%x failed\n", kBodyNameFnAddr);
        }
        else
        {
            ps2xSafeLog("[player] install ok\n");
        }
    }

    installSaveHooks(rt); // FEAT-SAV1
    installEffectFindHook(rt); // FX3
    installFlyerSizeHook(rt); // GAD2
    installFastSwimHooks(rt); // SWM1
    if (!s_ownFiles.empty()) // FEAT-MOR1: registeredBodies() above has read players.txt
    {
        installMorphOwnerHook(rt);
    }

    const char *env = std::getenv("PS2X_LIFE_ITEM"); // FEAT-ITM1
    if (env && std::strcmp(env, "0") == 0)
    {
        ps2xSafeLog("[item] off: PS2X_LIFE_ITEM=0\n");
        return;
    }
    s_origItemMake = rt.hasFunction(kItemMakeAddr) ? rt.lookupFunction(kItemMakeAddr) : nullptr;
    if (!s_origItemMake || !rt.replaceFunction(kItemMakeAddr, &itemMakeHook))
    {
        ps2xSafeLog("[item] not installed: hook 0x%x failed\n", kItemMakeAddr);
        return;
    }
    ps2xSafeLog("[item] install ok\n");
}
