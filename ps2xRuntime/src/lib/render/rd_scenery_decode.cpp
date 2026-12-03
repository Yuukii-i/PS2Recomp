// FEAT-SCN1
#include "rd_scenery_decode.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>        // FEAT-GRASSTEX
#include <unordered_map> // FEAT-GRASSTEX
#include <unordered_set>

namespace {

constexpr uint32_t kRecordStart = 0x700000u;
constexpr uint32_t kRecordEnd = 0x1200000u;
constexpr uint32_t kMinPtr = 0x100000u;
constexpr uint32_t kMaxPtr = 0x2000000u;
constexpr uint32_t kDmaMaxTags = 64u;
constexpr uint32_t kDmaMaxCallDepth = 8u;
constexpr size_t kDmaMaxBytes = 1024u * 1024u;
constexpr size_t kMaxTreeNodes = 8192u;
constexpr size_t kMaxTotalTriangles = 2000000u;

inline bool readU8(const uint8_t *rdram, size_t size, uint32_t addr, uint8_t &out) {
    if (addr >= size) return false;
    out = rdram[addr];
    return true;
}

inline bool readU16(const uint8_t *rdram, size_t size, uint32_t addr, uint16_t &out) {
    if (addr > size || size - addr < 2) return false;
    std::memcpy(&out, rdram + addr, 2);
    return true;
}

inline bool readU32(const uint8_t *rdram, size_t size, uint32_t addr, uint32_t &out) {
    if (addr > size || size - addr < 4) return false;
    std::memcpy(&out, rdram + addr, 4);
    return true;
}

inline bool readF32(const uint8_t *rdram, size_t size, uint32_t addr, float &out) {
    uint32_t bits = 0;
    if (!readU32(rdram, size, addr, bits)) return false;
    std::memcpy(&out, &bits, 4);
    return true;
}

inline bool validPtr(size_t size, uint32_t a) {
    return a >= kMinPtr && a + 16 <= size && (a % 4u) == 0;
}

inline uint64_t fnv1aMix(uint64_t h, uint64_t v) {
    h ^= v;
    h *= 1099511628211ull;
    return h;
}

struct BatchEntry {
    uint32_t ca = 0;
    uint32_t nv = 0;
    uint32_t cb = 0;
    int32_t matIdx = -1; // FEAT-GRASSTEX
    bool operator==(const BatchEntry &o) const {
        return ca == o.ca && nv == o.nv && cb == o.cb;
    }
};

struct MatInfo { // FEAT-GRASSTEX
    std::string name;
    uint32_t texId = 0;
    bool hasDesc26 = false;
};

std::string readTexName(const uint8_t *rdram, size_t size, uint32_t addr, size_t maxBytes) { // FEAT-GRASSTEX
    if (addr < kMinPtr || addr >= size) return {};
    const size_t avail = std::min(maxBytes, size - addr);
    const char *p = reinterpret_cast<const char *>(rdram + addr);
    size_t len = 0;
    while (len < avail && p[len] != '\0') {
        const unsigned char ch = static_cast<unsigned char>(p[len]);
        if (ch < 0x20u || ch > 0x7Eu) return {};
        ++len;
    }
    if (len == 0u || len >= avail) return {};
    return std::string(p, len);
}

bool hasKageName(const uint8_t *rdram, size_t size, uint32_t namePtr) { // FIX-SCN6
    if (namePtr < kMinPtr || namePtr >= size) return false;
    const size_t maxLen = std::min<size_t>(96u, size - namePtr);
    const uint8_t *p = rdram + namePtr;
    size_t len = 0;
    while (len < maxLen && p[len] != '\0') ++len;
    for (size_t i = 0; i + 4u <= len; ++i) {
        if (p[i] == 'k' && p[i + 1] == 'a' && p[i + 2] == 'g' && p[i + 3] == 'e') {
            return true;
        }
    }
    return false;
}

bool matchTokenAt(const char *s, size_t len, size_t pos, const char *tok, size_t tokLen, bool requireBoundaryEnd) { // FIX-SCN19
    if (pos + tokLen > len) return false;
    for (size_t k = 0; k < tokLen; ++k) {
        char c = s[pos + k];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if (c != tok[k]) return false;
    }
    if (!requireBoundaryEnd || pos + tokLen == len) return true;
    const char next = s[pos + tokLen];
    return !(next >= 'a' && next <= 'z') && !(next >= 'A' && next <= 'Z');
}

bool hasWaterName(const uint8_t *rdram, size_t size, uint32_t namePtr) { // FIX-SCN19
    if (namePtr < kMinPtr || namePtr >= size) return false;
    const size_t maxLen = std::min<size_t>(96u, size - namePtr);
    const char *p = reinterpret_cast<const char *>(rdram + namePtr);
    size_t len = 0;
    while (len < maxLen && p[len] != '\0') ++len;
    for (size_t i = 0; i < len; ++i) {
        const bool atStart = (i == 0 || p[i - 1] == '_');
        if (!atStart) continue;
        if (matchTokenAt(p, len, i, "nami", 4u, true) ||
            matchTokenAt(p, len, i, "suimen", 6u, false) ||
            matchTokenAt(p, len, i, "mizugiwa", 8u, false) ||
            matchTokenAt(p, len, i, "water", 5u, true) ||
            matchTokenAt(p, len, i, "foam", 4u, true) ||
            matchTokenAt(p, len, i, "awa", 3u, true)) {
            return true;
        }
    }
    return false;
}

bool isWaterRecordName(const std::string &name) { // FEAT-WATER1
    if (name.empty()) return false;
    std::string s;
    s.reserve(name.size());
    for (char ch : name) {
        const unsigned char u = static_cast<unsigned char>(ch);
        s.push_back((u >= 'A' && u <= 'Z') ? static_cast<char>(u + ('a' - 'A')) : ch);
    }
    for (size_t pos = s.find("_sea"); pos != std::string::npos; pos = s.find("_sea", pos + 4u)) {
        if (pos + 4u < s.size() && s[pos + 4u] >= '0' && s[pos + 4u] <= '9') {
            return true;
        }
    }
    if (s.find("nami") != std::string::npos) return true;
    auto hasWholeToken = [&](const char *tok, size_t tokLen) {
        for (size_t pos = s.find(tok); pos != std::string::npos; pos = s.find(tok, pos + tokLen)) {
            const bool okBefore = (pos == 0u) || !(s[pos - 1u] >= 'a' && s[pos - 1u] <= 'z') && !(s[pos - 1u] >= '0' && s[pos - 1u] <= '9');
            const bool okAfter = (pos + tokLen == s.size()) || !(s[pos + tokLen] >= 'a' && s[pos + tokLen] <= 'z');
            if (okBefore && okAfter) return true;
        }
        return false;
    };
    return hasWholeToken("suimen", 6u) || hasWholeToken("umi", 3u);
}

void walkTree(const uint8_t *rdram, size_t size, uint32_t node, uint32_t depth,
              std::unordered_set<uint32_t> &seen, std::vector<BatchEntry> &batches,
              bool &hasSkinned, uint32_t &matCount, uint32_t &kageMatCount, uint32_t &waterMatCount,
              std::vector<MatInfo> &mats, int32_t active0x25Idx, int32_t curMatIdx) { // FEAT-SCN4 FIX-SCN6 FIX-SCN19 FEAT-GRASSTEX
    if (hasSkinned || depth > 12u || !validPtr(size, node) || seen.size() >= kMaxTreeNodes) return; // FEAT-SCN4
    if (!seen.insert(node).second) return;

    uint32_t data = 0, hdr = 0, kids = 0, extra = 0;
    if (!readU32(rdram, size, node + 0, data) ||
        !readU32(rdram, size, node + 4, hdr) ||
        !readU32(rdram, size, node + 8, kids) ||
        !readU32(rdram, size, node + 12, extra)) {
        return;
    }

    const uint32_t typ = (hdr >> 24) & 0x7Fu;
    const uint32_t n = hdr & 0xFFFFFFu;

    if (typ == 0x31u) { // FEAT-SCN4: skinned model (characters/enemies)
        hasSkinned = true; // FEAT-SCN4
        return; // FEAT-SCN4
    } // FEAT-SCN4

    if (typ == 0x25u) { // FIX-SCN6 FEAT-GRASSTEX: material node in visit order
        active0x25Idx = static_cast<int32_t>(mats.size());
        mats.push_back(MatInfo{});
        if (extra >= kMinPtr && extra < size) {
            matCount++;
            if (hasKageName(rdram, size, extra)) {
                kageMatCount++;
            }
            if (hasWaterName(rdram, size, extra)) { // FIX-SCN19
                waterMatCount++;
            }
        }
    }

    if (typ == 0x26u && active0x25Idx >= 0 && !mats[active0x25Idx].hasDesc26 &&
        data != 0 && validPtr(size, data)) { // FEAT-GRASSTEX
        uint32_t namePtr = 0, texId = 0;
        if (readU32(rdram, size, data + 24u, namePtr) &&
            readU32(rdram, size, data + 28u, texId)) {
            mats[active0x25Idx].name = readTexName(rdram, size, namePtr, 36u);
            mats[active0x25Idx].texId = texId;
            mats[active0x25Idx].hasDesc26 = true;
        }
    }

    if (typ == 0x4Du && data != 0 && validPtr(size, data)) { // FEAT-GRASSTEX
        uint32_t w12 = 0;
        if (readU32(rdram, size, data + 12u, w12)) {
            curMatIdx = static_cast<int32_t>(w12 & 0xFFFFu);
        }
    }

    if (typ == 0x56u && data != 0 && validPtr(size, data)) {
        uint32_t p = 0, ca = 0, info = 0, cb = 0;
        if (readU32(rdram, size, data + 0, p) &&
            readU32(rdram, size, data + 4, ca) &&
            readU32(rdram, size, data + 8, info) &&
            readU32(rdram, size, data + 12, cb)) {
            if (validPtr(size, ca) && validPtr(size, cb) &&
                (ca % 16u) == 0 && (cb % 16u) == 0 &&
                (info & 0xFFu) != 0 && (info >> 16) == 0) {
                BatchEntry be{ca, info >> 8, cb, curMatIdx}; // FEAT-GRASSTEX
                if (std::find(batches.begin(), batches.end(), be) == batches.end()) {
                    batches.push_back(be);
                }
            }
        }
    }

    if (n > 0 && n < 5000u && validPtr(size, kids)) {
        for (uint32_t i = 0; i < n; ++i) {
            if (hasSkinned || seen.size() >= kMaxTreeNodes) break; // FEAT-SCN4
            walkTree(rdram, size, kids + i * 16u, depth + 1u, seen, batches, hasSkinned,
                     matCount, kageMatCount, waterMatCount, mats, active0x25Idx, curMatIdx); // FEAT-SCN4 FIX-SCN6 FIX-SCN19 FEAT-GRASSTEX
        }
    }
}

void appendBytes(const uint8_t *rdram, size_t size, uint32_t addr, uint32_t len, std::vector<uint8_t> &out) {
    if (len == 0 || addr >= size || out.size() >= kDmaMaxBytes) return;
    const size_t avail = std::min<size_t>(len, size - addr);
    const size_t room = kDmaMaxBytes - out.size();
    const size_t n = std::min(avail, room);
    out.insert(out.end(), rdram + addr, rdram + addr + n);
}

void runDma(const uint8_t *rdram, size_t size, uint32_t a, uint32_t callDepth, std::vector<uint8_t> &out) {
    if (callDepth > kDmaMaxCallDepth) return;
    for (uint32_t step = 0; step < kDmaMaxTags; ++step) {
        if (!validPtr(size, a) || out.size() >= kDmaMaxBytes) break;
        uint32_t w0 = 0, w1 = 0;
        if (!readU32(rdram, size, a + 0, w0) || !readU32(rdram, size, a + 4, w1)) break;
        const uint32_t q = w0 & 0xFFFFu;
        const uint32_t tid = (w0 >> 28) & 7u;
        const uint32_t qBytes = q * 16u;

        appendBytes(rdram, size, a + 8u, 8u, out);

        if (tid == 3u || tid == 4u) {
            appendBytes(rdram, size, w1, qBytes, out);
            a += 16u;
        } else if (tid == 0u) {
            appendBytes(rdram, size, w1, qBytes, out);
            break;
        } else if (tid == 1u) {
            appendBytes(rdram, size, a + 16u, qBytes, out);
            a += 16u + qBytes;
        } else if (tid == 2u) {
            appendBytes(rdram, size, a + 16u, qBytes, out);
            a = w1;
        } else if (tid == 5u) {
            appendBytes(rdram, size, a + 16u, qBytes, out);
            runDma(rdram, size, w1, callDepth + 1u, out);
            a += 16u + qBytes;
        } else {
            appendBytes(rdram, size, a + 16u, qBytes, out);
            break;
        }
    }
}

inline uint32_t vifVecs(uint32_t n, uint32_t cl, uint32_t wl) {
    if (wl <= cl || wl == 0) return n;
    return cl * (n / wl) + std::min(n % wl, cl);
}

struct VuMem {
    std::array<std::array<float, 4>, 1024> data{};
    std::array<bool, 1024> valid{};
};

void runVif(const std::vector<uint8_t> &buf, VuMem &vu) {
    static constexpr uint32_t kVlTable[4] = {32u, 16u, 8u, 5u};
    size_t i = 0;
    uint32_t mask = 0;
    std::array<float, 4> row{};
    std::array<float, 4> col{};
    uint32_t cl = 1;
    uint32_t wl = 1;

    while (i + 4 <= buf.size()) {
        uint32_t w = 0;
        std::memcpy(&w, buf.data() + i, 4);
        i += 4;
        const uint32_t cmd = (w >> 24) & 0x7Fu;
        const uint32_t num = (w >> 16) & 0xFFu;
        const uint32_t imm = w & 0xFFFFu;

        if (cmd >= 0x60u) {
            const uint32_t vn = ((cmd >> 2) & 3u) + 1u;
            const uint32_t vl = kVlTable[cmd & 3u];
            const uint32_t n = num ? num : 256u;
            const uint32_t m = vifVecs(n, cl, wl);
            const size_t sizeBytes = ((static_cast<size_t>(vn) * vl * m + 31u) / 32u) * 4u;
            const uint32_t addr = imm & 0x3FFu;
            const bool um = (cmd & 0x10u) != 0;
            size_t src = 0;

            for (uint32_t k = 0; k < n; ++k) {
                const bool fill = (wl > cl) && ((k % wl) >= cl);
                std::array<float, 4> vals{};
                bool hasVals = false;
                if (!fill) {
                    if (vl == 32u && i + (src + 1u) * vn * 4u <= buf.size()) {
                        for (uint32_t c = 0; c < vn; ++c) {
                            std::memcpy(&vals[c], buf.data() + i + (src * vn + c) * 4u, 4);
                        }
                        hasVals = true;
                    }
                    src++;
                    if (vl != 32u) continue;
                }
                const uint32_t a = addr + ((cl <= wl || wl == 0) ? k : (k / wl) * cl + (k % wl));
                if (a >= 1024u) continue;
                std::array<float, 4> cur = vu.valid[a] ? vu.data[a] : std::array<float, 4>{};
                const uint32_t cyc = std::min<uint32_t>(k % (wl ? wl : 1u), 3u);
                for (uint32_t c = 0; c < 4u; ++c) {
                    const uint32_t mm = um ? ((mask >> (8u * cyc + 2u * c)) & 3u) : 0u;
                    if (mm == 0u && hasVals) {
                        if (c < vn) cur[c] = vals[c];
                        else if (vn == 1u) cur[c] = vals[0];
                    } else if (mm == 1u) {
                        cur[c] = row[c];
                    } else if (mm == 2u) {
                        cur[c] = col[cyc];
                    }
                }
                vu.data[a] = cur;
                vu.valid[a] = true;
            }
            if (sizeBytes > buf.size() - i) break;
            i += sizeBytes;
        } else if (cmd == 0x01u) {
            cl = imm & 0xFFu;
            wl = (imm >> 8) & 0xFFu;
        } else if (cmd == 0x20u) {
            if (i + 4 > buf.size()) break;
            std::memcpy(&mask, buf.data() + i, 4);
            i += 4;
        } else if (cmd == 0x30u) {
            if (i + 16 > buf.size()) break;
            for (int c = 0; c < 4; ++c) std::memcpy(&row[c], buf.data() + i + c * 4, 4);
            i += 16;
        } else if (cmd == 0x31u) {
            if (i + 16 > buf.size()) break;
            for (int c = 0; c < 4; ++c) std::memcpy(&col[c], buf.data() + i + c * 4, 4);
            i += 16;
        } else if (cmd == 0x50u || cmd == 0x51u) {
            const size_t skip = static_cast<size_t>(imm) * 16u;
            if (skip > buf.size() - i) break;
            i += skip;
        } else if (cmd == 0x4Au) {
            const size_t skip = static_cast<size_t>(num ? num : 256u) * 8u;
            if (skip > buf.size() - i) break;
            i += skip;
        }
    }
}

struct Tri {
    uint16_t a, b, c;
    float uv[6] = {}; // FEAT-GRASSTEX
    bool hasUv = false; // FEAT-GRASSTEX
};

void decodeTris(const std::vector<uint8_t> &buf, std::vector<Tri> &tris) {
    static constexpr uint32_t kVlTable[4] = {32u, 16u, 8u, 5u};
    size_t i = 0;
    uint32_t cl = 1;
    uint32_t wl = 1;

    struct PendingStripTri { // FEAT-GRASSTEX
        size_t triIdx = 0;
        uint32_t s0 = 0, s1 = 0, s2 = 0;
    };
    std::vector<PendingStripTri> pendingUvTris;
    uint32_t pendingStripN = 0u;

    while (i + 4 <= buf.size()) {
        uint32_t w = 0;
        std::memcpy(&w, buf.data() + i, 4);
        i += 4;
        const uint32_t cmd = (w >> 24) & 0x7Fu;
        const uint32_t num = (w >> 16) & 0xFFu;
        const uint32_t imm = w & 0xFFFFu;

        if (cmd >= 0x60u) {
            const uint32_t vn = ((cmd >> 2) & 3u) + 1u;
            const uint32_t vl = kVlTable[cmd & 3u];
            const uint32_t n = num ? num : 256u;
            const uint32_t m = vifVecs(n, cl, wl);
            const size_t bits = ((cmd & 0xFu) == 0xFu) ? (static_cast<size_t>(16u) * m / 8u)
                                                        : (static_cast<size_t>(vn) * vl * m);
            const size_t sizeBytes = ((bits + 31u) / 32u) * 4u;

            if (m == n && vl == 16u && vn == 2u && (imm & 0x3FFu) == 3u) {
                pendingUvTris.clear(); // FEAT-GRASSTEX
                pendingStripN = 0u;
                if (i + static_cast<size_t>(n) * 4u <= buf.size()) {
                    std::vector<uint16_t> h(static_cast<size_t>(n) * 2u);
                    std::memcpy(h.data(), buf.data() + i, static_cast<size_t>(n) * 4u);
                    uint32_t k = n;
                    const uint32_t minK = (n > 3u) ? (n - 3u) : 0u;
                    while (k > minK && h[2u * k - 2u] == 0 && h[2u * k - 1u] == 0) {
                        --k;
                    }
                    pendingStripN = n;
                    for (uint32_t j = 2u; j < k; ++j) {
                        const uint16_t xj = h[2u * j];
                        if ((xj & 0x8000u) == 0) {
                            uint16_t t0 = h[2u * (j - 2u)] & 0x7FFFu;
                            uint16_t t1 = h[2u * (j - 1u)] & 0x7FFFu;
                            const uint16_t t2 = xj & 0x7FFFu;
                            uint32_t s0 = j - 2u; // FEAT-GRASSTEX
                            uint32_t s1 = j - 1u;
                            const uint32_t s2 = j;
                            if (j & 1u) {
                                std::swap(t0, t1);
                                std::swap(s0, s1); // FEAT-GRASSTEX
                            }
                            if (t0 != t1 && t1 != t2 && t0 != t2) {
                                pendingUvTris.push_back(PendingStripTri{tris.size(), s0, s1, s2}); // FEAT-GRASSTEX
                                tris.push_back(Tri{t0, t1, t2});
                            }
                        }
                    }
                }
            } else if (m == n && vl == 32u && vn == 2u && (imm & 0x3FFu) == 0x2Bu && !pendingUvTris.empty()) { // FEAT-GRASSTEX
                if (i + static_cast<size_t>(n) * 8u <= buf.size()) {
                    for (const PendingStripTri &pt : pendingUvTris) {
                        if (pt.s0 < n && pt.s1 < n && pt.s2 < n && pt.triIdx < tris.size()) {
                            Tri &tr = tris[pt.triIdx];
                            std::memcpy(&tr.uv[0], buf.data() + i + static_cast<size_t>(pt.s0) * 8u, 8u);
                            std::memcpy(&tr.uv[2], buf.data() + i + static_cast<size_t>(pt.s1) * 8u, 8u);
                            std::memcpy(&tr.uv[4], buf.data() + i + static_cast<size_t>(pt.s2) * 8u, 8u);
                            tr.hasUv = std::isfinite(tr.uv[0]) && std::isfinite(tr.uv[1]) &&
                                       std::isfinite(tr.uv[2]) && std::isfinite(tr.uv[3]) &&
                                       std::isfinite(tr.uv[4]) && std::isfinite(tr.uv[5]);
                        }
                    }
                }
                pendingUvTris.clear();
            }
            if (sizeBytes > buf.size() - i) break;
            i += sizeBytes;
        } else if (cmd == 0x01u) {
            cl = imm & 0xFFu;
            wl = (imm >> 8) & 0xFFu;
        } else if (cmd == 0x20u) {
            if (i + 4 > buf.size()) break;
            i += 4;
        } else if (cmd == 0x30u || cmd == 0x31u) {
            if (i + 16 > buf.size()) break;
            i += 16;
        } else if (cmd == 0x50u || cmd == 0x51u) {
            const size_t skip = static_cast<size_t>(imm) * 16u;
            if (skip > buf.size() - i) break;
            i += skip;
        } else if (cmd == 0x4Au) {
            const size_t skip = static_cast<size_t>(num ? num : 256u) * 8u;
            if (skip > buf.size() - i) break;
            i += skip;
        }
    }
}

struct TexTableEntry { // FEAT-GRASSTEX
    uint32_t entryAddr = 0;
    uint32_t id = 0;
    uint32_t tim2Ptr = 0;
};

bool isTim2At(const uint8_t *rdram, size_t size, uint32_t addr) { // FEAT-GRASSTEX
    if (addr < kMinPtr || addr > size || size - addr < 64u || (addr % 4u) != 0) return false;
    return rdram[addr + 0] == 'T' && rdram[addr + 1] == 'I' &&
           rdram[addr + 2] == 'M' && rdram[addr + 3] == '2';
}

void scanTexTable(const uint8_t *rdram, size_t size, std::unordered_map<std::string, TexTableEntry> &table) { // FEAT-GRASSTEX
    table.clear();
    if (!rdram || size < kMinPtr + 0x30u) return;
    const uint32_t end = static_cast<uint32_t>(size - 0x30u);
    for (uint32_t a = kMinPtr; a <= end; a += 16u) {
        const unsigned char c0 = rdram[a];
        if (c0 < 0x21u || c0 > 0x7Eu) continue;
        uint32_t tim2Ptr = 0;
        if (!readU32(rdram, size, a + 0x28u, tim2Ptr) || !isTim2At(rdram, size, tim2Ptr)) continue;
        std::string name = readTexName(rdram, size, a, 36u);
        if (name.empty()) continue;
        uint32_t id = 0;
        if (!readU32(rdram, size, a + 0x24u, id)) continue;
        table[name] = TexTableEntry{a, id, tim2Ptr};
    }
}

bool texEntryMatches(const uint8_t *rdram, size_t size, const std::string &name, const TexTableEntry &e) { // FEAT-GRASSTEX
    if (e.entryAddr < kMinPtr || e.entryAddr > size || size - e.entryAddr < 0x30u) return false;
    if (!isTim2At(rdram, size, e.tim2Ptr)) return false;
    uint32_t id = 0, ptr = 0;
    if (!readU32(rdram, size, e.entryAddr + 0x24u, id) ||
        !readU32(rdram, size, e.entryAddr + 0x28u, ptr)) return false;
    if (id != e.id || ptr != e.tim2Ptr) return false;
    return readTexName(rdram, size, e.entryAddr, 36u) == name;
}

std::shared_ptr<const RdSceneryTexture> decodeTim2Box64(const uint8_t *rdram, size_t size, uint32_t tim2Ptr) { // FEAT-GRASSTEX
    if (!isTim2At(rdram, size, tim2Ptr)) return nullptr;
    const uint32_t pic = tim2Ptr + 16u;
    if (pic > size || size - pic < 48u) return nullptr;

    uint32_t total = 0, clutSize = 0, imageSize = 0;
    uint16_t headerSize = 0, clutColors = 0, width = 0, height = 0;
    uint8_t clutType = 0, imageType = 0;
    if (!readU32(rdram, size, pic + 0u, total) ||
        !readU32(rdram, size, pic + 4u, clutSize) ||
        !readU32(rdram, size, pic + 8u, imageSize) ||
        !readU16(rdram, size, pic + 12u, headerSize) ||
        !readU16(rdram, size, pic + 14u, clutColors) ||
        !readU8(rdram, size, pic + 18u, clutType) ||
        !readU8(rdram, size, pic + 19u, imageType) ||
        !readU16(rdram, size, pic + 20u, width) ||
        !readU16(rdram, size, pic + 22u, height)) {
        return nullptr;
    }
    if (headerSize < 24u || width == 0u || height == 0u || width > 2048u || height > 2048u) return nullptr;
    if (imageType != 3u && imageType != 4u && imageType != 5u) return nullptr;

    const size_t pixelsOff = static_cast<size_t>(pic) + headerSize;
    if (pixelsOff > size || imageSize > size - pixelsOff) return nullptr;
    const size_t paletteOff = pixelsOff + imageSize;

    const size_t npix = static_cast<size_t>(width) * height;
    std::vector<uint8_t> rgb(npix * 3u, 0u);

    if (imageType == 3u) {
        if (npix * 4u > imageSize || npix * 4u > size - pixelsOff) return nullptr;
        const uint8_t *px = rdram + pixelsOff;
        for (size_t i = 0; i < npix; ++i) {
            rgb[i * 3u + 0u] = px[i * 4u + 0u];
            rgb[i * 3u + 1u] = px[i * 4u + 1u];
            rgb[i * 3u + 2u] = px[i * 4u + 2u];
        }
    } else {
        const uint8_t palFmt = clutType & 0x3Fu; // FEAT-GRASSTEX2
        size_t palEntryBytes = 0u;
        if (palFmt == 3u) palEntryBytes = 4u;
        else if (palFmt == 2u) palEntryBytes = 3u;
        else if (palFmt == 1u) palEntryBytes = 2u;
        else return nullptr;
        if (clutColors == 0u) return nullptr;
        const size_t needPal = static_cast<size_t>(clutColors) * palEntryBytes;
        if (paletteOff > size || needPal > size - paletteOff || needPal > clutSize) return nullptr;
        const uint8_t *px = rdram + pixelsOff;
        const uint8_t *pal = rdram + paletteOff;

        auto writePalRgb = [&](size_t pixIdx, uint32_t palIdx) { // FEAT-GRASSTEX2
            const uint8_t *e = pal + static_cast<size_t>(palIdx) * palEntryBytes;
            if (palFmt == 1u) {
                uint16_t c16 = 0;
                std::memcpy(&c16, e, 2u);
                const uint8_t r5 = static_cast<uint8_t>(c16 & 0x1Fu);
                const uint8_t g5 = static_cast<uint8_t>((c16 >> 5) & 0x1Fu);
                const uint8_t b5 = static_cast<uint8_t>((c16 >> 10) & 0x1Fu);
                rgb[pixIdx * 3u + 0u] = static_cast<uint8_t>((r5 << 3) | (r5 >> 2));
                rgb[pixIdx * 3u + 1u] = static_cast<uint8_t>((g5 << 3) | (g5 >> 2));
                rgb[pixIdx * 3u + 2u] = static_cast<uint8_t>((b5 << 3) | (b5 >> 2));
            } else {
                rgb[pixIdx * 3u + 0u] = e[0];
                rgb[pixIdx * 3u + 1u] = e[1];
                rgb[pixIdx * 3u + 2u] = e[2];
            }
        };

        if (imageType == 5u) {
            if (npix > imageSize || npix > size - pixelsOff) return nullptr;
            const bool unswizzle = ((clutType & 0x80u) == 0u);
            for (size_t i = 0; i < npix; ++i) {
                uint32_t idx = px[i];
                if (unswizzle) {
                    idx = (idx & ~0x18u) | ((idx & 8u) << 1) | ((idx & 16u) >> 1);
                }
                if (idx >= clutColors) continue;
                writePalRgb(i, idx); // FEAT-GRASSTEX2
            }
        } else { // imageType == 4u (4-bit, low nibble first)
            const size_t needBytes = (npix + 1u) / 2u;
            if (needBytes > imageSize || needBytes > size - pixelsOff) return nullptr;
            for (size_t i = 0; i < npix; ++i) {
                const uint8_t b = px[i >> 1];
                const uint32_t idx = (i & 1u) ? ((b >> 4) & 0xFu) : (b & 0xFu);
                if (idx >= clutColors) continue;
                writePalRgb(i, idx); // FEAT-GRASSTEX2
            }
        }
    }

    // FEAT-RELIEF FEAT-RELIEF2b FEAT-RELIEF2d: build 256x256 high-pass height map and thin-gap map before box-downsampling.
    constexpr uint32_t kHSize = 256u;
    std::vector<uint8_t> heightMap(static_cast<size_t>(kHSize) * kHSize, 128u);
    std::vector<uint8_t> gapMap(static_cast<size_t>(kHSize) * kHSize, 128u);
    {
        auto wrapCoord = [](int v, int m) -> uint32_t {
            int r = v % m;
            return static_cast<uint32_t>(r < 0 ? (r + m) : r);
        };
        const int srcW = static_cast<int>(width);
        const int srcH = static_cast<int>(height);
        const float inv255 = 1.0f / 255.0f;
        std::vector<float> srcLum(static_cast<size_t>(srcW) * srcH, 0.0f);
        for (size_t i = 0; i < srcLum.size(); ++i)
        {
            srcLum[i] = (0.299f * static_cast<float>(rgb[i * 3u + 0u]) +
                         0.587f * static_cast<float>(rgb[i * 3u + 1u]) +
                         0.114f * static_cast<float>(rgb[i * 3u + 2u])) *
                        inv255;
        }

        // Wrapping bicubic B-spline upsample (non-negative weights, no overshoot)
        auto bsplineWeights = [](float t, float w[4]) {
            const float omt = 1.0f - t;
            const float t2 = t * t;
            const float t3 = t2 * t;
            w[0] = (omt * omt * omt) * (1.0f / 6.0f);
            w[1] = (4.0f - 6.0f * t2 + 3.0f * t3) * (1.0f / 6.0f);
            w[2] = (1.0f + 3.0f * t + 3.0f * t2 - 3.0f * t3) * (1.0f / 6.0f);
            w[3] = t3 * (1.0f / 6.0f);
        };

        std::vector<float> lum(static_cast<size_t>(kHSize) * kHSize, 0.0f);
        for (uint32_t y = 0; y < kHSize; ++y)
        {
            const float fy = ((static_cast<float>(y) + 0.5f) / static_cast<float>(kHSize)) * static_cast<float>(srcH) - 0.5f;
            const int iy = static_cast<int>(std::floor(fy));
            float wyW[4];
            bsplineWeights(fy - static_cast<float>(iy), wyW);
            const uint32_t wy[4] = {
                wrapCoord(iy - 1, srcH), wrapCoord(iy, srcH), wrapCoord(iy + 1, srcH), wrapCoord(iy + 2, srcH)};
            for (uint32_t x = 0; x < kHSize; ++x)
            {
                const float fx = ((static_cast<float>(x) + 0.5f) / static_cast<float>(kHSize)) * static_cast<float>(srcW) - 0.5f;
                const int ix = static_cast<int>(std::floor(fx));
                float wxW[4];
                bsplineWeights(fx - static_cast<float>(ix), wxW);
                const uint32_t wx[4] = {
                    wrapCoord(ix - 1, srcW), wrapCoord(ix, srcW), wrapCoord(ix + 1, srcW), wrapCoord(ix + 2, srcW)};
                float val = 0.0f;
                for (int b = 0; b < 4; ++b)
                {
                    const float *row = &srcLum[static_cast<size_t>(wy[b]) * srcW];
                    const float rowVal = row[wx[0]] * wxW[0] + row[wx[1]] * wxW[1] + row[wx[2]] * wxW[2] + row[wx[3]] * wxW[3];
                    val += rowVal * wyW[b];
                }
                lum[static_cast<size_t>(y) * kHSize + x] = val;
            }
        }

        // Wide wrapping blur (radius 24) via separable box filter
        constexpr int kBlurR = 24;
        constexpr float kInvWin = 1.0f / static_cast<float>(kBlurR * 2 + 1);
        std::vector<float> tmp(static_cast<size_t>(kHSize) * kHSize, 0.0f);
        std::vector<float> blur(static_cast<size_t>(kHSize) * kHSize, 0.0f);
        for (uint32_t y = 0; y < kHSize; ++y)
        {
            const float *row = &lum[static_cast<size_t>(y) * kHSize];
            float sum = 0.0f;
            for (int k = -kBlurR; k <= kBlurR; ++k)
                sum += row[static_cast<uint32_t>(k) & (kHSize - 1u)];
            for (uint32_t x = 0; x < kHSize; ++x)
            {
                tmp[static_cast<size_t>(y) * kHSize + x] = sum * kInvWin;
                const uint32_t xRem = (x - static_cast<uint32_t>(kBlurR)) & (kHSize - 1u);
                const uint32_t xAdd = (x + static_cast<uint32_t>(kBlurR) + 1u) & (kHSize - 1u);
                sum += row[xAdd] - row[xRem];
            }
        }
        for (uint32_t x = 0; x < kHSize; ++x)
        {
            float sum = 0.0f;
            for (int k = -kBlurR; k <= kBlurR; ++k)
                sum += tmp[static_cast<size_t>(static_cast<uint32_t>(k) & (kHSize - 1u)) * kHSize + x];
            for (uint32_t y = 0; y < kHSize; ++y)
            {
                blur[static_cast<size_t>(y) * kHSize + x] = sum * kInvWin;
                const uint32_t yRem = (y - static_cast<uint32_t>(kBlurR)) & (kHSize - 1u);
                const uint32_t yAdd = (y + static_cast<uint32_t>(kBlurR) + 1u) & (kHSize - 1u);
                sum += tmp[static_cast<size_t>(yAdd) * kHSize + x] - tmp[static_cast<size_t>(yRem) * kHSize + x];
            }
        }

        // Subtract wide blur, then wrapping separable Gaussian relative to source texel size
        for (size_t i = 0; i < tmp.size(); ++i)
            tmp[i] = lum[i] - blur[i];

        const float sigma = std::clamp(0.6f * 256.0f / static_cast<float>(std::min(srcW, srcH)), 0.8f, 4.0f);
        const int gRad = std::max(1, static_cast<int>(std::ceil(2.5f * sigma)));
        std::vector<float> gKernel(static_cast<size_t>(gRad * 2 + 1), 0.0f);
        float gSum = 0.0f;
        const float inv2Sig2 = 0.5f / (sigma * sigma);
        for (int k = -gRad; k <= gRad; ++k)
        {
            const float w = std::exp(-static_cast<float>(k * k) * inv2Sig2);
            gKernel[static_cast<size_t>(k + gRad)] = w;
            gSum += w;
        }
        for (float &w : gKernel)
            w /= gSum;

        for (uint32_t y = 0; y < kHSize; ++y)
        {
            const float *row = &tmp[static_cast<size_t>(y) * kHSize];
            for (uint32_t x = 0; x < kHSize; ++x)
            {
                float s = 0.0f;
                for (int k = -gRad; k <= gRad; ++k)
                    s += row[(x + static_cast<uint32_t>(k)) & (kHSize - 1u)] * gKernel[static_cast<size_t>(k + gRad)];
                blur[static_cast<size_t>(y) * kHSize + x] = s;
            }
        }

        std::vector<float> hp(static_cast<size_t>(kHSize) * kHSize, 0.0f);
        double sumHp = 0.0, sumHp2 = 0.0;
        for (uint32_t y = 0; y < kHSize; ++y)
        {
            for (uint32_t x = 0; x < kHSize; ++x)
            {
                float v = 0.0f;
                for (int k = -gRad; k <= gRad; ++k)
                {
                    const uint32_t yy = (y + static_cast<uint32_t>(k)) & (kHSize - 1u);
                    v += blur[static_cast<size_t>(yy) * kHSize + x] * gKernel[static_cast<size_t>(k + gRad)];
                }
                hp[static_cast<size_t>(y) * kHSize + x] = v;
                sumHp += v;
                sumHp2 += static_cast<double>(v) * v;
            }
        }
        const double invN = 1.0 / static_cast<double>(hp.size());
        const double mean = sumHp * invN;
        const float stdDev = static_cast<float>(std::sqrt(std::max(0.0, sumHp2 * invN - mean * mean)));
        if (stdDev > 1e-5f)
        {
            // Attenuate nearly uniform textures so quantization noise is not amplified
            const float amp = stdDev / (stdDev + 0.03f);
            const float scale = (amp * 48.0f) / stdDev;
            for (size_t i = 0; i < hp.size(); ++i)
            {
                const float hVal = std::clamp(128.0f + (hp[i] - static_cast<float>(mean)) * scale, 0.0f, 255.0f);
                heightMap[i] = static_cast<uint8_t>(std::lround(hVal));
            }

            // FEAT-RELIEF2d: thin-gap height map (Hessian ridge response across sigmas 1.8 and 2.8)
            auto gaussianBlur256 = [&](const std::vector<float> &src, float gSig, std::vector<float> &dst) {
                const int rad = std::max(1, static_cast<int>(std::ceil(2.5f * gSig)));
                std::vector<float> kern(static_cast<size_t>(rad * 2 + 1), 0.0f);
                float kSum = 0.0f;
                const float inv2s2 = 0.5f / (gSig * gSig);
                for (int k = -rad; k <= rad; ++k)
                {
                    const float w = std::exp(-static_cast<float>(k * k) * inv2s2);
                    kern[static_cast<size_t>(k + rad)] = w;
                    kSum += w;
                }
                for (float &w : kern) w /= kSum;

                std::vector<float> gTmp(static_cast<size_t>(kHSize) * kHSize, 0.0f);
                for (uint32_t y = 0; y < kHSize; ++y)
                {
                    const float *row = &src[static_cast<size_t>(y) * kHSize];
                    for (uint32_t x = 0; x < kHSize; ++x)
                    {
                        float s = 0.0f;
                        for (int k = -rad; k <= rad; ++k)
                            s += row[(x + static_cast<uint32_t>(k)) & (kHSize - 1u)] * kern[static_cast<size_t>(k + rad)];
                        gTmp[static_cast<size_t>(y) * kHSize + x] = s;
                    }
                }
                dst.resize(static_cast<size_t>(kHSize) * kHSize);
                for (uint32_t y = 0; y < kHSize; ++y)
                {
                    for (uint32_t x = 0; x < kHSize; ++x)
                    {
                        float s = 0.0f;
                        for (int k = -rad; k <= rad; ++k)
                        {
                            const uint32_t yy = (y + static_cast<uint32_t>(k)) & (kHSize - 1u);
                            s += gTmp[static_cast<size_t>(yy) * kHSize + x] * kern[static_cast<size_t>(k + rad)];
                        }
                        dst[static_cast<size_t>(y) * kHSize + x] = s;
                    }
                }
            };

            auto computePolarityResp = [&](float pol, std::vector<float> &outR) {
                std::vector<float> pHp(hp.size());
                for (size_t i = 0; i < hp.size(); ++i)
                    pHp[i] = pol * hp[i];
                outR.assign(hp.size(), 0.0f);
                const float sigmas[2] = {1.8f, 2.8f};
                std::vector<float> g;
                for (float sig : sigmas)
                {
                    gaussianBlur256(pHp, sig, g);
                    const float sig2 = sig * sig;
                    for (uint32_t y = 0; y < kHSize; ++y)
                    {
                        const uint32_t ym = (y - 1u) & (kHSize - 1u);
                        const uint32_t yp = (y + 1u) & (kHSize - 1u);
                        for (uint32_t x = 0; x < kHSize; ++x)
                        {
                            const uint32_t xm = (x - 1u) & (kHSize - 1u);
                            const uint32_t xp = (x + 1u) & (kHSize - 1u);
                            const size_t idx = static_cast<size_t>(y) * kHSize + x;
                            const float g0 = g[idx];
                            const float xx = g[static_cast<size_t>(y) * kHSize + xp] + g[static_cast<size_t>(y) * kHSize + xm] - 2.0f * g0;
                            const float yy = g[static_cast<size_t>(yp) * kHSize + x] + g[static_cast<size_t>(ym) * kHSize + x] - 2.0f * g0;
                            const float xy = (g[static_cast<size_t>(yp) * kHSize + xp] - g[static_cast<size_t>(yp) * kHSize + xm] -
                                              g[static_cast<size_t>(ym) * kHSize + xp] + g[static_cast<size_t>(ym) * kHSize + xm]) * 0.25f;
                            const float t = std::sqrt((xx - yy) * (xx - yy) + 4.0f * xy * xy);
                            const float l1 = 0.5f * (xx + yy + t);
                            const float l2 = 0.5f * (xx + yy - t);
                            const float ratio = std::clamp(std::max(l2, 0.0f) / std::max(l1, 1e-9f), 0.0f, 1.0f);
                            const float resp = std::max(l1, 0.0f) * (1.0f - ratio) * sig2;
                            outR[idx] = std::max(outR[idx], resp);
                        }
                    }
                }
            };

            auto percentile = [](std::vector<float> copy, float p) -> float {
                if (copy.empty()) return 0.0f;
                const size_t k = std::min(copy.size() - 1u, static_cast<size_t>(p * static_cast<float>(copy.size() - 1u)));
                std::nth_element(copy.begin(), copy.begin() + static_cast<ptrdiff_t>(k), copy.end());
                return copy[k];
            };

            std::vector<float> rDark, rLight;
            computePolarityResp(1.0f, rDark);
            computePolarityResp(-1.0f, rLight);
            const float p93Dark = percentile(rDark, 0.93f);
            const float p93Light = percentile(rLight, 0.93f);
            const std::vector<float> &R = (p93Light > 1.4f * p93Dark) ? rLight : rDark;

            const float aPct = percentile(R, 0.60f);
            const float bPct = percentile(R, 0.95f);
            const float denom = std::max(bPct - aPct, 1e-6f);
            std::vector<float> line(R.size(), 0.0f);
            for (size_t i = 0; i < R.size(); ++i)
                line[i] = std::clamp((R[i] - aPct) / denom, 0.0f, 1.0f);

            std::vector<float> lineBlur;
            gaussianBlur256(line, 1.5f, lineBlur);
            for (size_t i = 0; i < lineBlur.size(); ++i)
            {
                const float z = 1.0f - lineBlur[i];
                const float gVal = std::clamp(128.0f + 115.0f * amp * (z - 0.8f), 0.0f, 255.0f);
                gapMap[i] = static_cast<uint8_t>(std::lround(gVal));
            }
        }
    }

    uint32_t curW = width;
    uint32_t curH = height;
    while (curW > 64u || curH > 64u) {
        const uint32_t nextW = (curW > 64u) ? std::max(1u, curW / 2u) : curW;
        const uint32_t nextH = (curH > 64u) ? std::max(1u, curH / 2u) : curH;
        const uint32_t sx = (curW > 64u) ? 2u : 1u;
        const uint32_t sy = (curH > 64u) ? 2u : 1u;
        std::vector<uint8_t> nextRgb(static_cast<size_t>(nextW) * nextH * 3u, 0u);
        for (uint32_t y = 0; y < nextH; ++y) {
            for (uint32_t x = 0; x < nextW; ++x) {
                uint32_t sr = 0, sg = 0, sb = 0, cnt = 0;
                for (uint32_t dy = 0; dy < sy; ++dy) {
                    const uint32_t py = std::min(y * sy + dy, curH - 1u);
                    for (uint32_t dx = 0; dx < sx; ++dx) {
                        const uint32_t px = std::min(x * sx + dx, curW - 1u);
                        const size_t off = (static_cast<size_t>(py) * curW + px) * 3u;
                        sr += rgb[off + 0u];
                        sg += rgb[off + 1u];
                        sb += rgb[off + 2u];
                        ++cnt;
                    }
                }
                const size_t dst = (static_cast<size_t>(y) * nextW + x) * 3u;
                nextRgb[dst + 0u] = static_cast<uint8_t>(sr / cnt);
                nextRgb[dst + 1u] = static_cast<uint8_t>(sg / cnt);
                nextRgb[dst + 2u] = static_cast<uint8_t>(sb / cnt);
            }
        }
        rgb = std::move(nextRgb);
        curW = nextW;
        curH = nextH;
    }

    auto tex = std::make_shared<RdSceneryTexture>();
    tex->width = curW;
    tex->height = curH;
    tex->rgb = std::move(rgb);
    tex->heightSize = 256u; // FEAT-RELIEF
    tex->heightMap = std::move(heightMap); // FEAT-RELIEF
    tex->gapMap = std::move(gapMap); // FEAT-RELIEF2d
    return tex;
}

} // namespace

size_t RdScenery::triangleCount() const {
    size_t total = 0;
    for (const auto &p : pieces) {
        total += p.indices.size() / 3u;
    }
    return total;
}

bool rdSceneryDecode(const uint8_t *rdram, size_t size, RdScenery &out) {
    out.pieces.clear();
    out.shadowModels.clear(); // FEAT-SCN5
    out.actors.clear(); // FEAT-SCN8
    out.textures.clear(); // FEAT-GRASSTEX
    out.missingTextures = 0; // FEAT-GRASSTEX
    out.excludedCastTriangles = 0; // FIX-SCN19
    out.layoutHash = 0;
    out.matrixHash = 0;
    if (!rdram || size < kRecordStart + 0x100u) return false;

    static std::unordered_map<std::string, TexTableEntry> s_texTable; // FEAT-GRASSTEX
    static std::unordered_map<std::string, std::pair<uint32_t, std::shared_ptr<const RdSceneryTexture>>> s_texCache; // FEAT-GRASSTEX
    bool scannedThisDecode = false; // FEAT-GRASSTEX
    std::unordered_map<std::string, int16_t> outTexByName; // FEAT-GRASSTEX
    std::unordered_set<std::string> missingNames; // FEAT-GRASSTEX

    auto resolveMatTex = [&](const MatInfo &m) -> int16_t { // FEAT-GRASSTEX
        if (m.name.empty()) return -1;
        auto itOut = outTexByName.find(m.name);
        if (itOut != outTexByName.end()) return itOut->second;
        if (missingNames.count(m.name) != 0u) return -1;

        auto itTab = s_texTable.find(m.name);
        if ((itTab == s_texTable.end() || !texEntryMatches(rdram, size, m.name, itTab->second)) && !scannedThisDecode) {
            scanTexTable(rdram, size, s_texTable);
            scannedThisDecode = true;
            itTab = s_texTable.find(m.name);
        }
        if (itTab == s_texTable.end() || !texEntryMatches(rdram, size, m.name, itTab->second)) {
            missingNames.insert(m.name);
            ++out.missingTextures;
            outTexByName[m.name] = -1;
            return -1;
        }
        const uint32_t tim2Ptr = itTab->second.tim2Ptr;
        std::shared_ptr<const RdSceneryTexture> tex;
        auto itCache = s_texCache.find(m.name);
        if (itCache != s_texCache.end() && itCache->second.first == tim2Ptr) {
            tex = itCache->second.second;
        } else {
            tex = decodeTim2Box64(rdram, size, tim2Ptr);
            if (tex) {
                s_texCache[m.name] = {tim2Ptr, tex};
            }
        }
        if (!tex) {
            missingNames.insert(m.name);
            ++out.missingTextures;
            outTexByName[m.name] = -1;
            return -1;
        }
        if (out.textures.size() >= 32767u) return -1;
        const int16_t idx = static_cast<int16_t>(out.textures.size());
        out.textures.push_back(std::move(tex));
        outTexByName[m.name] = idx;
        return idx;
    };

    uint64_t layoutH = 14695981039346656037ull;
    uint64_t matrixH = 14695981039346656037ull;
    size_t totalTriangles = 0;

    std::vector<BatchEntry> batches;
    std::vector<MatInfo> mats; // FEAT-GRASSTEX
    std::unordered_set<uint32_t> seenNodes;
    std::vector<uint8_t> dmaBuf;
    std::vector<Tri> tris;

    const uint32_t scanEnd = static_cast<uint32_t>(std::min<size_t>(kRecordEnd, size - 0x100u + 1u));
    for (uint32_t b = kRecordStart; b < scanEnd; b += 16u) {
        uint32_t cnt = 0, lod = 0, ptrFC = 0;
        if (!readU32(rdram, size, b + 0x40u, cnt) ||
            !readU32(rdram, size, b + 0x3Cu, lod) ||
            !readU32(rdram, size, b + 0xFCu, ptrFC)) {
            continue;
        }
        if (cnt < 1u || cnt > 6u) continue;
        if (lod <= kRecordStart || lod >= kMaxPtr || (lod % 16u) != 0) continue;
        if (ptrFC <= kMinPtr || ptrFC >= kMaxPtr) continue;

        bool lodOk = true;
        uint32_t firstModel = 0;
        for (uint32_t i = 0; i < cnt; ++i) {
            const uint32_t e = lod + i * 0x80u;
            if (e > size || size - e < 0x80u) {
                lodOk = false;
                break;
            }
            float lo = 0.0f, hi = 0.0f;
            uint32_t a = 0;
            if (!readF32(rdram, size, e + 0x30u, lo) ||
                !readF32(rdram, size, e + 0x34u, hi) ||
                !readU32(rdram, size, e + 0x04u, a)) {
                lodOk = false;
                break;
            }
            if (!std::isfinite(lo) || !std::isfinite(hi) ||
                lo < 0.0f || lo >= 1e6f || lo >= hi || hi > 1e7f ||
                a <= kMinPtr || a >= kMaxPtr) {
                lodOk = false;
                break;
            }
            if (i == 0u) firstModel = a;
        }
        if (!lodOk) continue;

        uint8_t flag32 = 0;
        float localCenter[3]{}; // FEAT-SCN8
        float radius = 0.0f;
        if (!readU8(rdram, size, b + 0x32u, flag32)) continue; // FEAT-SCN8
        if (!readF32(rdram, size, b + 0xC0u, localCenter[0]) ||
            !readF32(rdram, size, b + 0xC4u, localCenter[1]) ||
            !readF32(rdram, size, b + 0xC8u, localCenter[2]) ||
            !readF32(rdram, size, b + 0xCCu, radius)) {
            continue;
        }

        batches.clear();
        mats.clear(); // FEAT-GRASSTEX
        seenNodes.clear();
        bool hasSkinned = false; // FEAT-SCN4
        uint32_t matCount = 0; // FIX-SCN6
        uint32_t kageMatCount = 0; // FIX-SCN6
        uint32_t waterMatCount = 0; // FIX-SCN19
        walkTree(rdram, size, firstModel + 16u, 0u, seenNodes, batches, hasSkinned, matCount, kageMatCount, waterMatCount, mats, -1, -1); // FEAT-SCN4 FIX-SCN6 FIX-SCN19 FEAT-GRASSTEX
        if (hasSkinned) { // FEAT-SCN8: collect every valid skinned actor regardless of flag32/radius
            if (std::isfinite(localCenter[0]) && std::isfinite(localCenter[1]) &&
                std::isfinite(localCenter[2]) && std::isfinite(radius)) {
                out.actors.push_back(RdSceneryActor{b, {localCenter[0], localCenter[1], localCenter[2]}, radius});
            }
            continue;
        }
        const std::string recName = readTexName(rdram, size, b, 32u); // FEAT-WATER1
        const bool isWaterRec = isWaterRecordName(recName); // FEAT-WATER1
        if (flag32 != 1u || !std::isfinite(radius) || (!isWaterRec && radius > 2000.0f)) continue; // FEAT-SCN8 FEAT-WATER1
        const bool keepPiece = (radius <= 2000.0f); // FEAT-WATER1: keep existing pieces list unchanged

        float W[4][4]{};
        bool matOk = true;
        for (uint32_t r = 0; r < 4u; ++r) {
            for (uint32_t c = 0; c < 4u; ++c) {
                if (!readF32(rdram, size, b + 0x50u + r * 16u + c * 4u, W[r][c]) || !std::isfinite(W[r][c])) {
                    matOk = false;
                    break;
                }
            }
            if (!matOk) break;
        }
        if (!matOk) continue;
        if (isWaterRec && W[3][1] < -50000.0f) // FEAT-WATER1b: restore real Y if hidden in RAM
            W[3][1] += 100000.0f;

        if (matCount > 0u && kageMatCount == matCount) { // FIX-SCN6: pure shadow overlay
            if (std::find(out.shadowModels.begin(), out.shadowModels.end(), firstModel) == out.shadowModels.end()) {
                out.shadowModels.push_back(firstModel);
            }
            continue;
        }
        if (batches.empty()) continue; // FEAT-SCN4

        RdSceneryPiece piece;
        piece.record = b;
        piece.radius = radius;
        piece.noShadowCast = (matCount > 0u && waterMatCount == matCount); // FIX-SCN19
        const size_t savedTotalTriangles = totalTriangles; // FEAT-GRASSTEX2
        std::vector<int32_t> triMatIdx; // FEAT-GRASSTEX2

        for (const BatchEntry &be : batches) {
            const int32_t batchMatIdx = (be.matIdx >= 0 && static_cast<size_t>(be.matIdx) < mats.size()) ? be.matIdx : -1; // FEAT-GRASSTEX2

            dmaBuf.clear();
            runDma(rdram, size, be.ca, 0u, dmaBuf);
            VuMem vu;
            runVif(dmaBuf, vu);

            bool hasAnyPos = false;
            for (uint32_t k = 0x1DCu; k < 0x22Cu; ++k) {
                if (vu.valid[k]) {
                    hasAnyPos = true;
                    break;
                }
            }
            if (!hasAnyPos) continue;

            dmaBuf.clear();
            runDma(rdram, size, be.cb, 0u, dmaBuf);
            tris.clear();
            decodeTris(dmaBuf, tris);
            if (tris.empty()) continue;

            std::array<uint32_t, 80> where;
            where.fill(UINT32_MAX);

            for (const Tri &t : tris) {
                if (t.a >= 80u || t.b >= 80u || t.c >= 80u) continue;
                if (!vu.valid[0x1DCu + t.a] || !vu.valid[0x1DCu + t.b] || !vu.valid[0x1DCu + t.c]) continue;
                if (keepPiece && totalTriangles >= kMaxTotalTriangles) break;

                const uint16_t idx[3] = {t.a, t.b, t.c};
                for (int k = 0; k < 3; ++k) {
                    const uint16_t vi = idx[k];
                    if (where[vi] == UINT32_MAX) {
                        const auto &v = vu.data[0x1DCu + vi];
                        const float px = W[0][0] * v[0] + W[1][0] * v[1] + W[2][0] * v[2] + W[3][0];
                        const float py = W[0][1] * v[0] + W[1][1] * v[1] + W[2][1] * v[2] + W[3][1];
                        const float pz = W[0][2] * v[0] + W[1][2] * v[1] + W[2][2] * v[2] + W[3][2];
                        where[vi] = static_cast<uint32_t>(piece.positions.size() / 3u);
                        piece.positions.push_back(px);
                        piece.positions.push_back(py);
                        piece.positions.push_back(pz);
                    }
                    piece.indices.push_back(where[vi]);
                }
                for (int k = 0; k < 6; ++k) { // FEAT-GRASSTEX
                    piece.uvs.push_back(t.hasUv ? t.uv[k] : 0.0f);
                }
                triMatIdx.push_back(t.hasUv ? batchMatIdx : -1); // FEAT-GRASSTEX2
                if (keepPiece) totalTriangles++;
            }
            if (keepPiece && totalTriangles >= kMaxTotalTriangles) break;
        }

        if (!piece.indices.empty()) {
            if (!piece.positions.empty() && // FEAT-GRASSTEX2: drop template models placed at origin outside their bounding sphere
                std::isfinite(localCenter[0]) && std::isfinite(localCenter[1]) &&
                std::isfinite(localCenter[2]) && radius >= 0.0f) {
                const float cx = W[0][0] * localCenter[0] + W[1][0] * localCenter[1] + W[2][0] * localCenter[2] + W[3][0];
                const float cy = W[0][1] * localCenter[0] + W[1][1] * localCenter[1] + W[2][1] * localCenter[2] + W[3][1];
                const float cz = W[0][2] * localCenter[0] + W[1][2] * localCenter[1] + W[2][2] * localCenter[2] + W[3][2];
                const float maxDist = radius * 1.05f + 1.0f;
                const float maxDistSq = maxDist * maxDist;
                bool anyInSphere = false;
                for (size_t vi = 0; vi + 2u < piece.positions.size(); vi += 3u) {
                    const float dx = piece.positions[vi + 0u] - cx;
                    const float dy = piece.positions[vi + 1u] - cy;
                    const float dz = piece.positions[vi + 2u] - cz;
                    if (dx * dx + dy * dy + dz * dz <= maxDistSq) {
                        anyInSphere = true;
                        break;
                    }
                }
                if (!anyInSphere) {
                    totalTriangles = savedTotalTriangles;
                    continue;
                }
            }

            std::vector<int16_t> matTex(mats.size(), -2); // FEAT-GRASSTEX2: resolve textures only for kept pieces
            piece.triTex.reserve(triMatIdx.size());
            for (int32_t mIdx : triMatIdx) {
                if (mIdx < 0) {
                    piece.triTex.push_back(-1);
                } else {
                    if (matTex[mIdx] == -2) {
                        matTex[mIdx] = resolveMatTex(mats[mIdx]);
                    }
                    piece.triTex.push_back(matTex[mIdx]);
                }
            }

            if (isWaterRec) { // FEAT-WATER1 FEAT-WATER2
                RdWaterPiece wp;
                wp.piece = piece;
                wp.name = recName;
                wp.origFlag32 = flag32;
                std::string low;
                low.reserve(recName.size());
                for (char ch : recName) {
                    const unsigned char u = static_cast<unsigned char>(ch);
                    low.push_back((u >= 'A' && u <= 'Z') ? static_cast<char>(u + ('a' - 'A')) : ch);
                }
                wp.isFoam = (low.find("nami") != std::string::npos);
                out.water.push_back(std::move(wp));
            }
            if (keepPiece) {
                const size_t triCount = piece.indices.size() / 3u;
                if (piece.noShadowCast) { // FIX-SCN19
                    out.excludedCastTriangles += triCount;
                }
                layoutH = fnv1aMix(layoutH, b);
                layoutH = fnv1aMix(layoutH, firstModel);
                layoutH = fnv1aMix(layoutH, triCount);
                for (uint32_t r = 0; r < 4u; ++r) {
                    for (uint32_t c = 0; c < 4u; ++c) {
                        uint32_t bits = 0;
                        std::memcpy(&bits, &W[r][c], 4);
                        matrixH = fnv1aMix(matrixH, bits);
                    }
                }
                out.pieces.push_back(std::move(piece));
            }
        }
        if (totalTriangles >= kMaxTotalTriangles) break;
    }

    if (out.pieces.empty() && out.water.empty()) return false;
    for (uint32_t m : out.shadowModels) { // FEAT-SCN5
        layoutH = fnv1aMix(layoutH, m);
    }
    for (const RdSceneryActor &a : out.actors) { // FEAT-SCN8
        layoutH = fnv1aMix(layoutH, a.record);
    }
    out.layoutHash = layoutH;
    out.matrixHash = matrixH;
    if (!out.water.empty()) { // FEAT-WATER1: log once per layout
        extern void ps2xSafeLog(const char *fmt, ...);
        static uint64_t s_loggedWaterLayout = 0u;
        if (s_loggedWaterLayout != layoutH) {
            s_loggedWaterLayout = layoutH;
            for (const RdWaterPiece &wp : out.water) {
                float yMin = 0.0f, yMax = 0.0f;
                if (wp.piece.positions.size() >= 3u) {
                    yMin = yMax = wp.piece.positions[1];
                    for (size_t vi = 4u; vi < wp.piece.positions.size(); vi += 3u) {
                        yMin = std::min(yMin, wp.piece.positions[vi]);
                        yMax = std::max(yMax, wp.piece.positions[vi]);
                    }
                }
                ps2xSafeLog("[water] name=%s record=0x%x radius=%.1f tris=%zu y=[%.2f, %.2f]\n",
                            wp.name.c_str(), wp.piece.record, wp.piece.radius,
                            wp.piece.indices.size() / 3u, yMin, yMax);
            }
        }
    }
    return true;
}
