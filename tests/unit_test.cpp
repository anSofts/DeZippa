// Prove di regressione dei componenti, in processo. Una riga "PASS|FAIL nome" per prova.
// Uso: dz_unit_test CARTELLA_DI_LAVORO (vuota).
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "associations.h"
#include "destination.h"
#include "paths.h"
#include "serve.h"
#include "setup.h"

namespace {

using dz::Status;
using dz::ipc::Msg;

std::wstring work;

void Check(const char* name, bool ok) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", name); }

// Un worker finto: cio' che scrive e' preparato in anticipo.
struct Script final : dz::ipc::Channel {
    std::vector<char> in;
    std::size_t at = 0;
    bool Read(void* out, std::size_t size) override {
        if (size > in.size() - at) return false;
        std::memcpy(out, in.data() + at, size);
        at += size;
        return true;
    }
    bool Write(const void*, std::size_t) override { return true; }

    void Raw(Msg type, const void* data, std::size_t size) {
        const std::uint32_t header[2] = {static_cast<std::uint32_t>(type), static_cast<std::uint32_t>(size)};
        const char* h = reinterpret_cast<const char*>(header);
        in.insert(in.end(), h, h + sizeof(header));
        const char* d = static_cast<const char*>(data);
        if (size) in.insert(in.end(), d, d + size);
    }
    void Send(Msg type, const dz::ipc::Out& out) { Raw(type, out.data.data(), out.data.size()); }
    void Hello() {
        dz::ipc::Out out;
        out.Put(dz::ipc::kVersion);
        Send(Msg::Hello, out);
    }
    void Entry(int kind, const std::wstring& path, std::optional<std::uint64_t> size) {
        dz::ipc::Out out;
        out.Put(static_cast<std::uint8_t>(kind));
        out.Put(static_cast<std::uint8_t>(size ? 1 : 0));
        out.Put(size.value_or(0));
        out.Put(std::uint64_t{0});
        out.Text(path);
        Send(Msg::Entry, out);
    }
    void Data(const std::string& bytes) { Raw(Msg::Data, bytes.data(), bytes.size()); }
    void End() { Raw(Msg::End, nullptr, 0); }
    void Done(Status status) {
        dz::ipc::Out out;
        out.Put(static_cast<std::uint32_t>(status));
        Send(Msg::Done, out);
    }
};

struct Accept final : dz::EntrySink {
    Status Begin(const dz::Entry&) override { return Status::Ok; }
    Status Write(const void*, std::size_t) override { return Status::Ok; }
    Status End() override { return Status::Ok; }
};

Status Run(Script& script) {
    Accept sink;
    dz::ServeContext context{sink};
    dz::JobInfo job;
    job.name = L"a.zip";
    return dz::Serve(script, job, context);
}

void Protocol() {
    auto entry = [](int kind, std::optional<std::uint64_t> size, const std::string& data) {
        Script s;
        s.Hello();
        s.Entry(kind, L"a", size);
        if (!data.empty()) s.Data(data);
        s.End();
        s.Done(Status::Ok);
        return Run(s);
    };
    Check("ipc-dimensione-esatta", entry(0, 3, "abc") == Status::Ok);
    Check("ipc-dati-oltre-il-dichiarato", entry(0, 2, "abc") == Status::Corrupt);
    Check("ipc-voce-chiusa-troppo-presto", entry(0, 4, "abc") == Status::Corrupt);
    Check("ipc-dimensione-sconosciuta", entry(0, std::nullopt, "abc") == Status::Ok);
    Check("ipc-cartella-con-dimensione-dichiarata", entry(1, 4096, "") == Status::Ok);
    Check("ipc-dati-in-una-cartella", entry(1, std::nullopt, "abc") == Status::WorkerFailed);
    Check("ipc-dati-in-un-collegamento", entry(2, std::nullopt, "abc") == Status::WorkerFailed);

    // Ogni valore dell'enumerazione: il worker puo' dichiarare solo i propri.
    bool exact = true;
    for (std::uint32_t value = 0; value < 40; ++value) {
        Script s;
        s.Hello();
        s.Done(static_cast<Status>(value));
        const Status got = Run(s);
        const bool allowed = value == 0 || value == 2 || value == 3 || value == 4 || value == 5 || value == 6 ||
                             value == 8 || value == 9 || value == 10 || value == 15;
        if (got != (allowed ? static_cast<Status>(value) : Status::WorkerFailed)) exact = false;
    }
    Check("ipc-esiti-riservati-al-padre", exact);

    Script line;
    line.Hello();
    dz::ipc::Out text;
    text.Text(L"x");
    line.Send(Msg::Line, text);
    line.Done(Status::Ok);
    Check("ipc-diagnostica-solo-se-richiesta", Run(line) == Status::WorkerFailed);

    Script cut;
    cut.Hello();
    cut.Entry(0, L"a", 10);
    cut.Data("abc");
    Check("ipc-fine-del-canale-nella-voce", Run(cut) == Status::WorkerFailed);
}

void Write(const std::wstring& path, const std::string& content) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD written = 0;
    WriteFile(h, content.data(), static_cast<DWORD>(content.size()), &written, nullptr);
    CloseHandle(h);
}

// Come un programma che scrive in un file che altri tengono aperto.
void Append(const std::wstring& path) {
    HANDLE h = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, 0, nullptr);
    DWORD written = 0;
    if (h == INVALID_HANDLE_VALUE) return;
    WriteFile(h, " aggiunta", 9, &written, nullptr);
    CloseHandle(h);
}

std::string Read(const std::wstring& path) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    std::string out(1 << 20, '\0');
    DWORD got = 0;
    ReadFile(h, out.data(), static_cast<DWORD>(out.size()), &got, nullptr);
    CloseHandle(h);
    out.resize(got);
    return out;
}

std::wstring Folder(const wchar_t* name) {
    const std::wstring path = work + L"\\" + name;
    CreateDirectoryW(path.c_str(), nullptr);
    return path;
}

bool Empty(const std::wstring& folder) {
    WIN32_FIND_DATAW data;
    const HANDLE find = FindFirstFileW((folder + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return true;
    bool empty = true;
    do {
        const std::wstring name = data.cFileName;
        if (name != L"." && name != L"..") empty = false;
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return empty;
}

std::wstring Staging(const std::wstring& folder) {
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW((folder + L"\\.dezippa-*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return {};
    FindClose(find);
    return folder + L"\\" + data.cFileName;
}

Status AddFile(dz::Destination& destination, const std::wstring& path, const std::string& content) {
    dz::Entry entry;
    entry.path = path;
    Status status = destination.Begin(entry);
    if (status == Status::Ok) status = destination.Write(content.data(), content.size());
    return status == Status::Ok ? destination.End() : status;
}

// Un altro programma infila un file nella cartella di appoggio: non deve essere pubblicato.
void ForeignObject(const wchar_t* label, const char* name, bool nested) {
    const std::wstring folder = Folder(label);
    Write(folder + L"\\a.zip", "PK");
    std::wstring output;
    Status status;
    {
        dz::Destination destination(folder + L"\\a.zip", dz::Limits{});
        status = destination.Prepare();
        AddFile(destination, L"dentro/uno.txt", "uno");
        if (!nested) AddFile(destination, L"due.txt", "due");
        Write(Staging(folder) + (nested ? L"\\dentro\\estraneo.txt" : L"\\estraneo.txt"), "altrui");
        if (status == Status::Ok) status = destination.Publish(output);
    }
    const std::wstring kept = Staging(folder) + (nested ? L"\\dentro\\estraneo.txt" : L"\\estraneo.txt");
    Check(name, status == Status::UnsafeEntry && output.empty() && Read(kept) == "altrui" &&
                    GetFileAttributesW((folder + L"\\dentro").c_str()) == INVALID_FILE_ATTRIBUTES &&
                    GetFileAttributesW((folder + L"\\a").c_str()) == INVALID_FILE_ATTRIBUTES);
}

// Lo spazio libero cala mentre si scrive, senza toccare il disco vero: il controllo periodico (ogni 64 MiB)
// deve fermare l'estrazione, e non deve restare nulla.
void SpaceRunsOut() {
    const dz::Limits limits;
    const std::string block(1 << 20, 'x');
    for (const bool runsOut : {true, false}) {
        const std::wstring folder = Folder(runsOut ? L"spazio-calato" : L"spazio-sufficiente");
        const std::wstring journal = folder + L"-registro";
        Write(folder + L"\\a.zip", "PK");
        std::uint64_t available = limits.minFreeBytes + (1ull << 30);
        std::wstring output;
        Status status;
        std::size_t written = 0;
        {
            dz::Destination destination(folder + L"\\a.zip", limits, journal);
            destination.freeSpace = [&] { return available; };
            status = destination.Prepare();
            dz::Entry entry;
            entry.path = L"grande.bin";
            if (status == Status::Ok) status = destination.Begin(entry);
            while (status == Status::Ok && written < 70) {
                status = destination.Write(block.data(), block.size());
                if (status != Status::Ok) break;
                // Dopo il primo controllo un altro programma consuma quasi tutto: resta la sola riserva.
                if (++written == 1 && runsOut) available = limits.minFreeBytes;
            }
            if (status == Status::Ok) status = destination.End();
            if (status == Status::Ok) status = destination.Publish(output);
        }
        const bool noStaging = Staging(folder).empty();
        const bool noRecord = Empty(journal);
        const bool published = GetFileAttributesW((folder + L"\\grande.bin").c_str()) != INVALID_FILE_ATTRIBUTES;
        if (runsOut) {
            // 1 MiB prima del calo, poi fino alla soglia dei 64 MiB: il 65esimo blocco e' rifiutato.
            Check("disco-pieno-durante-la-scrittura", status == Status::DiskFull && written == 64);
            Check("disco-pieno-nulla-resta", noStaging && noRecord && !published && output.empty());
        } else {
            Check("spazio-sufficiente-si-pubblica",
                  status == Status::Ok && written == 70 && noStaging && noRecord && published);
        }
    }
}

Status Extracted(const std::wstring& archive, std::wstring& output) {
    dz::Destination destination(archive, dz::Limits{});
    Status status = destination.Prepare();
    if (status == Status::Ok) status = AddFile(destination, L"uno.txt", "uno");
    if (status == Status::Ok) status = destination.Publish(output);
    return status;
}

void MarkOfTheWeb() {
    const std::wstring folder = Folder(L"motw");
    Write(folder + L"\\a.zip", "PK");
    const std::string zone = "[ZoneTransfer]\r\nZoneId=3\r\nHostUrl=" + std::string(9000, 'u') + "\r\n";
    Write(folder + L"\\a.zip:Zone.Identifier", zone);
    std::wstring output;
    const Status status = Extracted(folder + L"\\a.zip", output);
    Check("motw-lungo-copiato-per-intero", status == Status::Ok && Read(output + L":Zone.Identifier") == zone);

    Write(folder + L"\\b.zip", "PK");
    Write(folder + L"\\b.zip:Zone.Identifier", std::string(100'000, 'x'));
    Check("motw-oltre-il-limite-non-si-tronca",
          Extracted(folder + L"\\b.zip", output) != Status::Ok &&
              GetFileAttributesW((folder + L"\\uno 2.txt").c_str()) == INVALID_FILE_ATTRIBUTES);

    // Il marchio sta su un volume successivo: vale per tutta la serie.
    const std::wstring series = Folder(L"motw-serie");
    Write(series + L"\\a.7z.001", "x");
    Write(series + L"\\a.7z.002", "y");
    const std::string web = "[ZoneTransfer]\r\nZoneId=3\r\n";
    Write(series + L"\\a.7z.002:Zone.Identifier", web);
    Check("motw-dal-volume-piu-restrittivo",
          Extracted(series + L"\\a.7z.001", output) == Status::Ok && Read(output + L":Zone.Identifier") == web);
}

void Names() {
    const std::wstring folder = Folder(L"nomi");
    HANDLE root = CreateFileW(folder.c_str(), dz::fs::kDirAccess, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    // 32768 + 1 caratteri: la lunghezza in byte, ridotta a 16 bit, indicherebbe solo "v".
    const std::wstring huge = L"v" + std::wstring(32768, L'x');
    HANDLE out = nullptr;
    const NTSTATUS status = dz::fs::OpenAt(root, huge, GENERIC_WRITE, FILE_CREATE, FILE_NON_DIRECTORY_FILE, out);
    if (out) CloseHandle(out);
    CloseHandle(root);
    Check("fs-nome-troppo-lungo-rifiutato",
          status < 0 && GetFileAttributesW((folder + L"\\v").c_str()) == INVALID_FILE_ATTRIBUTES);
}

void DisplayNames() {
    using dz::paths::Display;
    Check("nomi-bidi-resi-visibili",
          Display(L"fattura\x202E" L"fdp.exe") == L"fattura[U+202E]fdp.exe" &&
              Display(L"a\x200F\x2066" L"b\x2069\nc") == L"a[U+200F][U+2066]b[U+2069][U+000A]c");
    bool all = true;
    for (const int c : {0x061C, 0x200E, 0x200F, 0x202A, 0x202B, 0x202C, 0x202D, 0x202E, 0x2066, 0x2067, 0x2068,
                            0x2069, 0x2028, 0x0007, 0x009B})
        all = all && Display(std::wstring(1, static_cast<wchar_t>(c))).find(static_cast<wchar_t>(c)) == std::wstring::npos;
    Check("nomi-tutti-i-controlli-neutralizzati", all);
    // Ebraico, arabo, legatori, combinanti, '&' e "%1" restano come sono.
    const std::wstring legit = L"\x05D0\x05D1 \x0627\x0644 x\x200D" L"y e\x0301 A&B %1 %2.zip";
    Check("nomi-legittimi-invariati", Display(legit) == legit);
    const std::wstring longName = std::wstring(200, L'a') + L".zip", cut = Display(longName, 40);
    bool pairs = true;
    std::wstring emoji;
    for (int i = 0; i < 100; ++i) emoji += L"\xD83D\xDE00";
    for (std::size_t limit = 16; limit < 60; ++limit) {
        const std::wstring text = Display(emoji, limit);
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (IS_HIGH_SURROGATE(text[i]) && (i + 1 == text.size() || !IS_LOW_SURROGATE(text[i + 1]))) pairs = false;
            if (IS_LOW_SURROGATE(text[i]) && (i == 0 || !IS_HIGH_SURROGATE(text[i - 1]))) pairs = false;
        }
        if (text.size() > limit) pairs = false;
    }
    Check("nomi-lunghi-accorciati", cut.size() == 40 && cut.substr(cut.size() - 4) == L".zip" && pairs);
}

void Volumes() {
    using dz::paths::IsVolumeName;
    Check("volumi-nomi-ambigui-rifiutati",
          !IsVolumeName(L"a.7z.001", std::wstring(L"a.7z.002\0x", 10)) && !IsVolumeName(L"a.7z.001", L"a.7z.002:s") &&
              !IsVolumeName(L"a.7z.001", L"..\\a.7z.002") && !IsVolumeName(L"a.7z.001", L"a.7z.002 ") &&
              !IsVolumeName(L"a.7z.001", L"b.7z.002") && IsVolumeName(L"a.7z.001", L"a.7z.002") &&
              !IsVolumeName(std::wstring(L"a\0b", 3), std::wstring(L"a\0b", 3)));
}

// --- Associazioni, su una chiave di appoggio: la configurazione dell'utente non si tocca. ---

std::wstring Dump(HKEY root, const std::wstring& path) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, path.c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS) return L"-";
    std::vector<std::wstring> lines;
    wchar_t name[512];
    BYTE data[4096];
    for (DWORD i = 0;; ++i) {
        DWORD length = 512, size = sizeof(data), type = 0;
        if (RegEnumValueW(key, i, name, &length, nullptr, &type, data, &size) != ERROR_SUCCESS) break;
        lines.push_back(L"v " + std::wstring(name, length) + L" " + std::to_wstring(type) + L" " +
                        std::wstring(data, data + size));
    }
    for (DWORD i = 0;; ++i) {
        DWORD length = 512;
        if (RegEnumKeyExW(key, i, name, &length, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        lines.push_back(L"k " + std::wstring(name, length) + L" {" + Dump(key, std::wstring(name, length)) + L"}");
    }
    RegCloseKey(key);
    std::sort(lines.begin(), lines.end());
    std::wstring out;
    for (const auto& line : lines) out += line + L"\n";
    return out;
}

struct Scratch {
    std::wstring path = L"Software\\DeZippaUnitTest-" + std::to_wstring(GetCurrentProcessId());
    HKEY key = nullptr;
    Scratch() { Reset(); }
    ~Scratch() { Remove(); }
    void Remove() {
        if (key) RegCloseKey(key);
        key = nullptr;
        RegDeleteTreeW(HKEY_CURRENT_USER, path.c_str());
        RegDeleteKeyW(HKEY_CURRENT_USER, path.c_str());
    }
    void Reset() {
        Remove();
        RegCreateKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &key, nullptr);
    }
    void Set(const wchar_t* sub, const wchar_t* name, const wchar_t* text) {
        RegSetKeyValueW(key, sub, name, REG_SZ, text, static_cast<DWORD>((wcslen(text) + 1) * sizeof(wchar_t)));
    }
    std::wstring Get(const wchar_t* sub, const wchar_t* name) {
        wchar_t text[512];
        DWORD size = sizeof(text);
        return RegGetValueW(key, sub, name, RRF_RT_REG_SZ, nullptr, text, &size) == ERROR_SUCCESS ? text : L"-";
    }
    std::wstring All() { return Dump(key, L""); }
    // Come una macchina con scelte e programmi di altri.
    void Foreign() {
        Set(L"Software\\Classes\\.zip", L"", L"WinRAR.ZIP");
        Set(L"Software\\Classes\\.zip\\OpenWithProgids", L"WinRAR.ZIP", L"");
        Set(L"Software\\Classes\\WinRAR.ZIP\\shell\\open\\command", L"", L"rar \"%1\"");
        Set(L"Software\\RegisteredApplications", L"Altro", L"Software\\Altro");
        Set(L"Software\\anSofts\\AltroProdotto", L"a", L"b");
        RegCloseKey([this] {
            HKEY empty = nullptr;
            RegCreateKeyExW(key, L"Software\\Classes\\.7z", 0, nullptr, 0, KEY_READ, nullptr, &empty, nullptr);
            return empty;
        }());
    }
};

void Associations() {
    using dz::assoc::Result;
    const std::wstring exe = L"C:\\Programmi di prova \x00E8 \x65E5\\DeZippa.exe";
    Scratch scratch;
    dz::assoc::Options options;
    options.root = scratch.key;
    auto reset = [&](bool foreign) {
        scratch.Reset();
        options.root = scratch.key;
        if (foreign) scratch.Foreign();
        return scratch.All();
    };

    for (const bool foreign : {false, true}) {
        const std::wstring before = reset(foreign);
        const bool ok = dz::assoc::Register(exe, options) == Result::Ok;
        const std::wstring once = scratch.All();
        const bool again = dz::assoc::Register(exe, options) == Result::Ok && scratch.All() == once;
        const bool command = scratch.Get(L"Software\\Classes\\anSofts.DeZippa.zip\\shell\\open\\command", L"") ==
                             L"\"" + exe + L"\" \"%1\"";
        const bool kept = !foreign || scratch.Get(L"Software\\Classes\\.zip", L"") == L"WinRAR.ZIP";
        const bool removed = dz::assoc::Unregister(options) == Result::Ok && scratch.All() == before;
        const bool twice = dz::assoc::Unregister(options) == Result::Ok && scratch.All() == before;
        Check(foreign ? "assoc-configurazione-altrui" : "assoc-configurazione-pulita",
              ok && again && command && kept && removed && twice);
    }

    // Un errore a ogni singolo passo: si torna esattamente a prima.
    bool rolledBack = true;
    for (int step = 0; step < dz::assoc::Steps(); ++step) {
        const std::wstring before = reset(true);
        options.failAt = step;
        if (dz::assoc::Register(exe, options) != Result::Failed || scratch.All() != before) rolledBack = false;
    }
    options.failAt = -1;
    Check("assoc-ripristino-a-ogni-passo", rolledBack);

    // Anche quando la registrazione sostituisce valori di una precedente, e anche la rimozione.
    reset(true);
    dz::assoc::Register(L"C:\\vecchio\\DeZippa.exe", options);
    const std::wstring old = scratch.All();
    options.failAt = dz::assoc::Steps() - 1;
    Check("assoc-ripristino-dei-valori-precedenti",
          dz::assoc::Register(exe, options) == Result::Failed && scratch.All() == old);
    options.failAt = 20;
    Check("assoc-rimozione-tutto-o-niente", dz::assoc::Unregister(options) == Result::Failed && scratch.All() == old);
    options.failAt = -1;

    // L'installer prende anche il predefinito di ogni estensione e lo restituisce alla rimozione.
    options.takeDefaults = true;
    for (const bool foreign : {false, true}) {
        const std::wstring before = reset(foreign);
        const bool ok = dz::assoc::Register(exe, options) == Result::Ok;
        const std::wstring once = scratch.All();
        const bool again = dz::assoc::Register(exe, options) == Result::Ok && scratch.All() == once;
        bool taken = true;
        for (const auto& extension : dz::assoc::Extensions())
            taken = taken && scratch.Get((L"Software\\Classes\\" + extension).c_str(), L"") == L"anSofts.DeZippa" + extension;
        const bool named = scratch.Get(L"Software\\Classes\\anSofts.DeZippa.7z", L"") == L"DeZippa 7Z File";
        const bool removed = dz::assoc::Unregister(options) == Result::Ok && scratch.All() == before;
        Check(foreign ? "assoc-predefinite-su-configurazione-altrui" : "assoc-predefinite-su-configurazione-pulita",
              ok && again && taken && named && removed);
    }
    bool restored = true;
    for (int step = 0; step < dz::assoc::Steps(true); ++step) {
        const std::wstring before = reset(true);
        options.failAt = step;
        if (dz::assoc::Register(exe, options) != Result::Failed || scratch.All() != before) restored = false;
    }
    options.failAt = -1;
    Check("assoc-predefinite-ripristino-a-ogni-passo", restored);
    reset(true);
    dz::assoc::Register(exe, options);
    scratch.Set(L"Software\\Classes\\.zip", L"", L"Altro.zip");  // scelta successiva dell'utente
    dz::assoc::Unregister(options);
    Check("assoc-predefinite-scelta-successiva-conservata",
          scratch.Get(L"Software\\Classes\\.zip", L"") == L"Altro.zip");
    options.takeDefaults = false;

    // Il processo viene terminato a meta': figlio di questa prova, subito prima della conferma.
    for (const bool removing : {false, true}) {
        const std::wstring before = reset(true);
        if (removing) dz::assoc::Register(exe, options);
        const std::wstring expected = scratch.All();
        wchar_t self[MAX_PATH];
        GetModuleFileNameW(nullptr, self, MAX_PATH);
        std::wstring command = L"\"" + std::wstring(self) + L"\" --muori " + (removing ? L"rimozione " : L"registrazione ") +
                               scratch.path;
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION child{};
        DWORD code = 0;
        if (CreateProcessW(self, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &child)) {
            WaitForSingleObject(child.hProcess, 60'000);
            GetExitCodeProcess(child.hProcess, &code);
            CloseHandle(child.hThread);
            CloseHandle(child.hProcess);
        }
        const bool untouched = code == 77 && scratch.All() == expected;
        // E dopo si puo' ripetere: nessun blocco ne' stato a meta'.
        const bool usable = (removing || dz::assoc::Register(exe, options) == Result::Ok) &&
                            dz::assoc::Unregister(options) == Result::Ok && scratch.All() == before;
        Check(removing ? "assoc-processo-terminato-in-rimozione" : "assoc-processo-terminato-in-registrazione",
              untouched && usable);
    }

    // L'icona segue il tema chiaro o scuro al momento della registrazione.
    for (const DWORD light : {DWORD{1}, DWORD{0}}) {
        reset(false);
        RegSetKeyValueW(scratch.key, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                        L"AppsUseLightTheme", REG_DWORD, &light, sizeof(light));
        dz::assoc::Register(exe, options);
        Check(light ? "assoc-icona-tema-chiaro" : "assoc-icona-tema-scuro",
              scratch.Get(L"Software\\Classes\\anSofts.DeZippa.zip\\DefaultIcon", L"") ==
                  L"\"" + exe + (light ? L"\",-101" : L"\",-102"));
    }

    // Aggiunte di altri dentro le nostre chiavi, fatte dopo la registrazione.
    reset(true);
    dz::assoc::Register(exe, options);
    scratch.Set(L"Software\\Classes\\anSofts.DeZippa.zip\\ShellEx", L"altri", L"1");
    scratch.Set(L"Software\\Classes\\Applications\\DeZippa.exe", L"NoStartPage", L"2");
    scratch.Set(L"Software\\Classes\\.zip", L"", L"anSofts.DeZippa.zip");  // scelta successiva dell'utente
    scratch.Set(L"Software\\anSofts\\DeZippa", L"preferenza", L"3");
    dz::assoc::Unregister(options);
    Check("assoc-modifiche-successive-conservate",
          scratch.Get(L"Software\\Classes\\anSofts.DeZippa.zip\\ShellEx", L"altri") == L"1" &&
              scratch.Get(L"Software\\Classes\\Applications\\DeZippa.exe", L"NoStartPage") == L"2" &&
              scratch.Get(L"Software\\Classes\\.zip", L"") == L"anSofts.DeZippa.zip" &&
              scratch.Get(L"Software\\anSofts\\DeZippa", L"preferenza") == L"3" &&
              scratch.Get(L"Software\\Classes\\anSofts.DeZippa.zip\\shell\\open\\command", L"") == L"-");

    Check("assoc-percorso-con-segnaposto-rifiutato",
          dz::assoc::Register(L"C:\\a%1\\DeZippa.exe", options) == Result::Failed);

    const std::wstring before = reset(true);
    std::vector<std::thread> threads;
    bool all = true;
    for (int t = 0; t < 4; ++t)
        threads.emplace_back([&] {
            for (int i = 0; i < 15; ++i)
                if (dz::assoc::Register(exe, options) != Result::Ok || dz::assoc::Unregister(options) != Result::Ok)
                    all = false;
        });
    for (auto& thread : threads) thread.join();
    Check("assoc-concorrenti", all && scratch.All() == before);
}

// Si guarda di proposito oltre la lunghezza della stringa: ASan lo segnalerebbe come sconfinamento.
__declspec(no_sanitize_address) bool AllZero(const wchar_t* at, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i)
        if (at[i]) return false;
    return true;
}

void Secrets() {
    bool clean = true;
    for (const std::size_t length : {std::size_t{5}, std::size_t{200}}) {
        std::wstring text(length, L'p');
        text.resize(1);  // i caratteri restano in memoria oltre la lunghezza attuale
        const wchar_t* at = text.data();
        const std::size_t capacity = text.capacity();
        dz::Wipe(text);
        clean = clean && AllZero(at, capacity);
        clean = clean && text.empty() && text.data() == at;
    }
    Check("segreti-azzerata-tutta-la-capacita", clean);
}

// Cio' che compare tra il controllo e la rinomina non deve restare pubblicato.
void LateChanges() {
    // Senza interferenze si pubblica, qualunque sia la forma del contenuto.
    struct Shape {
        const char* name;
        const wchar_t* label;
        const wchar_t* first;
        const wchar_t* second;
        const wchar_t* expected;
    };
    for (const Shape s : {Shape{"pubblicazione-unica-cartella", L"forma-cartella", L"dentro/sotto/uno.txt", L"dentro/due.txt",
                                L"\\dentro\\sotto\\uno.txt"},
                          Shape{"pubblicazione-unico-file", L"forma-file", L"uno.txt", nullptr, L"\\uno.txt"},
                          Shape{"pubblicazione-piu-elementi", L"forma-piu", L"uno.txt", L"c/due.txt", L"\\a\\c\\due.txt"}}) {
        const std::wstring folder = Folder(s.label);
        Write(folder + L"\\a.zip", "PK");
        dz::Destination destination(folder + L"\\a.zip", dz::Limits{});
        Status status = destination.Prepare();
        AddFile(destination, s.first, "uno");
        if (s.second) AddFile(destination, s.second, "due");
        std::wstring output;
        if (status == Status::Ok) status = destination.Publish(output);
        Check(s.name, status == Status::Ok && GetFileAttributesW((folder + s.expected).c_str()) != INVALID_FILE_ATTRIBUTES);
    }

    struct Case {
        const char* name;
        const wchar_t* label;
        bool folderTop, single, modify;
    };
    for (const Case c : {Case{"pubblicazione-inserimento-tardivo", L"tardi-insieme", false, false, false},
                         Case{"pubblicazione-inserimento-in-unica-cartella", L"tardi-cartella", true, true, false},
                         Case{"pubblicazione-file-unico-modificato", L"tardi-file", false, true, true},
                         Case{"pubblicazione-contenuto-modificato", L"tardi-modifica", false, false, true}}) {
        const std::wstring folder = Folder(c.label);
        Write(folder + L"\\a.zip", "PK");
        std::wstring output;
        Status status;
        std::wstring changed;
        {
            dz::Destination destination(folder + L"\\a.zip", dz::Limits{});
            status = destination.Prepare();
            AddFile(destination, c.folderTop ? L"dentro/uno.txt" : L"uno.txt", "uno");
            if (!c.single) AddFile(destination, L"due.txt", "due");
            changed = Staging(folder) + (c.modify ? L"\\uno.txt" : c.folderTop ? L"\\dentro\\estraneo" : L"\\estraneo");
            destination.beforeRename = [&] { c.modify ? Append(changed) : Write(changed, "altrui e piu' lungo"); };
            if (status == Status::Ok) status = destination.Publish(output);
        }
        bool nothing = true;
        for (const wchar_t* name : {L"a", L"uno.txt", L"dentro", L"due.txt"})
            nothing = nothing && GetFileAttributesW((folder + L"\\" + name).c_str()) == INVALID_FILE_ATTRIBUTES;
        // Cio' che e' di altri resta nella cartella di appoggio; il nostro viene tolto.
        const bool kept = c.modify || Read(changed) == "altrui e piu' lungo";
        Check(c.name, status == Status::UnsafeEntry && output.empty() && nothing && kept);
    }

    // Un altro programma continua a infilare file mentre si pubblica.
    bool clean = true;
    int published = 0, refused = 0;
    for (int round = 0; round < 60; ++round) {
        const std::wstring folder = Folder((L"corsa" + std::to_wstring(round)).c_str());
        Write(folder + L"\\a.zip", "PK");
        dz::Destination destination(folder + L"\\a.zip", dz::Limits{});
        if (destination.Prepare() != Status::Ok) continue;
        for (int i = 0; i < 30; ++i) AddFile(destination, L"f" + std::to_wstring(i), "x");
        const std::wstring staging = Staging(folder);
        std::atomic<bool> stop{false};
        std::thread other([&] {
            Sleep(round % 4);
            for (int i = 0; !stop && i < 2000; ++i) Write(staging + L"\\estraneo" + std::to_wstring(i), "y");
        });
        std::wstring output;
        const Status status = destination.Publish(output);
        stop = true;
        other.join();
        if (status == Status::Ok) {
            ++published;
            clean = clean && GetFileAttributesW((output + L"\\estraneo0").c_str()) == INVALID_FILE_ATTRIBUTES;
        } else {
            ++refused;
            clean = clean && status != Status::Ok &&
                    GetFileAttributesW((folder + L"\\a").c_str()) == INVALID_FILE_ATTRIBUTES;
        }
    }
    std::printf("OSSERVATO corsa: %d pubblicate, %d rifiutate\n", published, refused);
    Check("pubblicazione-sotto-inserimenti-continui", clean && published + refused == 60);
}

// --- Installer: cartella di appoggio e chiave di registro di prova, senza profilo AppContainer. ---

const std::vector<std::wstring> kInstalled{L"uninstall.exe", L"DeZippa.exe", L"licenses\\l.txt"};

std::vector<dz::setup::File> Payload(const std::string& version) {
    std::vector<dz::setup::File> files;
    for (const auto& name : kInstalled) files.push_back({name, version.data(), version.size()});
    return files;
}

bool Holds(const std::wstring& dir, const std::string& version) {
    for (const auto& name : kInstalled)
        if (Read(dir + L"\\" + name) != version) return false;
    return true;
}

bool Present(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

bool Leftovers(const std::wstring& dir) {
    return Present(dir + L".new") || Present(dir + L".old") || Present(dir + L".trash");
}

bool HasKey(HKEY root, const wchar_t* path, const wchar_t* value) {
    return RegGetValueW(root, path, value, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

const wchar_t* kUninstallPath = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\DeZippa";

void Installer(const std::wstring& self) {
    using dz::setup::Result;
    const std::wstring base = Folder(L"installer");
    const std::wstring dir = base + L"\\Programs\\DeZippa";
    const std::wstring keyPath = L"Software\\DeZippaUnitTest-setup-" + std::to_wstring(GetCurrentProcessId());
    HKEY root = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, keyPath.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &root, nullptr) !=
        ERROR_SUCCESS)
        return Check("installer-chiave-di-prova", false);
    dz::setup::Options options;
    options.dir = dir;
    options.root = root;
    options.profile = false;
    auto registered = [&] { return HasKey(root, L"Software\\RegisteredApplications", L"DeZippa"); };
    auto listed = [&] { return HasKey(root, kUninstallPath, L"UninstallString"); };

    // Una nuova installazione fallita a qualunque passo non lascia nulla.
    bool nothing = true;
    for (int step = 0; step < dz::setup::kSteps; ++step) {
        options.failAt = step;
        nothing = nothing && dz::setup::Install(Payload("uno"), options) == Result::Failed && !Present(dir) &&
                  !Leftovers(dir) && !registered() && !listed();
    }
    Check("installer-rollback-installazione-nuova", nothing);
    options.failAt = -1;
    Check("installer-installazione-pulita", dz::setup::Install(Payload("uno"), options) == Result::Ok &&
          Holds(dir, "uno") && registered() && listed() && !Leftovers(dir));

    // Un aggiornamento fallito lascia la versione di prima, associata.
    bool previous = true;
    for (int step = 0; step < dz::setup::kSteps; ++step) {
        options.failAt = step;
        previous = previous && dz::setup::Install(Payload("due"), options) == Result::Failed && Holds(dir, "uno") &&
                   !Leftovers(dir) && registered() && listed();
    }
    Check("installer-rollback-aggiornamento", previous);
    options.failAt = -1;

    // Processo terminato a meta' aggiornamento: il tentativo successivo riparte dallo stato coerente.
    bool recovered = true;
    for (int step = 0; step < dz::setup::kSteps; ++step) {
        std::wstring command = L"\"" + self + L"\" --interrompi " + std::to_wstring(step) + L" \"" + dir + L"\" " + keyPath;
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION process{};
        DWORD code = 0;
        if (CreateProcessW(self.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) {
            WaitForSingleObject(process.hProcess, 60000);
            GetExitCodeProcess(process.hProcess, &code);
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
        }
        options.failAt = dz::setup::kCopied;  // recupera e poi si ferma: deve restare la versione di prima
        recovered = recovered && code == 77 && dz::setup::Install(Payload("tre"), options) == Result::Failed &&
                    Holds(dir, "uno") && !Leftovers(dir);
        options.failAt = -1;
    }
    Check("installer-interruzione-recuperata", recovered);

    Check("installer-aggiornamento", dz::setup::Install(Payload("due"), options) == Result::Ok && Holds(dir, "due") &&
          !Leftovers(dir));

    // Con un file in uso non si tocca nulla.
    const HANDLE busy = CreateFileW((dir + L"\\DeZippa.exe").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                    OPEN_EXISTING, 0, nullptr);
    const bool refused = dz::setup::Install(Payload("tre"), options) == Result::InUse &&
                         dz::setup::Uninstall(kInstalled, options) == Result::InUse;
    CloseHandle(busy);
    Check("installer-in-uso-nulla-cambia", refused && Holds(dir, "due") && registered() && listed());

    Write(dir + L"\\mio.txt", "dell'utente");
    Check("installer-disinstallazione", dz::setup::Uninstall(kInstalled, options) == Result::Ok && !registered() &&
          !listed() && !Present(dir + L"\\DeZippa.exe") && !Present(dir + L"\\licenses") &&
          Read(dir + L"\\mio.txt") == "dell'utente");
    Check("installer-disinstallazione-ripetibile", dz::setup::Uninstall(kInstalled, options) == Result::Ok);
    Check("installer-cartella-altrui-rifiutata", dz::setup::Install(Payload("uno"), options) == Result::Foreign &&
          Read(dir + L"\\mio.txt") == "dell'utente" && !registered());

    // Spazi e Unicode nel percorso, con file dell'utente nella cartella: l'aggiornamento non li tocca e non
    // lascia versioni precedenti che un avvio successivo ripristinerebbe.
    options.dir = base + L"\\Utente è 日本 con spazi\\Programs\\DeZippa";
    const std::wstring& own = options.dir;
    auto kept = [&] { return Read(own + L"\\mio.txt") == "mio" && Read(own + L"\\licenses\\mia.txt") == "mia"; };
    bool installed = dz::setup::Install(Payload("uno"), options) == Result::Ok;
    Write(own + L"\\mio.txt", "mio");
    Write(own + L"\\licenses\\mia.txt", "mia");
    bool updated = installed;
    for (const char* version : {"due", "tre"})
        updated = updated && dz::setup::Install(Payload(version), options) == Result::Ok && Holds(own, version) &&
                  kept() && !Leftovers(own);
    Check("installer-aggiornamento-conserva-file-utente", updated);
    options.failAt = dz::setup::kCopied;
    Check("installer-dopo-aggiornamenti-nessun-ritorno-indietro",
          dz::setup::Install(Payload("quattro"), options) == Result::Failed && Holds(own, "tre") && kept());
    options.failAt = -1;

    // Un residuo che non si puo' svuotare (stesso nome gia' presente) non deve bloccare la conferma.
    CreateDirectoryW((own + L".trash").c_str(), nullptr);
    Write(own + L".trash\\mio.txt", "vecchio");
    const bool blocked = dz::setup::Install(Payload("quattro"), options) == Result::Ok && Holds(own, "quattro");
    options.failAt = dz::setup::kCopied;
    Check("installer-residuo-non-svuotabile",
          blocked && dz::setup::Install(Payload("due"), options) == Result::Failed && Holds(own, "quattro") &&
          !Present(own + L".old") && kept() && Read(own + L".trash\\mio.txt") == "vecchio");
    options.failAt = -1;
    DeleteFileW((own + L".trash\\mio.txt").c_str());
    RemoveDirectoryW((own + L".trash").c_str());

    // Eseguibile sparito (per esempio tolto da un antivirus): reinstallare ripara.
    DeleteFileW((own + L"\\DeZippa.exe").c_str());
    Check("installer-ripara-eseguibile-mancante", dz::setup::Install(Payload("due"), options) == Result::Ok &&
          Holds(own, "due") && kept() && !Leftovers(own));

    // Un file di sola lettura non deve restare indietro.
    SetFileAttributesW((own + L"\\DeZippa.exe").c_str(), FILE_ATTRIBUTE_READONLY);
    Check("installer-sola-lettura-aggiornato", dz::setup::Install(Payload("tre"), options) == Result::Ok &&
          Holds(own, "tre") && !Leftovers(own));
    SetFileAttributesW((own + L"\\DeZippa.exe").c_str(), FILE_ATTRIBUTE_READONLY);
    Check("installer-sola-lettura-rimosso", dz::setup::Uninstall(kInstalled, options) == Result::Ok &&
          !Present(own + L"\\DeZippa.exe") && kept() && !listed());

    // Errore di scrittura a copia iniziata: nulla resta.
    options.dir = base + L"\\copia\\DeZippa";
    std::vector<dz::setup::File> broken = Payload("uno");
    broken.push_back(broken.front());  // stesso nome due volte: la seconda scrittura fallisce
    Check("installer-copia-fallita-nulla-resta", dz::setup::Install(broken, options) == Result::Failed &&
          !Present(options.dir) && !Leftovers(options.dir) && !registered() && !listed());

    RegCloseKey(root);
    RegDeleteTreeW(HKEY_CURRENT_USER, keyPath.c_str());
}

// --- Installer: finalizzazione, metadati e reparse point. ---

// Scrittura diretta: il valore di una versione precedente, distinguibile da quella compilata.
void Seed(HKEY root) {
    const wchar_t version[] = L"0.0.1-prima";
    const DWORD size = 12345;
    RegSetKeyValueW(root, kUninstallPath, L"DisplayVersion", REG_SZ, version, sizeof(version));
    RegSetKeyValueW(root, kUninstallPath, L"EstimatedSize", REG_DWORD, &size, sizeof(size));
}

// Tutti i valori della voce in "App installate", per confrontarla prima e dopo.
std::wstring Metadata(HKEY root) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, kUninstallPath, 0, KEY_READ, &key) != ERROR_SUCCESS) return L"-";
    std::wstring out;
    for (DWORD i = 0;; ++i) {
        wchar_t name[256];
        BYTE data[4096];
        DWORD length = 256, size = sizeof(data), type = 0;
        if (RegEnumValueW(key, i, name, &length, nullptr, &type, data, &size) != ERROR_SUCCESS) break;
        out += std::wstring(name) + L"=";
        for (DWORD b = 0; b < size; ++b) out += std::to_wstring(data[b]) + L",";
        out += L";";
    }
    RegCloseKey(key);
    return out;
}

std::wstring Version(HKEY root) {
    wchar_t text[64] = L"-";
    DWORD size = sizeof(text);
    RegGetValueW(root, kUninstallPath, L"DisplayVersion", RRF_RT_REG_SZ, nullptr, text, &size);
    return text;
}

// Il processo figlio installa e viene terminato subito dopo il passo indicato.
DWORD Interrupted(const std::wstring& self, int step, const std::wstring& dir, const std::wstring& keyPath) {
    std::wstring command = L"\"" + self + L"\" --interrompi " + std::to_wstring(step) + L" \"" + dir + L"\" " + keyPath;
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    DWORD code = 0;
    if (CreateProcessW(self.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) {
        WaitForSingleObject(process.hProcess, 60000);
        GetExitCodeProcess(process.hProcess, &code);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    return code;
}

// Junction: non richiede privilegi.
bool Junction(const std::wstring& link, const std::wstring& target) {
    std::wstring command = L"cmd.exe /d /c mklink /J \"" + link + L"\" \"" + target + L"\" >nul";
    wchar_t shell[MAX_PATH];
    GetEnvironmentVariableW(L"ComSpec", shell, MAX_PATH);
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    DWORD code = 1;
    if (CreateProcessW(shell, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) {
        WaitForSingleObject(process.hProcess, 60000);
        GetExitCodeProcess(process.hProcess, &code);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    return code == 0 && Present(link);
}

// Cartella estranea con file dagli stessi nomi dei nostri: nessuna operazione deve toccarli.
void Sentinels(const std::wstring& folder) {
    CreateDirectoryW(folder.c_str(), nullptr);
    CreateDirectoryW((folder + L"\\licenses").c_str(), nullptr);
    for (const auto& name : kInstalled) Write(folder + L"\\" + name, "sentinella");
    Write(folder + L"\\l.txt", "sentinella");
}

bool Untouched(const std::wstring& folder) {
    int entries = 0;
    for (const wchar_t* pattern : {L"\\*", L"\\licenses\\*"}) {
        WIN32_FIND_DATAW data;
        const HANDLE find = FindFirstFileW((folder + pattern).c_str(), &data);
        if (find == INVALID_HANDLE_VALUE) return false;
        do {
            const std::wstring name = data.cFileName;
            if (name != L"." && name != L"..") ++entries;
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    for (const auto& name : kInstalled)
        if (Read(folder + L"\\" + name) != "sentinella") return false;
    return Read(folder + L"\\l.txt") == "sentinella" && entries == 5;  // 3 nostri, licenses, l.txt
}

// Nomi di prova, solo ASCII.
std::string Ascii(const wchar_t* text) {
    std::string out;
    while (*text) out += static_cast<char>(*text++);
    return out;
}

void InstallerHardening(const std::wstring& self) {
    using dz::setup::Result;
    const std::wstring base = Folder(L"rinforzo");
    const std::wstring keyPath = L"Software\\DeZippaUnitTest-rinforzo-" + std::to_wstring(GetCurrentProcessId());
    HKEY root = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, keyPath.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &root, nullptr) !=
        ERROR_SUCCESS)
        return Check("installer-rinforzo-chiave-di-prova", false);
    dz::setup::Options options;
    options.root = root;
    options.profile = false;
    const std::wstring& dir = options.dir;
    auto install = [&](const char* version) { return dz::setup::Install(Payload(version), options); };
    auto recoverOnly = [&] {  // recupera e si ferma prima di cambiare versione
        options.failAt = dz::setup::kCopied;
        const Result result = install("scartata");
        options.failAt = -1;
        return result == Result::Failed;
    };

    // Dopo la conferma la versione precedente non si riesce a spostare (un altro programma la tiene aperta).
    options.dir = base + L"\\bloccata\\DeZippa";
    install("uno");
    Seed(root);
    HANDLE held = INVALID_HANDLE_VALUE;
    options.afterStep = [&](int step) {
        if (step == dz::setup::kRecorded)
            held = CreateFileW((dir + L".old\\DeZippa.exe").c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_EXISTING, 0, nullptr);
    };
    const Result blocked = install("due");
    options.afterStep = nullptr;
    const bool stuck = held != INVALID_HANDLE_VALUE && Present(dir + L".old");
    const bool whileHeld = install("tre") == Result::InUse && Holds(dir, "due") && Version(root) == dz::setup::kVersion;
    const bool notRemovable = dz::setup::Uninstall(kInstalled, options) == Result::Failed && Metadata(root) != L"-";
    CloseHandle(held);
    Check("installer-vecchia-bloccata-esito", blocked == Result::Ok && stuck && whileHeld);
    Check("installer-vecchia-bloccata-mai-ripristinata",
          recoverOnly() && Holds(dir, "due") && Version(root) == dz::setup::kVersion && !Present(dir + L".old"));
    Check("installer-vecchia-bloccata-disinstallazione", notRemovable && install("tre") == Result::Ok &&
          Holds(dir, "tre") && !Leftovers(dir));

    // Errore su ciascun valore del registro, e dopo averli scritti tutti: restano file e metadati di prima.
    options.dir = base + L"\\metadati\\DeZippa";
    install("uno");
    Seed(root);
    const std::wstring before = Metadata(root);
    bool partial = true;
    for (int value = 0; value < 10; ++value) {
        options.failValueAt = value;
        partial = partial && install("due") == Result::Failed && Holds(dir, "uno") && Metadata(root) == before &&
                  !Leftovers(dir);
    }
    options.failValueAt = -1;
    Check("installer-registro-parziale-annullato", partial);
    options.failAt = dz::setup::kRecorded;
    Check("installer-registro-completo-annullato",
          install("due") == Result::Failed && Holds(dir, "uno") && Metadata(root) == before);
    options.failAt = -1;

    // Terminato dopo la scrittura dei metadati: file e metadati tornano insieme a quelli di prima.
    const bool killed = Interrupted(self, dz::setup::kRecorded, dir, keyPath) == 77;
    Check("installer-registro-interrotto-coerente",
          killed && recoverOnly() && Holds(dir, "uno") && Metadata(root) == before && !Leftovers(dir));

    // Terminato subito dopo la conferma: restano file e metadati nuovi, e la versione di prima non torna.
    Seed(root);
    const bool done = Interrupted(self, dz::setup::kCommitted, dir, keyPath) == 77;
    const bool pending = Present(dir + L".old");
    Check("installer-interrotto-dopo-conferma", done && pending && recoverOnly() && Holds(dir, "interrotta") &&
          Version(root) == dz::setup::kVersion && !Leftovers(dir));

    // Un collegamento che l'utente ha messo nella cartella sopravvive all'aggiornamento, e cio' a cui punta
    // non viene toccato.
    Sentinels(base + L"\\collegato");
    const bool mine = Junction(dir + L"\\mia-giunzione", base + L"\\collegato");
    Check("installer-giunzione-utente-conservata", mine && install("due") == Result::Ok && Holds(dir, "due") &&
          Read(dir + L"\\mia-giunzione\\l.txt") == "sentinella" && !Leftovers(dir) &&
          Untouched(base + L"\\collegato"));

    // Reparse point alla radice di ciascuna cartella di lavoro.
    for (const wchar_t* suffix : {L".new", L".old", L".trash"}) {
        const std::wstring label = std::wstring(L"giunzione") + suffix;
        options.dir = base + L"\\" + label + L"\\DeZippa";
        const std::wstring outside = base + L"\\" + label + L"-fuori";
        Sentinels(outside);
        const bool ready = install("uno") == Result::Ok && Junction(dir + suffix, outside);
        install("due");
        recoverOnly();
        dz::setup::Uninstall(kInstalled, options);
        const std::string name = "installer-giunzione-radice-" + Ascii(suffix + 1);
        Check(name.c_str(), ready && Untouched(outside));
    }

    // La cartella di installazione stessa e' una giunzione: non si installa e non si cancella attraverso.
    options.dir = base + L"\\radice\\DeZippa";
    CreateDirectoryW((base + L"\\radice").c_str(), nullptr);
    Sentinels(base + L"\\radice-fuori");
    const bool linked = Junction(dir, base + L"\\radice-fuori");
    const Result over = install("uno");
    const Result removal = dz::setup::Uninstall(kInstalled, options);
    Check("installer-giunzione-cartella-rifiutata",
          linked && over == Result::Foreign && removal != Result::Ok && Untouched(base + L"\\radice-fuori"));

    // Reparse point annidato: "licenses" sostituita da una giunzione, nella cartella installata e in quelle di lavoro.
    for (const wchar_t* suffix : {L"", L".new", L".old", L".trash"}) {
        const std::wstring label = std::wstring(L"annidata") + suffix;
        options.dir = base + L"\\" + label + L"\\DeZippa";
        const std::wstring outside = base + L"\\" + label + L"-fuori";
        Sentinels(outside);
        bool ready = install("uno") == Result::Ok;
        const std::wstring where = dir + suffix;
        if (*suffix) {
            CreateDirectoryW(where.c_str(), nullptr);
        } else {
            DeleteFileW((where + L"\\licenses\\l.txt").c_str());
            RemoveDirectoryW((where + L"\\licenses").c_str());
        }
        ready = ready && Junction(where + L"\\licenses", outside);
        Write(dir + L"\\mio.txt", "mio");
        install("due");
        recoverOnly();
        dz::setup::Uninstall(kInstalled, options);
        const std::string name =
            "installer-giunzione-annidata-" + (*suffix ? Ascii(suffix + 1) : std::string("dir"));
        Check(name.c_str(), ready && Untouched(outside) && Read(dir + L"\\mio.txt") == "mio");
    }

    RegCloseKey(root);
    RegDeleteTreeW(HKEY_CURRENT_USER, keyPath.c_str());
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc == 5 && std::wstring(argv[1]) == L"--interrompi") {
        dz::setup::Options options;
        options.dir = argv[3];
        options.profile = false;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, argv[4], 0, KEY_ALL_ACCESS, &options.root) != ERROR_SUCCESS) return 2;
        const int at = _wtoi(argv[2]);
        options.afterStep = [at](int step) { if (step == at) TerminateProcess(GetCurrentProcess(), 77); };
        dz::setup::Install(Payload("interrotta"), options);
        return 0;
    }
    if (argc == 4 && std::wstring(argv[1]) == L"--muori") {
        HKEY root = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, argv[3], 0, KEY_ALL_ACCESS, &root) != ERROR_SUCCESS) return 2;
        dz::assoc::Options options;
        options.root = root;
        options.beforeCommit = [] { TerminateProcess(GetCurrentProcess(), 77); };
        if (std::wstring(argv[2]) == L"rimozione")
            dz::assoc::Unregister(options);
        else
            dz::assoc::Register(L"C:\\x\\DeZippa.exe", options);
        return 3;
    }
    if (argc < 2) return 64;
    work = argv[1];
    Protocol();
    ForeignObject(L"estraneo", "staging-oggetto-estraneo", false);
    ForeignObject(L"estraneo-interno", "staging-oggetto-estraneo-interno", true);
    LateChanges();
    SpaceRunsOut();
    MarkOfTheWeb();
    Names();
    DisplayNames();
    Volumes();
    Secrets();
    Associations();
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    Installer(self);
    InstallerHardening(self);
    return 0;
}
