#include "i18n.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

static std::string g_active = "en";
static const char* const* g_tr = nullptr;      // translations of the active language (static data: pointers returned by T() stay valid)

const std::vector<LangInfo>& languages() { static const std::vector<LangInfo> v(kLangs, kLangs + kLangCount); return v; }
std::string activeLanguage() { return g_active; }

// "pl_PL.UTF-8" / "nb-NO" / "es_MX" -> a tag of languages(), or "en"
static std::string fromLocale(std::string loc) {
    for (char& c : loc) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    size_t e = loc.find_first_of(".@"); if (e != std::string::npos) loc.resize(e);
    std::string lang = loc, region; size_t u = loc.find_first_of("_-");
    if (u != std::string::npos) { lang = loc.substr(0, u); region = loc.substr(u + 1); }
    if (lang == "no" || lang == "nn") lang = "nb";
    if (lang == "es") {
        static const char* latam[] = {"mx", "ar", "bo", "cl", "co", "cr", "cu", "do", "ec", "gt", "hn", "ni", "pa", "pe", "pr", "py", "sv", "uy", "ve", "419", "us"};
        for (const char* r : latam) if (region == r) return "es-419";
    }
    for (auto& l : languages()) if (lang == l.tag) return l.tag;
    return "en";
}

void setLanguage(const std::string& tagIn, const std::string& sysLocale, const std::set<std::string>& allowed) {
    std::string tag = tagIn;
    if (tag.empty() || tag == "auto") {
        std::string loc = sysLocale;
        if (loc.empty()) { const char* l = std::getenv("LC_ALL"); if (!l || !*l) l = std::getenv("LC_MESSAGES"); if (!l || !*l) l = std::getenv("LANG"); loc = l ? l : ""; }
        tag = fromLocale(loc);
    }
    bool known = false; for (auto& l : languages()) if (tag == l.tag) known = true;
    if (!known || (!allowed.empty() && !allowed.count(tag))) tag = "en";
    g_active = tag; g_tr = nullptr;
    std::string tb = tag == "es-419" ? "es" : tag;                    // Latin American Spanish shares the Spanish table unless it has its own
    for (int i = 0; i < kI18nTableCount; i++) if (tag == kI18nTables[i].tag) { g_tr = kI18nTables[i].tr; break; }
    if (!g_tr) for (int i = 0; i < kI18nTableCount; i++) if (tb == kI18nTables[i].tag) { g_tr = kI18nTables[i].tr; break; }
}

const char* T(const char* en) {
    if (!g_tr) return en;
    static const std::unordered_map<std::string, int> idx = [] { std::unordered_map<std::string, int> m; for (int i = 0; i < kI18nKeyCount; i++) m.emplace(kI18nKeys[i], i); return m; }();
    auto it = idx.find(en);
    return it != idx.end() && g_tr[it->second][0] ? g_tr[it->second] : en;
}
