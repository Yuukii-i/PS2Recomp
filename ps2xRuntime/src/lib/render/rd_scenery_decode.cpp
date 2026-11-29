// FEAT-SCN1
#include "rd_scenery_decode.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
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
    bool operator==(const BatchEntry &o) const {
        return ca == o.ca && nv == o.nv && cb == o.cb;
    }
};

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

void walkTree(const uint8_t *rdram, size_t size, uint32_t node, uint32_t depth,
              std::unordered_set<uint32_t> &seen, std::vector<BatchEntry> &batches,
              bool &hasSkinned, uint32_t &matCount, uint32_t &kageMatCount, uint32_t &waterMatCount) { // FEAT-SCN4 FIX-SCN6 FIX-SCN19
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

    if (typ == 0x25u && extra >= kMinPtr && extra < size) { // FIX-SCN6: material node
        matCount++;
        if (hasKageName(rdram, size, extra)) {
            kageMatCount++;
        }
        if (hasWaterName(rdram, size, extra)) { // FIX-SCN19
            waterMatCount++;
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
                BatchEntry be{ca, info >> 8, cb};
                if (std::find(batches.begin(), batches.end(), be) == batches.end()) {
                    batches.push_back(be);
                }
            }
        }
    }

    if (n > 0 && n < 5000u && validPtr(size, kids)) {
        for (uint32_t i = 0; i < n; ++i) {
            if (hasSkinned || seen.size() >= kMaxTreeNodes) break; // FEAT-SCN4
            walkTree(rdram, size, kids + i * 16u, depth + 1u, seen, batches, hasSkinned, matCount, kageMatCount, waterMatCount); // FEAT-SCN4 FIX-SCN6 FIX-SCN19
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
};

void decodeTris(const std::vector<uint8_t> &buf, std::vector<Tri> &tris) {
    static constexpr uint32_t kVlTable[4] = {32u, 16u, 8u, 5u};
    size_t i = 0;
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
            const size_t bits = ((cmd & 0xFu) == 0xFu) ? (static_cast<size_t>(16u) * m / 8u)
                                                        : (static_cast<size_t>(vn) * vl * m);
            const size_t sizeBytes = ((bits + 31u) / 32u) * 4u;

            if (m == n && vl == 16u && vn == 2u && (imm & 0x3FFu) == 3u) {
                if (i + static_cast<size_t>(n) * 4u <= buf.size()) {
                    std::vector<uint16_t> h(static_cast<size_t>(n) * 2u);
                    std::memcpy(h.data(), buf.data() + i, static_cast<size_t>(n) * 4u);
                    uint32_t k = n;
                    const uint32_t minK = (n > 3u) ? (n - 3u) : 0u;
                    while (k > minK && h[2u * k - 2u] == 0 && h[2u * k - 1u] == 0) {
                        --k;
                    }
                    for (uint32_t j = 2u; j < k; ++j) {
                        const uint16_t xj = h[2u * j];
                        if ((xj & 0x8000u) == 0) {
                            uint16_t t0 = h[2u * (j - 2u)] & 0x7FFFu;
                            uint16_t t1 = h[2u * (j - 1u)] & 0x7FFFu;
                            const uint16_t t2 = xj & 0x7FFFu;
                            if (j & 1u) std::swap(t0, t1);
                            if (t0 != t1 && t1 != t2 && t0 != t2) {
                                tris.push_back(Tri{t0, t1, t2});
                            }
                        }
                    }
                }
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
    out.excludedCastTriangles = 0; // FIX-SCN19
    out.layoutHash = 0;
    out.matrixHash = 0;
    if (!rdram || size < kRecordStart + 0x100u) return false;

    uint64_t layoutH = 14695981039346656037ull;
    uint64_t matrixH = 14695981039346656037ull;
    size_t totalTriangles = 0;

    std::vector<BatchEntry> batches;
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
        seenNodes.clear();
        bool hasSkinned = false; // FEAT-SCN4
        uint32_t matCount = 0; // FIX-SCN6
        uint32_t kageMatCount = 0; // FIX-SCN6
        uint32_t waterMatCount = 0; // FIX-SCN19
        walkTree(rdram, size, firstModel + 16u, 0u, seenNodes, batches, hasSkinned, matCount, kageMatCount, waterMatCount); // FEAT-SCN4 FIX-SCN6 FIX-SCN19
        if (hasSkinned) { // FEAT-SCN8: collect every valid skinned actor regardless of flag32/radius
            if (std::isfinite(localCenter[0]) && std::isfinite(localCenter[1]) &&
                std::isfinite(localCenter[2]) && std::isfinite(radius)) {
                out.actors.push_back(RdSceneryActor{b, {localCenter[0], localCenter[1], localCenter[2]}, radius});
            }
            continue;
        }
        if (flag32 != 1u || !std::isfinite(radius) || radius > 2000.0f) continue; // FEAT-SCN8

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

        for (const BatchEntry &be : batches) {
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
                if (totalTriangles >= kMaxTotalTriangles) break;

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
                totalTriangles++;
            }
            if (totalTriangles >= kMaxTotalTriangles) break;
        }

        if (!piece.indices.empty()) {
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
        if (totalTriangles >= kMaxTotalTriangles) break;
    }

    if (out.pieces.empty()) return false;
    for (uint32_t m : out.shadowModels) { // FEAT-SCN5
        layoutH = fnv1aMix(layoutH, m);
    }
    for (const RdSceneryActor &a : out.actors) { // FEAT-SCN8
        layoutH = fnv1aMix(layoutH, a.record);
    }
    out.layoutHash = layoutH;
    out.matrixHash = matrixH;
    return true;
}
