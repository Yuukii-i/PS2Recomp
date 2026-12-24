// FEAT-PM2: new characters with their own body folder (mods/players/players.txt).
// The files are read once from disk; VfiArchive adds the folders, the hook below hands out their names.
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

extern void ps2xSafeLog(const char *fmt, ...);
extern std::string ps2xGetVoiceSet(); // IsoDisc.cpp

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

std::once_flag s_loadOnce;
std::vector<Replacement> s_replacements; // FEAT-SEL1: read only after s_loadOnce
std::set<std::string> s_replaced;        // FEAT-SEL1: folders with a replaced file, under s_installedMutex
std::vector<Body> s_bodies; // read only after s_loadOnce

std::mutex s_installedMutex;
std::set<std::string> s_installed; // new names whose folder the archive really has

PS2Runtime::RecompiledFunction s_origBodyName = nullptr;
std::string s_lastAnswer = "b_nrm"; // guest thread only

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

void loadRegistry()
{
    const char *env = std::getenv("PS2X_PLAYERMODEL");
    if (env && std::strcmp(env, "0") == 0)
    {
        ps2xSafeLog("[player] off: PS2X_PLAYERMODEL=0\n");
        return;
    }

    const std::filesystem::path dir = std::filesystem::path("mods") / "players";
    std::ifstream list(dir / "players.txt");
    if (!list)
    {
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
        if (kind == "body")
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

std::string ps2xPlayerBody(const std::string &base)
{
    const std::string set = ps2xGetVoiceSet();
    for (const Body &body : registeredBodies())
    {
        if (body.base == base && (set == body.character || set.rfind(body.character + "_", 0) == 0))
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
    if (ctx->pc != kBodyNameFnAddr || mainChar != 0u)
    {
        s_origBodyName(rdram, ctx, runtime);
        return;
    }

    std::string name = ps2xPlayerBody("b_nrm");
    if (!name.empty())
    {
        std::lock_guard<std::mutex> lock(s_installedMutex);
        if (s_installed.count(name) == 0)
        {
            name.clear();
        }
    }

    const std::string answer = name.empty() ? std::string("b_nrm") : name;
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
} // namespace

void ps2xPlayerRegistryInstall(PS2Runtime &rt)
{
    if (registeredBodies().empty())
    {
        return;
    }
    s_origBodyName = rt.hasFunction(kBodyNameFnAddr) ? rt.lookupFunction(kBodyNameFnAddr) : nullptr;
    if (!s_origBodyName || !rt.replaceFunction(kBodyNameFnAddr, &bodyNameHook))
    {
        ps2xSafeLog("[player] not installed: hook 0x%x failed\n", kBodyNameFnAddr);
        return;
    }
    ps2xSafeLog("[player] install ok\n");
}
