#include "search.h"

#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <string>
#include <vector>

namespace {

std::wstring normalize(std::wstring value) {
    for (auto& c : value) c = static_cast<wchar_t>(towlower(c));

    const struct {
        const wchar_t* from;
        wchar_t to;
    } accents[] = {
        {L"á", L'a'}, {L"é", L'e'}, {L"í", L'i'}, {L"ó", L'o'}, {L"ú", L'u'},
        {L"ü", L'u'}, {L"ñ", L'n'}, {L"à", L'a'}, {L"è", L'e'}, {L"ì", L'i'},
        {L"ò", L'o'}, {L"ù", L'u'}, {L"Á", L'a'}, {L"É", L'e'}, {L"Í", L'i'},
        {L"Ó", L'o'}, {L"Ú", L'u'}, {L"Ü", L'u'}, {L"Ñ", L'n'}
    };

    for (const auto& accent : accents) {
        for (size_t pos = 0; (pos = value.find(accent.from, pos)) != std::wstring::npos;) {
            value.replace(pos, wcslen(accent.from), 1, accent.to);
            pos += 1;
        }
    }
    return value;
}

int fuzzyScore(const std::wstring& query, const std::wstring& text) {
    size_t index = 0;
    for (const wchar_t c : text) {
        if (c == query[index]) ++index;
        if (index == query.size()) return 100 - static_cast<int>(index);
    }
    return -1;
}

void buildSearchFields(const AppEntry& app, std::wstring& name, std::wstring& haystack) {
    name = normalize(app.name);
    std::wstring aliases;
    for (const auto& alias : app.aliases) aliases += normalize(alias) + L" ";
    haystack = name + L" " + normalize(app.publisher) + L" " +
               normalize(app.target + L" " + app.command) + L" " + aliases;
}

int scoreWithFields(const AppEntry& app, const std::wstring& q,
                    const std::wstring& name, const std::wstring& haystack) {
    int value = -1;

    if (name == q) value = 1000;
    else if (name.rfind(q, 0) == 0) value = 800;
    else if (name.find(q) != std::wstring::npos) value = 600;
    else if (haystack.find(q) != std::wstring::npos) value = 400;
    else if (q.size() <= 6 && fuzzyScore(q, haystack) >= 0) value = 200;

    if (value < 0) return -1;
    if (app.pinned) value += 100;
    if (app.recent) value += 50;
    if (app.kind == L"script") value += 5;
    return value;
}

struct Scored {
    const AppEntry* app;
    int value;
};

void collectScored(const std::wstring& q, const std::vector<AppEntry>& apps,
                   std::vector<Scored>& out) {
    if (q.empty()) {
        for (const auto& app : apps) {
            out.push_back({&app, app.pinned ? 100 : (app.recent ? 50 : 0)});
        }
        return;
    }
    for (const auto& app : apps) {
        std::wstring name;
        std::wstring haystack;
        if (app.searchPrepared) {
            name = app.searchName;
            haystack = app.searchHaystack;
        } else {
            buildSearchFields(app, name, haystack);
        }
        const int value = scoreWithFields(app, q, name, haystack);
        if (value >= 0) out.push_back({&app, value});
    }
}

std::vector<const AppEntry*> finishScored(std::vector<Scored>& scored) {
    std::sort(scored.begin(), scored.end(), [](const Scored& a, const Scored& b) {
        if (a.value != b.value) return a.value > b.value;
        return a.app->name < b.app->name;
    });
    std::vector<const AppEntry*> result;
    result.reserve(std::min(scored.size(), static_cast<size_t>(50)));
    for (size_t i = 0; i < scored.size() && i < 50; ++i) result.push_back(scored[i].app);
    return result;
}

} // namespace

void prepareSearchIndex(AppEntry& app) {
    if (app.searchPrepared) return;
    buildSearchFields(app, app.searchName, app.searchHaystack);
    app.searchPrepared = true;
}

std::vector<const AppEntry*> searchApps(const std::wstring& query, const std::vector<AppEntry>& apps) {
    std::vector<Scored> scored;
    collectScored(normalize(query), apps, scored);
    return finishScored(scored);
}

std::vector<const AppEntry*> searchAppsCombined(const std::wstring& query,
                                                const std::vector<AppEntry>& primary,
                                                const std::vector<AppEntry>& secondary) {
    std::vector<Scored> scored;
    const auto q = normalize(query);
    collectScored(q, primary, scored);
    collectScored(q, secondary, scored);
    return finishScored(scored);
}
