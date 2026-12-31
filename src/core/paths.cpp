#include "paths.h"

#include <cwctype>
#include <cwchar>

namespace dz::paths {

std::wstring Numbered(const std::wstring& name, int n, bool directory) {
    if (n < 2) return name;
    const auto dot = directory ? std::wstring::npos : name.find_last_of(L'.');
    const std::wstring number = L" " + std::to_wstring(n);
    if (dot == std::wstring::npos || dot == 0) return name + number;
    return name.substr(0, dot) + number + name.substr(dot);
}

bool Reserved(const std::wstring& name) {
    std::wstring stem = name.substr(0, name.find(L'.'));
    while (!stem.empty() && stem.back() == L' ') stem.pop_back();
    for (auto& c : stem) c = static_cast<wchar_t>(std::towupper(c));
    if (stem == L"CON" || stem == L"PRN" || stem == L"AUX" || stem == L"NUL" || stem == L"CONIN$" || stem == L"CONOUT$")
        return true;
    if (stem.size() == 4 && (stem.rfind(L"COM", 0) == 0 || stem.rfind(L"LPT", 0) == 0))
        return std::wstring(L"123456789\u00B9\u00B2\u00B3").find(stem[3]) != std::wstring::npos;
    return false;
}

bool Split(const std::wstring& path, std::vector<std::wstring>& parts) {
    parts.clear();
    if (path.empty() || path[0] == L'\\' || path[0] == L'/') return false;
    if (path.size() > 1 && path[1] == L':') return false;
    std::size_t at = 0;
    while (at <= path.size()) {
        std::size_t end = path.find_first_of(L"\\/", at);
        if (end == std::wstring::npos) end = path.size();
        std::wstring part = path.substr(at, end - at);
        at = end + 1;
        if (part.empty() || part == L".") continue;
        if (part == L"..") return false;
        for (auto& c : part)
            if (c < 32 || std::wstring(L"<>:\"|?*").find(c) != std::wstring::npos) c = L'_';
        // Win32 toglie punti e spazi finali: l'ultimo diventa '_' per non creare nomi ambigui.
        if (part.back() == L'.' || part.back() == L' ') part.back() = L'_';
        if (Reserved(part)) part.insert(0, L"_");
        if (part.size() > 255) return false;
        parts.push_back(part);
        if (parts.size() > 128) return false;
    }
    return true;
}

std::wstring BaseName(const std::wstring& archive) {
    std::wstring name = archive.substr(archive.find_last_of(L'\\') + 1);
    auto strip = [&](const wchar_t* extension) {
        const std::size_t n = std::wcslen(extension);
        if (name.size() > n && _wcsicmp(name.c_str() + name.size() - n, extension) == 0) {
            name.resize(name.size() - n);
            return true;
        }
        return false;
    };
    strip(L".001");
    for (const wchar_t* e : {L".zip", L".7z", L".rar", L".tar", L".gz", L".bz2", L".xz", L".zst", L".tgz"})
        if (strip(e)) break;
    strip(L".tar");
    strip(L".part1");
    strip(L".part01");
    std::vector<std::wstring> parts;
    if (!Split(name, parts) || parts.size() != 1) return L"archivio";
    return parts[0];
}

// Schemi ammessi: nome.ext.NNN, nome.zip con nome.zNN, nome.partN.rar, nome.rar con nome.rNN/sNN...
// Il worker non puo' ottenere altri file della cartella.
bool IsVolumeName(const std::wstring& main, const std::wstring& candidate) {
    if (candidate.empty() || candidate.size() > 255 || candidate.find_first_of(L"\\/:") != std::wstring::npos ||
        candidate == L"." || candidate == L"..")
        return false;
    auto lower = [](std::wstring s) {
        for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
        return s;
    };
    const std::wstring m = lower(main), c = lower(candidate);
    if (c == m) return true;
    auto digits = [](const std::wstring& s) { return !s.empty() && s.find_first_not_of(L"0123456789") == std::wstring::npos; };
    auto ends = [](const std::wstring& s, const wchar_t* e) {
        const std::size_t n = std::wcslen(e);
        return s.size() > n && s.compare(s.size() - n, n, e) == 0;
    };
    const auto dot = m.find_last_of(L'.');
    if (dot == std::wstring::npos || dot == 0) return false;
    const std::wstring stem = m.substr(0, dot + 1), extension = m.substr(dot + 1);
    const bool sameStem = c.compare(0, stem.size(), stem) == 0;
    const std::wstring rest = sameStem ? c.substr(stem.size()) : L"";

    if (digits(extension)) return digits(rest) && rest.size() == extension.size();
    if (ends(m, L".rar")) {
        std::size_t at = m.size() - 4;
        std::size_t first = at;
        while (first > 0 && m[first - 1] >= L'0' && m[first - 1] <= L'9') --first;
        if (first < at && first >= 5 && m.compare(first - 5, 5, L".part") == 0) {
            const std::wstring series = m.substr(0, first);
            return c.size() > series.size() + 4 && c.compare(0, series.size(), series) == 0 && ends(c, L".rar") &&
                   digits(c.substr(series.size(), c.size() - series.size() - 4));
        }
        return rest.size() == 3 && rest[0] >= L'r' && digits(rest.substr(1));
    }
    if (extension == L"zip") return rest.size() >= 3 && rest[0] == L'z' && digits(rest.substr(1));
    return false;
}

}  // namespace dz::paths
