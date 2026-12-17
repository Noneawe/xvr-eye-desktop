// Translation tables: the English text is the key. Tables are generated from i18n/*.txt (see scripts/gen-i18n.py).
#pragma once
#include <set>
#include <string>
#include <vector>

struct LangInfo { const char* tag; const char* name; };         // name in the language itself
struct I18nTable { const char* tag; const char* const* tr; };    // translations in the order of kI18nKeys (empty = not translated)
extern const char* const kI18nKeys[]; extern const int kI18nKeyCount;
extern const I18nTable kI18nTables[]; extern const int kI18nTableCount;
extern const LangInfo kLangs[]; extern const int kLangCount;

const std::vector<LangInfo>& languages();                       // "en" first, then the same list as the Android app
// tag: "auto" or a language tag from languages(). With "auto" the system locale is used (sysLocale, e.g. "pl_PL"; empty: LC_ALL / LANG).
// allowed: when not empty, only these tags may be chosen (a front end with a limited font); anything else falls back to English.
void setLanguage(const std::string& tag, const std::string& sysLocale = "", const std::set<std::string>& allowed = {});
std::string activeLanguage();                                   // the tag in use
const char* T(const char* en);
