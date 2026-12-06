// FEAT-ENH3
#include "rd_enhance.h"
#include "rd_lamps.h" // FEAT-LAMP

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

extern void ps2xSafeLog(const char *fmt, ...);

namespace {

enum class ValueType {
    Bool,
    Int, // FEAT-DOF1
    Float,
    Float3,
    Str, // FEAT-T9: char[256] string
};

struct FieldAccessor {
    const char *key;
    ValueType type;
    size_t offset;
};

// Offset helper for RdEnhanceSettings
#define SETTING_FIELD(k, t, m) { k, t, offsetof(RdEnhanceSettings, m) }

static const FieldAccessor kFields[] = {
    // Grade
    SETTING_FIELD("grade.on", ValueType::Bool, grade.on),
    SETTING_FIELD("grade.strength", ValueType::Float, grade.strength),
    SETTING_FIELD("grade.exposure", ValueType::Float, grade.exposure),
    SETTING_FIELD("grade.contrast", ValueType::Float, grade.contrast),
    SETTING_FIELD("grade.saturation", ValueType::Float, grade.saturation),
    SETTING_FIELD("grade.tint", ValueType::Float3, grade.tint),
    SETTING_FIELD("grade.shoulder", ValueType::Float, grade.shoulder), // FEAT-ATMO

    // Bloom
    SETTING_FIELD("bloom.on", ValueType::Bool, bloom.on),
    SETTING_FIELD("bloom.strength", ValueType::Float, bloom.strength),
    SETTING_FIELD("bloom.threshold", ValueType::Float, bloom.threshold),
    SETTING_FIELD("bloom.radius", ValueType::Float, bloom.radius),
    SETTING_FIELD("bloom.knee", ValueType::Float, bloom.knee), // FEAT-ATMO

    // FEAT-T3: Selective glow & character rim light
    SETTING_FIELD("glow.on", ValueType::Bool, glow.on),
    SETTING_FIELD("glow.threshold", ValueType::Float, glow.threshold),
    SETTING_FIELD("glow.knee", ValueType::Float, glow.knee),
    SETTING_FIELD("glow.strength", ValueType::Float, glow.strength),
    SETTING_FIELD("glow.tint", ValueType::Float3, glow.tint),
    SETTING_FIELD("glow.softness", ValueType::Float, glow.softness),
    SETTING_FIELD("rim.on", ValueType::Bool, rim.on),
    SETTING_FIELD("rim.strength", ValueType::Float, rim.strength),
    SETTING_FIELD("rim.width", ValueType::Float, rim.width),
    SETTING_FIELD("rim.color", ValueType::Float3, rim.color),
    SETTING_FIELD("rim.sky", ValueType::Bool, rim.sky),

    // Fog
    SETTING_FIELD("fog.on", ValueType::Bool, fog.on),
    SETTING_FIELD("fog.strength", ValueType::Float, fog.strength),
    SETTING_FIELD("fog.color", ValueType::Float3, fog.color),
    SETTING_FIELD("fog.start", ValueType::Float, fog.start),
    SETTING_FIELD("fog.end", ValueType::Float, fog.end),
    SETTING_FIELD("fog.height", ValueType::Float, fog.height),
    SETTING_FIELD("fog.falloff", ValueType::Float, fog.falloff),
    SETTING_FIELD("fog.sky", ValueType::Float, fog.sky),
    SETTING_FIELD("fog.suncolor", ValueType::Float3, fog.sunColor), // FEAT-ATMO
    SETTING_FIELD("fog.sunamount", ValueType::Float, fog.sunAmount), // FEAT-ATMO
    SETTING_FIELD("fog.sunpower", ValueType::Float, fog.sunPower), // FEAT-ATMO

    // AO
    SETTING_FIELD("ao.on", ValueType::Bool, ao.on),
    SETTING_FIELD("ao.strength", ValueType::Float, ao.strength),
    SETTING_FIELD("ao.radius", ValueType::Float, ao.radius),
    SETTING_FIELD("ao.bias", ValueType::Float, ao.bias),

    // DOF
    SETTING_FIELD("dof.on", ValueType::Bool, dof.on),
    SETTING_FIELD("dof.strength", ValueType::Float, dof.strength),
    SETTING_FIELD("dof.focus", ValueType::Float, dof.focus),
    SETTING_FIELD("dof.range", ValueType::Float, dof.range),
    SETTING_FIELD("dof.blur", ValueType::Float, dof.blur),
    SETTING_FIELD("dof.mode", ValueType::Int, dof.mode), // FEAT-DOF1
    SETTING_FIELD("dof.highlights", ValueType::Float, dof.highlights), // FEAT-DOF1

    // Shafts
    SETTING_FIELD("shafts.on", ValueType::Bool, shafts.on),
    SETTING_FIELD("shafts.strength", ValueType::Float, shafts.strength),
    SETTING_FIELD("shafts.length", ValueType::Float, shafts.length),
    SETTING_FIELD("shafts.decay", ValueType::Float, shafts.decay),
    SETTING_FIELD("shafts.near", ValueType::Float, shafts.nearCut), // FIX-SHAFT2

    // FEAT-ATMO: shadow-map light rays
    SETTING_FIELD("rays.on", ValueType::Bool, rays.on),
    SETTING_FIELD("rays.strength", ValueType::Float, rays.strength),
    SETTING_FIELD("rays.distance", ValueType::Float, rays.distance),
    SETTING_FIELD("rays.color", ValueType::Float3, rays.color),
    SETTING_FIELD("rays.focus", ValueType::Float, rays.focus), // FIX-ATMO2
    SETTING_FIELD("rays.sky", ValueType::Float, rays.sky),     // FIX-ATMO2
    SETTING_FIELD("rays.side", ValueType::Float, rays.side),         // FIX-SHAFT2
    SETTING_FIELD("rays.contrast", ValueType::Float, rays.contrast), // FIX-SHAFT2

    // FEAT-ENH4: sun shadows
    SETTING_FIELD("shadows.on", ValueType::Bool, shadows.on),
    SETTING_FIELD("shadows.strength", ValueType::Float, shadows.strength),
    SETTING_FIELD("shadows.length", ValueType::Float, shadows.length),
    SETTING_FIELD("shadows.softness", ValueType::Float, shadows.softness),

    // FEAT-LIGHT1: light tint
    SETTING_FIELD("light.on", ValueType::Bool, light.on),
    SETTING_FIELD("light.strength", ValueType::Float, light.strength),
    SETTING_FIELD("light.sun", ValueType::Float3, light.sun),
    SETTING_FIELD("light.shade", ValueType::Float3, light.shade),

    // Sun / Ambient
    SETTING_FIELD("sun.dir", ValueType::Float3, sunDir),
    SETTING_FIELD("sun.color", ValueType::Float3, sunColor),
    SETTING_FIELD("ambient", ValueType::Float3, ambient),

    // FEAT-NIGHT: world light
    SETTING_FIELD("world.brightness", ValueType::Float, world.brightness),
    SETTING_FIELD("world.tint", ValueType::Float3, world.tint),
    SETTING_FIELD("world.sky", ValueType::Float, world.sky),

    // FEAT-T111: true darkness mode
    SETTING_FIELD("dark.on", ValueType::Bool, dark.on),
    SETTING_FIELD("dark.strength", ValueType::Float, dark.strength),
    SETTING_FIELD("dark.color", ValueType::Float3, dark.color),
    SETTING_FIELD("dark.keepbright", ValueType::Float, dark.keepbright),

    // FEAT-MIST: painted fog
    SETTING_FIELD("mist.on", ValueType::Bool, mist.on),
    SETTING_FIELD("mist.wisp", ValueType::Float, mist.wisp),
    SETTING_FIELD("mist.speed", ValueType::Float, mist.speed),
    SETTING_FIELD("mist.angle", ValueType::Float, mist.angle),
    SETTING_FIELD("mist.breath", ValueType::Float, mist.breath),
    SETTING_FIELD("mist.steps", ValueType::Float, mist.steps),

    // FEAT-FORM: surface-direction shading
    SETTING_FIELD("form.strength", ValueType::Float, form.strength),
    SETTING_FIELD("form.smooth", ValueType::Float, form.smooth),
    SETTING_FIELD("form.skycolor", ValueType::Float3, form.skyColor),
    SETTING_FIELD("form.groundcolor", ValueType::Float3, form.groundColor),
    SETTING_FIELD("form.sun", ValueType::Float, form.sun),

    // FEAT-GRASS: painted grass
    SETTING_FIELD("grass.on", ValueType::Bool, grass.on),
    SETTING_FIELD("grass.distance", ValueType::Float, grass.distance),
    SETTING_FIELD("grass.density", ValueType::Float, grass.density),
    SETTING_FIELD("grass.shine", ValueType::Float, grass.shine),               // FEAT-GRASSLOOK
    SETTING_FIELD("grass.gloss", ValueType::Float, grass.gloss),               // FEAT-GRASSLOOK
    SETTING_FIELD("grass.translucency", ValueType::Float, grass.translucency), // FEAT-GRASSLOOK
    SETTING_FIELD("grass.rootblend", ValueType::Float, grass.rootBlend),       // FEAT-GRASSLOOK
    SETTING_FIELD("grass.tipbright", ValueType::Float, grass.tipBright),       // FEAT-GRASSLOOK
    SETTING_FIELD("grass.pushstrength", ValueType::Float, grass.pushStrength), // FEAT-GRASSPUSH
    SETTING_FIELD("grass.pushreach", ValueType::Float, grass.pushReach),       // FEAT-GRASSPUSH
    SETTING_FIELD("grass.pushspeed", ValueType::Float, grass.pushSpeed),       // FEAT-GRASSPUSH
    SETTING_FIELD("grass.pushwobble", ValueType::Float, grass.pushWobble),     // FEAT-GRASSPUSH
    SETTING_FIELD("wind.strength", ValueType::Float, wind.strength),           // FEAT-GRASSLOOK
    SETTING_FIELD("wind.softness", ValueType::Float, wind.softness),           // FEAT-WIND2
    SETTING_FIELD("wind.speed", ValueType::Float, wind.speed),                 // FEAT-GRASSLOOK
    SETTING_FIELD("wind.angle", ValueType::Float, wind.angle),                 // FEAT-GRASSLOOK
    SETTING_FIELD("wind.gust", ValueType::Float, wind.gust),                   // FEAT-GRASSLOOK
    SETTING_FIELD("wind.gustsize", ValueType::Float, wind.gustSize),           // FEAT-WIND2
    SETTING_FIELD("wind.lull", ValueType::Float, wind.lull),                   // FEAT-WIND2

    // FEAT-OURSUN: visible sun / moon
    SETTING_FIELD("skysun.on", ValueType::Bool, skySun.on),
    SETTING_FIELD("skysun.size", ValueType::Float, skySun.size),
    SETTING_FIELD("skysun.color", ValueType::Float3, skySun.color),
    SETTING_FIELD("skysun.glow", ValueType::Float, skySun.glow),

    // FEAT-VOLFOG: volumetric fog & cloud layer
    SETTING_FIELD("fogv.on", ValueType::Bool, fogv.on),
    SETTING_FIELD("fogv.density", ValueType::Float, fogv.density),
    SETTING_FIELD("fogv.start", ValueType::Float, fogv.start),
    SETTING_FIELD("fogv.base", ValueType::Float, fogv.base),
    SETTING_FIELD("fogv.falloff", ValueType::Float, fogv.falloff),
    SETTING_FIELD("fogv.range", ValueType::Float, fogv.range),
    SETTING_FIELD("fogv.color", ValueType::Float3, fogv.color),
    SETTING_FIELD("fogv.suncolor", ValueType::Float3, fogv.sunColor),
    SETTING_FIELD("fogv.sunamount", ValueType::Float, fogv.sunAmount),
    SETTING_FIELD("fogv.sunfocus", ValueType::Float, fogv.sunFocus),
    SETTING_FIELD("fogv.sky", ValueType::Float, fogv.sky), // FEAT-VOLFOG2
    SETTING_FIELD("fogv.lampamount", ValueType::Float, fogv.lampAmount), // FEAT-VOLFOG3
    SETTING_FIELD("fog.preset", ValueType::Int, fogv.preset), // FEAT-T8
    SETTING_FIELD("fog.res", ValueType::Int, fogv.res), // FEAT-T8
    SETTING_FIELD("fog.steps", ValueType::Int, fogv.steps), // FEAT-T8
    SETTING_FIELD("fogv.layer.on", ValueType::Bool, fogv.layer.on),
    SETTING_FIELD("fogv.layer.top", ValueType::Float, fogv.layer.top),
    SETTING_FIELD("fogv.layer.soft", ValueType::Float, fogv.layer.soft),
    SETTING_FIELD("fogv.layer.density", ValueType::Float, fogv.layer.density),
    SETTING_FIELD("fogv.layer.billow", ValueType::Float, fogv.layer.billow),
    SETTING_FIELD("fogv.layer.size", ValueType::Float, fogv.layer.size),
    SETTING_FIELD("fogv.layer.speed", ValueType::Float, fogv.layer.speed),

    // FEAT-BEAMRAYS: beam look
    SETTING_FIELD("beams.rays", ValueType::Float, beams.rays),
    SETTING_FIELD("beams.count", ValueType::Float, beams.count),
    SETTING_FIELD("beams.softness", ValueType::Float, beams.softness),
    SETTING_FIELD("beams.shimmer", ValueType::Float, beams.shimmer),

    // FEAT-BOUNCE FEAT-BOUNCE2
    SETTING_FIELD("bounce.on", ValueType::Bool, bounce.on),
    SETTING_FIELD("bounce.strength", ValueType::Float, bounce.strength),
    SETTING_FIELD("bounce.sat", ValueType::Float, bounce.sat),
    SETTING_FIELD("bounce.sky", ValueType::Float, bounce.sky),

    // FEAT-RELIEF FEAT-RELIEF2 FEAT-RELIEF2b FEAT-RELIEF2d
    SETTING_FIELD("relief.on", ValueType::Bool, relief.on),
    SETTING_FIELD("relief.depth", ValueType::Float, relief.depth),
    SETTING_FIELD("relief.distance", ValueType::Float, relief.distance),
    SETTING_FIELD("relief.strength", ValueType::Float, relief.strength),
    SETTING_FIELD("relief.cavity", ValueType::Float, relief.cavity),
    SETTING_FIELD("relief.smooth", ValueType::Float, relief.smooth),
    SETTING_FIELD("relief.flat", ValueType::Float, relief.flat),

    // FEAT-WATER2
    SETTING_FIELD("water.on", ValueType::Bool, water.on),
    SETTING_FIELD("water.offset", ValueType::Float, water.offset),
    SETTING_FIELD("water.shallow", ValueType::Float3, water.shallow),
    SETTING_FIELD("water.deep", ValueType::Float3, water.deep),
    SETTING_FIELD("water.clarity", ValueType::Float, water.clarity),
    SETTING_FIELD("water.waves", ValueType::Float, water.waves),
    SETTING_FIELD("water.sparkle", ValueType::Float, water.sparkle),
    SETTING_FIELD("water.sky", ValueType::Float3, water.sky),
    SETTING_FIELD("water.foam", ValueType::Bool, water.foam),
    SETTING_FIELD("water.foamamount", ValueType::Float, water.foamamount), // FEAT-WATER3
    SETTING_FIELD("water.foamwidth", ValueType::Float, water.foamwidth), // FEAT-WATER3c
    SETTING_FIELD("water.runup", ValueType::Float, water.runup), // FEAT-WATER3
    SETTING_FIELD("water.rhythm", ValueType::Float, water.rhythm), // FEAT-WATER3
    SETTING_FIELD("water.wet", ValueType::Float, water.wet), // FEAT-WATER3
    SETTING_FIELD("water.wetsand", ValueType::Float, water.wetsand), // FEAT-T58
    SETTING_FIELD("water.caustics", ValueType::Float, water.caustics), // FEAT-WATER4
    SETTING_FIELD("water.reflect", ValueType::Float, water.reflect), // FEAT-WATER4
    SETTING_FIELD("water.wild", ValueType::Float, water.wild), // FEAT-WATER4c
    SETTING_FIELD("water.react", ValueType::Float, water.react), // FEAT-T6
    SETTING_FIELD("water.reactsize", ValueType::Float, water.reactsize), // FEAT-T6
    SETTING_FIELD("water.reactfoam", ValueType::Float, water.reactfoam), // FEAT-T6
    SETTING_FIELD("water.reactwave", ValueType::Float, water.reactwave), // FEAT-T19
    SETTING_FIELD("water.reactdamp", ValueType::Float, water.reactdamp), // FEAT-T19
    SETTING_FIELD("water.reactdisp", ValueType::Float, water.reactdisp), // FEAT-T19
    SETTING_FIELD("water.splash", ValueType::Float, water.splash), // FEAT-T19
    SETTING_FIELD("water.wind", ValueType::Float, water.wind), // FEAT-T21
    SETTING_FIELD("water.winddir", ValueType::Float, water.winddir), // FEAT-T21
    SETTING_FIELD("water.swellsize", ValueType::Float, water.swellsize), // FEAT-T19
    SETTING_FIELD("water.swellspeed", ValueType::Float, water.swellspeed), // FEAT-T19
    SETTING_FIELD("water.farsun", ValueType::Float, water.farsun), // FEAT-T19
    SETTING_FIELD("water.farchop", ValueType::Float, water.farchop), // FEAT-T19
    SETTING_FIELD("water.farhaze", ValueType::Float, water.farhaze), // FEAT-T19
    SETTING_FIELD("water.farfoam", ValueType::Float, water.farfoam), // FEAT-T21
    SETTING_FIELD("water.farmix", ValueType::Float, water.farmix), // FEAT-T27
    SETTING_FIELD("water.farlines", ValueType::Float, water.farlines), // FEAT-T28 FEAT-T29: legacy
    SETTING_FIELD("water.farheight", ValueType::Float, water.farheight), // FEAT-T29
    SETTING_FIELD("water.shorebend", ValueType::Float, water.shorebend), // FEAT-T30
    SETTING_FIELD("water.shorewaves", ValueType::Float, water.shorewaves), // FEAT-T30
    SETTING_FIELD("water.autorocks", ValueType::Bool, water.autorocks), // FEAT-T30
    SETTING_FIELD("water.obstfoam", ValueType::Float, water.obstfoam), // FEAT-T30
    SETTING_FIELD("water.obstblock", ValueType::Float, water.obstblock), // FEAT-T30
    SETTING_FIELD("water.net", ValueType::Float, water.net), // FEAT-T33
    SETTING_FIELD("water.quality", ValueType::Int, water.quality), // FEAT-T34
    SETTING_FIELD("water.contact", ValueType::Float, water.contact), // FEAT-T34
    SETTING_FIELD("water.detail", ValueType::Float, water.detail), // FEAT-T35
    SETTING_FIELD("water.shorefoam", ValueType::Float, water.shorefoam), // FEAT-T35
    SETTING_FIELD("water.rockfoam", ValueType::Float, water.rockfoam), // FEAT-T35
    SETTING_FIELD("water.seafoam", ValueType::Float, water.seafoam), // FEAT-T35
    SETTING_FIELD("water.spread", ValueType::Float, water.spread), // FEAT-T37
    SETTING_FIELD("water.groups", ValueType::Float, water.groups), // FEAT-T37
    SETTING_FIELD("water.twotone", ValueType::Float, water.twotone), // FEAT-T40
    SETTING_FIELD("water.shorespeed", ValueType::Float, water.shorespeed), // FEAT-T43
    SETTING_FIELD("water.mode", ValueType::Int, water.mode), // FEAT-T43
    SETTING_FIELD("water.crash", ValueType::Float, water.crash), // FEAT-T44
    SETTING_FIELD("water.reflectwave", ValueType::Float, water.reflectwave), // FEAT-T44
    SETTING_FIELD("water.backwash", ValueType::Float, water.backwash), // FEAT-T44
    SETTING_FIELD("water.foamlife", ValueType::Float, water.foamlife), // FEAT-T49
    SETTING_FIELD("water.caustout", ValueType::Float, water.caustout), // FEAT-T7
    SETTING_FIELD("water.cauheight", ValueType::Float, water.cauheight), // FEAT-T7
    SETTING_FIELD("water.caureach", ValueType::Float, water.caureach), // FEAT-T7
    SETTING_FIELD("water.causcale", ValueType::Float, water.causcale), // FEAT-T7
    SETTING_FIELD("water.seethrough", ValueType::Bool, water.seethrough), // FEAT-T60

    // FEAT-T57: live-tunable foam parameters (saved per zone)
    SETTING_FIELD("foam.sandamount", ValueType::Float, foam.sandamount),
    SETTING_FIELD("foam.sandwidth", ValueType::Float, foam.sandwidth),
    SETTING_FIELD("foam.sandlife", ValueType::Float, foam.sandlife),
    SETTING_FIELD("foam.rockamount", ValueType::Float, foam.rockamount),
    SETTING_FIELD("foam.rockreach", ValueType::Float, foam.rockreach),
    SETTING_FIELD("foam.rocklife", ValueType::Float, foam.rocklife),
    SETTING_FIELD("foam.patch", ValueType::Float, foam.patch),
    SETTING_FIELD("foam.holes", ValueType::Float, foam.holes),
    SETTING_FIELD("foam.opacity", ValueType::Float, foam.opacity),
    SETTING_FIELD("foam.coverage", ValueType::Float, foam.coverage),
    SETTING_FIELD("foam.sea", ValueType::Float, foam.sea),

    // FEAT-T9: volumetric clouds
    SETTING_FIELD("clouds.on", ValueType::Bool, clouds.on),
    SETTING_FIELD("clouds.coverage", ValueType::Float, clouds.coverage),
    SETTING_FIELD("clouds.density", ValueType::Float, clouds.density),
    SETTING_FIELD("clouds.base", ValueType::Float, clouds.base),
    SETTING_FIELD("clouds.thickness", ValueType::Float, clouds.thickness),
    SETTING_FIELD("clouds.speed", ValueType::Float, clouds.speed),
    SETTING_FIELD("clouds.dir", ValueType::Float, clouds.dir),
    SETTING_FIELD("clouds.softness", ValueType::Float, clouds.softness),
    SETTING_FIELD("clouds.tint", ValueType::Float3, clouds.tint),
    SETTING_FIELD("clouds.sunlight", ValueType::Float, clouds.sunlight),
    SETTING_FIELD("clouds.hide", ValueType::Str, clouds.hide),

    // FEAT-T10: time of day
    SETTING_FIELD("tod.on", ValueType::Bool, tod.on),
    SETTING_FIELD("tod.hour", ValueType::Float, tod.hour),
    SETTING_FIELD("tod.moonlight", ValueType::Float, tod.moonlight),
    SETTING_FIELD("tod.northyaw", ValueType::Float, tod.northyaw),
    SETTING_FIELD("tod.lampnight", ValueType::Float, tod.lampnight),
    SETTING_FIELD("tod.allow", ValueType::Bool, tod.allow), // FEAT-T11
    SETTING_FIELD("tod.fixedhour", ValueType::Float, tod.fixedhour), // FEAT-T11

    // FEAT-T12: per-zone weather allow flag
    SETTING_FIELD("weather.allow", ValueType::Bool, weather.allow),

    // FEAT-T13: ground reaction (snow/sand trails)
    SETTING_FIELD("ground.type", ValueType::Int, ground.type),
    SETTING_FIELD("ground.depth", ValueType::Float, ground.depth),
    SETTING_FIELD("ground.recover", ValueType::Float, ground.recover),
    SETTING_FIELD("ground.size", ValueType::Float, ground.size),
    SETTING_FIELD("ground.sparkle", ValueType::Float, ground.sparkle),
    SETTING_FIELD("ground.masklum", ValueType::Float, ground.masklum),
    SETTING_FIELD("ground.masksat", ValueType::Float, ground.masksat),
    SETTING_FIELD("ground.maskhue", ValueType::Float, ground.maskhue),

    // FEAT-T14: reflective ground
    SETTING_FIELD("ref.on", ValueType::Bool, ref.on),
    SETTING_FIELD("ref.strength", ValueType::Float, ref.strength),
    SETTING_FIELD("ref.fresnel", ValueType::Float, ref.fresnel),
    SETTING_FIELD("ref.steps", ValueType::Int, ref.steps),
    SETTING_FIELD("ref.rough", ValueType::Float, ref.rough),
    SETTING_FIELD("ref.wetdark", ValueType::Float, ref.wetdark),
};

#undef SETTING_FIELD

static std::string trimString(const std::string &s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        start++;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        end--;
    }
    return s.substr(start, end - start);
}

static bool parseBool(const std::string &val, bool &out) {
    if (val == "1" || val == "true" || val == "TRUE" || val == "on" || val == "ON") {
        out = true;
        return true;
    }
    if (val == "0" || val == "false" || val == "FALSE" || val == "off" || val == "OFF") {
        out = false;
        return true;
    }
    return false;
}

static bool parseFloat(const std::string &val, float &out) {
    if (val.empty()) return false;
    char *end = nullptr;
    float f = std::strtof(val.c_str(), &end);
    if (end == val.c_str() || *end != '\0') return false;
    if (!std::isfinite(f)) return false;
    out = f;
    return true;
}

static bool parseFloat3(const std::string &val, float out[3]) {
    std::stringstream ss(val);
    std::string item;
    float parts[3];
    int count = 0;
    while (std::getline(ss, item, ',')) {
        if (count >= 3) return false;
        std::string trimmed = trimString(item);
        if (!parseFloat(trimmed, parts[count])) return false;
        count++;
    }
    if (count != 3) return false;
    out[0] = parts[0];
    out[1] = parts[1];
    out[2] = parts[2];
    return true;
}

static const FieldAccessor *findField(const std::string &key) {
    for (const auto &f : kFields) {
        if (key == f.key) return &f;
    }
    return nullptr;
}

static bool parseIniFile(const std::filesystem::path &path,
                         std::vector<std::pair<const FieldAccessor *, std::vector<float>>> &outOverrides,
                         int &errLine) {
    std::ifstream file(path);
    if (!file.is_open()) {
        return false;
    }

    std::string line;
    int lineNum = 0;
    while (std::getline(file, line)) {
        lineNum++;
        if (lineNum == 1 && line.compare(0, 3, "\xEF\xBB\xBF") == 0) { // FEAT-ENH3: UTF-8 BOM
            line.erase(0, 3);
        }
        std::string trimmed = trimString(line);
        if (trimmed.empty() || trimmed[0] == '#') {
            continue;
        }

        size_t eqPos = trimmed.find('=');
        if (eqPos == std::string::npos) {
            errLine = lineNum;
            return false;
        }

        std::string key = trimString(trimmed.substr(0, eqPos));
        std::string val = trimString(trimmed.substr(eqPos + 1));

        const FieldAccessor *field = findField(key);
        if (!field) {
            errLine = lineNum;
            return false;
        }

        std::vector<float> values;
        if (field->type == ValueType::Bool) {
            bool bVal = false;
            if (!parseBool(val, bVal)) {
                errLine = lineNum;
                return false;
            }
            values.push_back(bVal ? 1.0f : 0.0f);
        } else if (field->type == ValueType::Int) { // FEAT-DOF1
            const std::string t = trimString(val);
            char *end = nullptr;
            const long iVal = std::strtol(t.c_str(), &end, 10);
            if (t.empty() || !end || *end != '\0') {
                errLine = lineNum;
                return false;
            }
            values.push_back(static_cast<float>(iVal));
        } else if (field->type == ValueType::Float) {
            float fVal = 0.0f;
            if (!parseFloat(val, fVal)) {
                errLine = lineNum;
                return false;
            }
            values.push_back(fVal);
        } else if (field->type == ValueType::Float3) {
            float f3[3] = {};
            if (!parseFloat3(val, f3)) {
                errLine = lineNum;
                return false;
            }
            values.push_back(f3[0]);
            values.push_back(f3[1]);
            values.push_back(f3[2]);
        } else if (field->type == ValueType::Str) { // FEAT-T9
            const std::string t = trimString(val);
            const size_t n = std::min<size_t>(t.size(), 255u);
            values.reserve(n);
            for (size_t si = 0; si < n; ++si)
                values.push_back(static_cast<float>(static_cast<unsigned char>(t[si])));
        }

        outOverrides.emplace_back(field, std::move(values));
    }

    return true;
}

static void applyField(RdEnhanceSettings &settings, const FieldAccessor *field, const std::vector<float> &vals) {
    char *base = reinterpret_cast<char *>(&settings) + field->offset;
    if (field->type == ValueType::Bool) {
        *reinterpret_cast<bool *>(base) = (vals[0] != 0.0f);
    } else if (field->type == ValueType::Int) { // FEAT-DOF1
        *reinterpret_cast<int *>(base) = static_cast<int>(std::lround(vals[0]));
    } else if (field->type == ValueType::Float) {
        *reinterpret_cast<float *>(base) = vals[0];
    } else if (field->type == ValueType::Float3) {
        float *dst = reinterpret_cast<float *>(base);
        dst[0] = vals[0];
        dst[1] = vals[1];
        dst[2] = vals[2];
    } else if (field->type == ValueType::Str) { // FEAT-T9
        const size_t n = std::min<size_t>(vals.size(), 255u);
        for (size_t si = 0; si < n; ++si)
            base[si] = static_cast<char>(static_cast<unsigned char>(vals[si]));
        base[n] = '\0';
    }
}

// Global profile state
static std::mutex g_mutex;
static RdEnhanceSettings g_settings;
static std::string g_stageName;
static std::string g_filesInUse;
static bool g_unsaved = false;

static std::filesystem::file_time_type s_defaultMtime{};
static std::filesystem::file_time_type s_levelMtime{};
static std::filesystem::file_time_type s_stageMtime{};
static bool s_defaultExists = false;
static bool s_levelExists = false;
static bool s_stageExists = false;

static std::chrono::steady_clock::time_point s_lastCheck{};
static bool s_hasInitialized = false;

static std::filesystem::path getEnhDir() {
    const char *envDir = std::getenv("PS2X_ENH_DIR");
    if (envDir && envDir[0] != '\0') {
        return std::filesystem::path(envDir);
    }
    return std::filesystem::path("enhanced/levels");
}

static void reloadProfiles(const std::string &stageName, bool stageChanged) {
    std::filesystem::path baseDir = getEnhDir();
    std::filesystem::path defaultFile = baseDir / "default.ini";

    std::string levelName;
    if (!stageName.empty()) {
        size_t lastUnderscore = stageName.rfind('_');
        if (lastUnderscore != std::string::npos) {
            levelName = stageName.substr(0, lastUnderscore);
        } else {
            levelName = stageName;
        }
    }

    std::filesystem::path levelFile;
    if (!levelName.empty()) {
        levelFile = baseDir / (levelName + ".ini");
    }

    std::filesystem::path stageFile;
    if (!stageName.empty()) {
        stageFile = baseDir / (stageName + ".ini");
    }

    std::error_code ec;
    s_defaultExists = std::filesystem::exists(defaultFile, ec);
    s_defaultMtime = s_defaultExists ? std::filesystem::last_write_time(defaultFile, ec) : std::filesystem::file_time_type{};

    s_levelExists = !levelFile.empty() && std::filesystem::exists(levelFile, ec);
    s_levelMtime = s_levelExists ? std::filesystem::last_write_time(levelFile, ec) : std::filesystem::file_time_type{};

    s_stageExists = !stageFile.empty() && std::filesystem::exists(stageFile, ec);
    s_stageMtime = s_stageExists ? std::filesystem::last_write_time(stageFile, ec) : std::filesystem::file_time_type{};

    std::vector<std::string> appliedFiles;
    std::vector<std::pair<const FieldAccessor *, std::vector<float>>> defaultOverrides;
    std::vector<std::pair<const FieldAccessor *, std::vector<float>>> levelOverrides;
    std::vector<std::pair<const FieldAccessor *, std::vector<float>>> stageOverrides;

    bool defaultOk = true;
    if (s_defaultExists) {
        int errLine = 0;
        if (!parseIniFile(defaultFile, defaultOverrides, errLine)) {
            static std::filesystem::file_time_type s_lastLoggedDefaultMtime{};
            if (s_lastLoggedDefaultMtime != s_defaultMtime) {
                s_lastLoggedDefaultMtime = s_defaultMtime;
                ps2xSafeLog("[enh] profile error %s line %d\n", defaultFile.string().c_str(), errLine);
            }
            defaultOk = false;
            defaultOverrides.clear(); // FEAT-ENH3: never apply a bad file partially
        } else {
            appliedFiles.push_back(defaultFile.string());
        }
    }

    bool levelOk = true;
    if (s_levelExists) {
        int errLine = 0;
        if (!parseIniFile(levelFile, levelOverrides, errLine)) {
            static std::filesystem::file_time_type s_lastLoggedLevelMtime{};
            if (s_lastLoggedLevelMtime != s_levelMtime) {
                s_lastLoggedLevelMtime = s_levelMtime;
                ps2xSafeLog("[enh] profile error %s line %d\n", levelFile.string().c_str(), errLine);
            }
            levelOk = false;
            levelOverrides.clear(); // FEAT-ENH3: never apply a bad file partially
        } else {
            appliedFiles.push_back(levelFile.string());
        }
    }

    bool stageOk = true;
    if (s_stageExists) {
        int errLine = 0;
        if (!parseIniFile(stageFile, stageOverrides, errLine)) {
            static std::filesystem::file_time_type s_lastLoggedStageMtime{};
            if (s_lastLoggedStageMtime != s_stageMtime) {
                s_lastLoggedStageMtime = s_stageMtime;
                ps2xSafeLog("[enh] profile error %s line %d\n", stageFile.string().c_str(), errLine);
            }
            stageOk = false;
            stageOverrides.clear(); // FEAT-ENH3: never apply a bad file partially
        } else {
            appliedFiles.push_back(stageFile.string());
        }
    }

    // FEAT-ENH3: reloading the same stage keeps the last good values if any file is bad.
    // A stage change never carries the old stage's values: bad files are skipped instead.
    if (!stageChanged && (!defaultOk || !levelOk || !stageOk)) {
        return;
    }

    // Build new settings starting from built-in defaults
    RdEnhanceSettings newSettings;

    for (const auto &ov : defaultOverrides) {
        applyField(newSettings, ov.first, ov.second);
    }
    for (const auto &ov : levelOverrides) {
        applyField(newSettings, ov.first, ov.second);
    }
    for (const auto &ov : stageOverrides) {
        applyField(newSettings, ov.first, ov.second);
    }

    g_settings = newSettings;
    g_unsaved = false;

    std::string filesStr;
    for (size_t i = 0; i < appliedFiles.size(); ++i) {
        if (i > 0) filesStr += ", ";
        filesStr += appliedFiles[i];
    }
    g_filesInUse = filesStr;

    ps2xSafeLog("[enh] profile reload %s\n", filesStr.c_str());
}

} // namespace

void ps2xEnhanceProfileTick(const uint8_t *rdram) {
    if (!rdram) return;

    // FEAT-ENH3: read stage name from guest 0x649448 ("/stage/<name>", max 63 chars)
    const char *rawGuest = reinterpret_cast<const char *>(rdram + 0x649448);
    char rawBuf[64] = {};
    size_t rawLen = 0;
    while (rawLen < 63 && rawGuest[rawLen] != '\0') {
        rawBuf[rawLen] = rawGuest[rawLen];
        rawLen++;
    }
    rawBuf[rawLen] = '\0';

    static std::string s_lastRaw;
    static bool s_hasSeenRaw = false;
    std::string rawStr(rawBuf, rawLen);
    if (!s_hasSeenRaw || rawStr != s_lastRaw) {
        s_hasSeenRaw = true;
        s_lastRaw = rawStr;
        std::string printable;
        size_t printLen = std::min(rawLen, static_cast<size_t>(48));
        for (size_t i = 0; i < printLen; ++i) {
            unsigned char c = static_cast<unsigned char>(rawBuf[i]);
            printable.push_back((c >= 32 && c <= 126) ? static_cast<char>(c) : '.');
        }
        ps2xSafeLog("[enh] stagebuf \"%s\"\n", printable.c_str());
    }

    std::string currentStage;
    const char prefix[] = "/stage/";
    const size_t prefixLen = 7;
    if (rawLen > prefixLen && std::strncmp(rawBuf, prefix, prefixLen) == 0) {
        size_t remLen = rawLen - prefixLen;
        if (remLen >= 1 && remLen <= 31) {
            bool valid = true;
            for (size_t i = 0; i < remLen; ++i) {
                char c = rawBuf[prefixLen + i];
                if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) {
                    valid = false;
                    break;
                }
            }
            if (valid) {
                currentStage.assign(rawBuf + prefixLen, remLen);
            }
        }
    }

    auto now = std::chrono::steady_clock::now();
    bool stageChanged = false;
    bool timeToCheck = false;

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (!s_hasInitialized || currentStage != g_stageName) {
            stageChanged = true;
            s_hasInitialized = true;
            g_stageName = currentStage;
            ps2xSafeLog("[enh] stage %s\n", currentStage.c_str());
        }

        if (stageChanged || std::chrono::duration_cast<std::chrono::milliseconds>(now - s_lastCheck).count() >= 1000) {
            timeToCheck = true;
            s_lastCheck = now;
        }

        if (stageChanged) {
            reloadProfiles(g_stageName, true);
            ps2xLampsTick(g_stageName); // FEAT-LAMP
            return;
        }

        if (timeToCheck) {
            ps2xLampsTick(g_stageName); // FEAT-LAMP
            std::filesystem::path baseDir = getEnhDir();
            std::filesystem::path defaultFile = baseDir / "default.ini";

            std::string levelName;
            if (!g_stageName.empty()) {
                size_t lastUnderscore = g_stageName.rfind('_');
                if (lastUnderscore != std::string::npos) {
                    levelName = g_stageName.substr(0, lastUnderscore);
                } else {
                    levelName = g_stageName;
                }
            }

            std::filesystem::path levelFile;
            if (!levelName.empty()) {
                levelFile = baseDir / (levelName + ".ini");
            }

            std::filesystem::path stageFile;
            if (!g_stageName.empty()) {
                stageFile = baseDir / (g_stageName + ".ini");
            }

            std::error_code ec;
            bool defEx = std::filesystem::exists(defaultFile, ec);
            auto defMt = defEx ? std::filesystem::last_write_time(defaultFile, ec) : std::filesystem::file_time_type{};

            bool levEx = !levelFile.empty() && std::filesystem::exists(levelFile, ec);
            auto levMt = levEx ? std::filesystem::last_write_time(levelFile, ec) : std::filesystem::file_time_type{};

            bool stgEx = !stageFile.empty() && std::filesystem::exists(stageFile, ec);
            auto stgMt = stgEx ? std::filesystem::last_write_time(stageFile, ec) : std::filesystem::file_time_type{};

            if (defEx != s_defaultExists || defMt != s_defaultMtime ||
                levEx != s_levelExists || levMt != s_levelMtime ||
                stgEx != s_stageExists || stgMt != s_stageMtime) {
                reloadProfiles(g_stageName, false);
            }
        }
    }
}

RdEnhanceSettings ps2xEnhanceSettings() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_settings;
}

void ps2xEnhanceSetSettings(const RdEnhanceSettings &s) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_settings = s;
    g_unsaved = true;
}

std::string ps2xEnhanceStageName() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_stageName;
}

std::string ps2xEnhanceFilesInUse() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_filesInUse;
}

bool ps2xEnhanceUnsaved() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_unsaved;
}

bool ps2xEnhanceSave(bool wholeLevel) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_stageName.empty()) {
        ps2xSafeLog("[enh] profile save failed: no stage\n");
        return false;
    }

    std::string targetName;
    if (wholeLevel) {
        size_t lastUnderscore = g_stageName.rfind('_');
        if (lastUnderscore != std::string::npos) {
            targetName = g_stageName.substr(0, lastUnderscore);
        } else {
            targetName = g_stageName;
        }
    } else {
        targetName = g_stageName;
    }

    std::filesystem::path dir = getEnhDir();
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        ps2xSafeLog("[enh] profile save failed: create_directories %s error %s\n", dir.string().c_str(), ec.message().c_str());
        return false;
    }

    std::filesystem::path targetFile = dir / (targetName + ".ini");
    std::filesystem::path tempFile = dir / (targetName + ".ini.tmp");

    std::ofstream out(tempFile, std::ios::trunc);
    if (!out.is_open()) {
        ps2xSafeLog("[enh] profile save failed: open temp file %s\n", tempFile.string().c_str());
        return false;
    }

    out << "# Enhanced profile: " << targetName << "\n\n";

    for (const auto &field : kFields) {
        const char *base = reinterpret_cast<const char *>(&g_settings) + field.offset;
        out << field.key << "=";
        if (field.type == ValueType::Bool) {
            out << (*reinterpret_cast<const bool *>(base) ? "1" : "0");
        } else if (field.type == ValueType::Int) { // FEAT-DOF1
            out << *reinterpret_cast<const int *>(base);
        } else if (field.type == ValueType::Float) {
            out << *reinterpret_cast<const float *>(base);
        } else if (field.type == ValueType::Float3) {
            const float *f3 = reinterpret_cast<const float *>(base);
            out << f3[0] << "," << f3[1] << "," << f3[2];
        } else if (field.type == ValueType::Str) { // FEAT-T9
            out << base;
        }
        out << "\n";
    }

    out.close();
    if (out.fail()) {
        ps2xSafeLog("[enh] profile save failed: write error %s\n", tempFile.string().c_str());
        std::filesystem::remove(tempFile, ec);
        return false;
    }

    std::filesystem::rename(tempFile, targetFile, ec);
    if (ec) {
        // Fallback for Windows cross-filesystem or replace
        std::filesystem::copy_file(tempFile, targetFile, std::filesystem::copy_options::overwrite_existing, ec);
        std::error_code ecRemove;
        std::filesystem::remove(tempFile, ecRemove);
        if (ec) {
            ps2xSafeLog("[enh] profile save failed: rename to %s error %s\n", targetFile.string().c_str(), ec.message().c_str());
            return false;
        }
    }

    // FEAT-ENH3: reload now, so the values and "files in use" match what is on disk
    // (a stage file still overrides a level save; level and stage can be the same file).
    g_unsaved = false;
    reloadProfiles(g_stageName, false);
    return true;
}

namespace // FEAT-OURSUN
{
std::mutex g_showSunMutex;
bool g_showOurSun = false;
} // namespace

bool ps2xShowOurSun() // FEAT-OURSUN
{
    std::lock_guard<std::mutex> lock(g_showSunMutex);
    return g_showOurSun;
}

void ps2xSetShowOurSun(bool on) // FEAT-OURSUN
{
    std::lock_guard<std::mutex> lock(g_showSunMutex);
    g_showOurSun = on;
}

void ps2xToggleShowOurSun() // FEAT-OURSUN
{
    std::lock_guard<std::mutex> lock(g_showSunMutex);
    g_showOurSun = !g_showOurSun;
}
