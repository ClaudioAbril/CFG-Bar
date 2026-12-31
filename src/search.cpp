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

int score(const AppEntry& app, const std::wstring& query) {
    const auto q = normalize(query);
    if (q.empty()) {
        if (app.pinned) return 100;
        if (app.recent) return 50;
        return 0;
    }

    const auto name = normalize(app.name);
    const auto publisher = normalize(app.publisher);
    const auto target = normalize(app.target + L" " + app.command);
    std::wstring aliases;
    for (const auto& alias : app.aliases) aliases += normalize(alias) + L" ";

    const auto haystack = name + L" " + publisher + L" " + target + L" " + aliases;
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

} // namespace

std::vector<const AppEntry*> searchApps(const std::wstring& query, const std::vector<AppEntry>& apps) {
    std::vector<const AppEntry*> result;
    result.reserve(apps.size());
    for (const auto& app : apps) {
        if (score(app, query) >= 0) result.push_back(&app);
    }

    std::sort(result.begin(), result.end(), [&query](const AppEntry* a, const AppEntry* b) {
        const auto scoreA = score(*a, query);
        const auto scoreB = score(*b, query);
        if (scoreA != scoreB) return scoreA > scoreB;
        return a->name < b->name;
    });

    if (result.size() > 50) result.resize(50);
    return result;
}
