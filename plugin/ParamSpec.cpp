// ROCK-MATE plugin shell — see ParamSpec.h.
#include "ParamSpec.h"
#include <cmath>
#include <cstdio>

namespace rm {
namespace shell {

namespace {
bool valid(int id) { return id >= 0 && id < kNumParams; }
double clampD(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
}

const char* key(int id) { return paramInfo(valid(id) ? id : 0).id; }
const char* hostName(int id) { return paramInfo(valid(id) ? id : 0).name; }
int numSteps(int id) { return valid(id) ? paramInfo(id).numSteps : 0; }
bool isDiscrete(int id) { return numSteps(id) > 0; }
bool isBoolean(int id) { return id == kRun || id == kSolo || id == kBypass; }

int stepIndex(int id, double plain)
{
    if (! isDiscrete(id)) return 0;
    const ParamInfo& p = paramInfo(id);
    const int i = int(std::lround(clampPlain(id, plain) - p.minPlain));
    return i < 0 ? 0 : (i >= p.numSteps ? p.numSteps - 1 : i);
}

double clampPlain(int id, double plain)
{
    if (! valid(id)) return 0.0;
    const ParamInfo& p = paramInfo(id);
    if (! std::isfinite(plain)) plain = p.defaultPlain;
    plain = clampD(plain, p.minPlain, p.maxPlain);
    if (p.numSteps > 0) plain = std::round(plain);
    return plain;
}

double normToPlain(int id, double norm) { return valid(id) ? clampPlain(id, normalizedToPlain(id, clampD(std::isfinite(norm) ? norm : 0.0, 0.0, 1.0))) : 0.0; }
double plainToNorm(int id, double plain) { return valid(id) ? clampD(plainToNormalized(id, clampPlain(id, plain)), 0.0, 1.0) : 0.0; }
double defaultPlain(int id) { return valid(id) ? clampPlain(id, paramInfo(id).defaultPlain) : 0.0; }
double defaultNorm(int id) { return plainToNorm(id, defaultPlain(id)); }

float snapNorm(int id, float norm)
{
    if (! valid(id)) return 0.f;
    if (! std::isfinite(norm)) return float(defaultNorm(id));
    const double n = clampD(double(norm), 0.0, 1.0);
    if (! isDiscrete(id)) return float(n);
    return float(plainToNorm(id, normToPlain(id, n)));
}

std::string plainText(int id, double plain)
{
    char buf[96];
    plainToText(id, clampPlain(id, plain), buf, int(sizeof(buf)));
    return buf;
}

std::string normText(int id, double norm) { return plainText(id, normToPlain(id, norm)); }

bool parseText(int id, const std::string& text, double& plainOut)
{
    double v = 0.0;
    if (! valid(id) || ! textToPlain(id, text.c_str(), v) || ! std::isfinite(v)) return false;
    plainOut = clampPlain(id, v);
    return true;
}

std::string entryText(int id, double plain)
{
    if (! valid(id)) return {};
    if (isDiscrete(id)) return plainText(id, plain);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f %%", clampPlain(id, plain));
    return buf;
}

double stepPlain(int id, double plain, int direction, bool fine)
{
    if (! valid(id) || direction == 0) return clampPlain(id, plain);
    const int d = direction > 0 ? 1 : -1;
    if (isDiscrete(id)) return clampPlain(id, std::round(plain) + d);
    const ParamInfo& p = paramInfo(id);
    const double unit = (p.maxPlain - p.minPlain) / 100.0;     // 1 % of the range
    return clampPlain(id, plain + d * unit * (fine ? 0.1 : 1.0));
}

double dragTravel(int id)
{
    if (id >= kTrimGain && id <= kTrimTeqk) return 200.0;       // the mockup's trimmers: 200 px per full turn
    if (id == kBattery) return 200.0;
    return 160.0;                                               // TEMPO, VOLUME: 160 px (mockup)
}

} // namespace shell
} // namespace rm
