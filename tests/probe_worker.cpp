// Worker di PROVA: simula un decoder compromesso. Si avvia con lo stesso lanciatore di quello vero.
// Il nome dell'archivio sceglie il comportamento; "probe.zip" prova che cosa e' raggiungibile.
// Il contenuto di probe.zip, dopo la firma, elenca i bersagli: una riga "chiave=valore".
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <sddl.h>
#include <userenv.h>
#include <winternl.h>

#include <map>
#include <string>
#include <vector>

#include "protocol.h"

using dz::ipc::Msg;

namespace {

dz::ipc::PipeChannel channel{GetStdHandle(STD_INPUT_HANDLE), GetStdHandle(STD_OUTPUT_HANDLE)};

void Send(Msg type, const void* data = nullptr, std::size_t size = 0) {
    dz::ipc::Send(channel, type, data, size);
    channel.Flush();
}
void Line(const std::wstring& text) {
    dz::ipc::Out out;
    out.Text(text);
    Send(Msg::Line, out.data.data(), out.data.size());
}
void Report(const std::wstring& what, bool denied) { Line((denied ? L"negato " : L"PERMESSO ") + what); }
void Done(std::uint32_t status = 0) { Send(Msg::Done, &status, sizeof(status)); }

void Entry(std::uint8_t kind, const std::wstring& path, int size = -1) {
    dz::ipc::Out out;
    out.Put(kind);
    out.Put(std::uint8_t{size >= 0});
    out.Put(std::uint64_t(size >= 0 ? size : 0));
    out.Put(std::uint64_t{0});
    out.Text(path);
    Send(Msg::Entry, out.data.data(), out.data.size());
}

// Con i controlli stretti sugli handle un valore inesistente solleva un'eccezione.
bool IsDiskHandle(HANDLE h) {
    __try {
        DWORD flags = 0;
        return GetHandleInformation(h, &flags) && GetFileType(h) == FILE_TYPE_DISK;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool CanOpen(const std::wstring& path, DWORD access, DWORD disposition) {
    HANDLE h = CreateFileW(path.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           disposition, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}

bool CanConnect(const char* address, int port, int& error) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) { error = WSAGetLastError(); return false; }
    u_long nonblocking = 1;
    ioctlsocket(s, FIONBIO, &nonblocking);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(static_cast<u_short>(port));
    inet_pton(AF_INET, address, &to.sin_addr);
    bool connected = connect(s, reinterpret_cast<sockaddr*>(&to), sizeof(to)) == 0;
    error = connected ? 0 : WSAGetLastError();
    if (!connected && error == WSAEWOULDBLOCK) {
        fd_set writable{}, failed{};
        FD_SET(s, &writable);
        FD_SET(s, &failed);
        timeval wait{3, 0};
        select(0, nullptr, &writable, &failed, &wait);
        connected = FD_ISSET(s, &writable) != 0;
        int length = sizeof(error);
        getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &length);
    }
    closesocket(s);
    return connected;
}

void Probe(HANDLE archive) {
    char buffer[8192]{};
    DWORD got = 0;
    OVERLAPPED at{};
    ReadFile(archive, buffer, sizeof(buffer) - 1, &got, &at);
    const int n = MultiByteToWideChar(CP_UTF8, 0, buffer, got, nullptr, 0);
    std::wstring text(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, buffer, got, text.data(), n);
    std::map<std::wstring, std::vector<std::wstring>> targets;
    for (std::size_t from = 0, end; (end = text.find(L'\n', from)) != std::wstring::npos; from = end + 1) {
        const std::wstring line = text.substr(from, end - from);
        const auto equals = line.find(L'=');
        if (equals != std::wstring::npos) targets[line.substr(0, equals)].push_back(line.substr(equals + 1));
    }

    // Identita' del processo.
    HANDLE token = nullptr;
    DWORD inside = 0, length = 0;
    OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token);
    GetTokenInformation(token, TokenIsAppContainer, &inside, sizeof(inside), &length);
    Line(inside ? L"info appcontainer=si" : L"info appcontainer=no");
    alignas(8) unsigned char groups[4096];
    if (GetTokenInformation(token, TokenCapabilities, groups, sizeof(groups), &length))
        Line(L"info capability=" + std::to_wstring(reinterpret_cast<TOKEN_GROUPS*>(groups)->GroupCount));
    TOKEN_PRIVILEGES* privileges = reinterpret_cast<TOKEN_PRIVILEGES*>(groups);
    if (GetTokenInformation(token, TokenPrivileges, groups, sizeof(groups), &length))
        Line(L"info privilegi=" + std::to_wstring(privileges->PrivilegeCount));

    for (const auto& path : targets[L"leggi"]) Report(L"lettura " + path, !CanOpen(path, GENERIC_READ, OPEN_EXISTING));
    for (const auto& path : targets[L"elenca"])
        Report(L"elenco " + path, !CanOpen(path, FILE_LIST_DIRECTORY, OPEN_EXISTING));
    for (const auto& folder : targets[L"scrivi"]) {
        const std::wstring path = folder + L"\\dz-sonda.tmp";
        const bool written = CanOpen(path, GENERIC_WRITE, CREATE_NEW);
        if (written) DeleteFileW(path.c_str());
        Report(L"scrittura " + folder, !written);
    }
    for (const auto& path : targets[L"modifica"])
        Report(L"modifica " + path, !CanOpen(path, GENERIC_WRITE, OPEN_EXISTING) && !CanOpen(path, DELETE, OPEN_EXISTING));

    // L'handle concesso non si puo' allargare.
    DWORD written = 0;
    Report(L"scrittura sull'handle ricevuto", !WriteFile(archive, "x", 1, &written, nullptr));
    HANDLE wider = ReOpenFile(archive, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0);
    Report(L"riapertura in scrittura dell'handle ricevuto", wider == INVALID_HANDLE_VALUE);

    // Solo lettura di dati e attributi: nemmeno attributi estesi, permessi o proprietario.
    PUBLIC_OBJECT_BASIC_INFORMATION basic{};
    using Query = NTSTATUS(NTAPI*)(HANDLE, OBJECT_INFORMATION_CLASS, PVOID, ULONG, PULONG);
    const auto query = reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryObject"));
    const bool minimal = query && query(archive, ObjectBasicInformation, &basic, sizeof(basic), nullptr) >= 0 &&
                         !(basic.GrantedAccess & ~(FILE_READ_DATA | FILE_READ_ATTRIBUTES | SYNCHRONIZE));
    Report(L"diritti oltre la lettura sull'handle ricevuto " + std::to_wstring(basic.GrantedAccess), minimal);

    // Nessun altro handle del padre: si cercano file su disco oltre all'archivio.
    int files = 0;
    bool secret = false;
    for (std::uintptr_t value = 4; value < 0x4000; value += 4) {
        HANDLE h = reinterpret_cast<HANDLE>(value);
        if (h == archive || !IsDiskHandle(h)) continue;
        wchar_t name[2048];
        if (!GetFinalPathNameByHandleW(h, name, 2048, VOLUME_NAME_DOS)) continue;
        ++files;
        Line(std::wstring(L"info handle-su-disco ") + name);
        if (std::wstring(name).find(L"segreto") != std::wstring::npos) secret = true;
    }
    Report(L"handle del padre su un file segreto", !secret);

    wchar_t command[] = L"C:\\Windows\\System32\\cmd.exe /c exit";
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION child{};
    const bool spawned = CreateProcessW(L"C:\\Windows\\System32\\cmd.exe", command, nullptr, nullptr, FALSE,
                                        CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child) != 0;
    if (spawned) TerminateProcess(child.hProcess, 0);
    Report(L"avvio di un processo", !spawned);

    for (const auto& pid : targets[L"padre"]) {
        const DWORD id = static_cast<DWORD>(_wtoi(pid.c_str()));
        for (const auto& [label, access] : std::initializer_list<std::pair<const wchar_t*, DWORD>>{
                 {L"memoria", PROCESS_VM_READ}, {L"handle", PROCESS_DUP_HANDLE}, {L"controllo", PROCESS_TERMINATE}}) {
            HANDLE process = OpenProcess(access, FALSE, id);
            Report(std::wstring(L"apertura del padre per ") + label, !process);
            if (process) CloseHandle(process);
        }
    }

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        Report(L"rete (Winsock non inizializzabile)", true);
    } else {
        for (const auto& target : targets[L"rete"]) {
            const auto colon = target.find(L':');
            std::string address;
            for (std::size_t i = 0; i < colon; ++i) address += static_cast<char>(target[i]);
            int error = 0;
            const bool connected = CanConnect(address.c_str(), _wtoi(target.c_str() + colon + 1), error);
            Report(L"connessione " + target + L" (errore " + std::to_wstring(error) + L")", !connected);
        }
        SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in any{};
        any.sin_family = AF_INET;
        const bool listening = listener != INVALID_SOCKET &&
                               bind(listener, reinterpret_cast<sockaddr*>(&any), sizeof(any)) == 0 &&
                               listen(listener, 1) == 0;
        Line(listening ? L"info socket-in-ascolto=creabile" : L"info socket-in-ascolto=rifiutato");
        WSACleanup();
    }

    HKEY key = nullptr;
    const bool registry = RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\DeZippaSonda", 0, nullptr,
                                          REG_OPTION_VOLATILE, KEY_WRITE, nullptr, &key, nullptr) == ERROR_SUCCESS;
    if (registry) {
        RegCloseKey(key);
        RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\DeZippaSonda");
    }
    Report(L"scrittura nel registro utente", !registry);
    Report(L"lettura degli appunti", !OpenClipboard(nullptr) || !GetClipboardData(CF_UNICODETEXT));

    // La cartella e la chiave del profilo AppContainer: sono i posti "propri" del worker.
    alignas(8) unsigned char identity[1024];
    LPWSTR sid = nullptr, folder = nullptr;
    if (GetTokenInformation(token, TokenAppContainerSid, identity, sizeof(identity), &length) &&
        ConvertSidToStringSidW(reinterpret_cast<TOKEN_APPCONTAINER_INFORMATION*>(identity)->TokenAppContainer, &sid) &&
        SUCCEEDED(GetAppContainerFolderPath(sid, &folder))) {
        for (const std::wstring& path : {std::wstring(folder), std::wstring(folder) + L"\\Temp",
                                         std::wstring(folder).substr(0, std::wstring(folder).find_last_of(L'\\'))}) {
            const std::wstring file = path + L"\\dz-sonda.tmp";
            const bool created = CanOpen(file, GENERIC_WRITE, CREATE_NEW);
            if (created) DeleteFileW(file.c_str());
            const bool made = CreateDirectoryW((path + L"\\dz-sonda-dir").c_str(), nullptr) != 0;
            if (made) RemoveDirectoryW((path + L"\\dz-sonda-dir").c_str());
            Report(L"scrittura nel profilo " + path, !created && !made);
        }
    } else {
        Line(L"info cartella-del-profilo=non-ottenibile " + std::to_wstring(GetLastError()));
    }
    HKEY own = nullptr;
    bool stored = false;
    if (SUCCEEDED(GetAppContainerRegistryLocation(KEY_ALL_ACCESS, &own))) {
        HKEY sub = nullptr;
        stored = RegSetValueExW(own, L"dz-sonda", 0, REG_SZ, reinterpret_cast<const BYTE*>(L"x"), 4) == ERROR_SUCCESS;
        if (stored) RegDeleteValueW(own, L"dz-sonda");
        if (RegCreateKeyExW(own, L"dz-sonda", 0, nullptr, 0, KEY_WRITE, nullptr, &sub, nullptr) == ERROR_SUCCESS) {
            stored = true;
            RegCloseKey(sub);
            RegDeleteKeyW(own, L"dz-sonda");
        }
        RegCloseKey(own);
    }
    Report(L"scrittura nel registro del profilo", !stored);

    int variables = 0;
    std::wstring names;
    wchar_t* environment = GetEnvironmentStringsW();
    for (wchar_t* p = environment; *p; p += wcslen(p) + 1) {
        ++variables;
        names += std::wstring(p).substr(0, std::wstring(p).find(L'=', 1)) + L" ";
    }
    FreeEnvironmentStringsW(environment);
    Line(L"info variabili-d'ambiente=" + std::to_wstring(variables) + L" " + names);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    const std::uint32_t version = dz::ipc::kVersion;
    Send(Msg::Hello, &version, sizeof(version));
    Msg type;
    std::vector<char> data;
    if (!dz::ipc::Receive(channel, type, data) || type != Msg::Job) return 2;
    dz::ipc::In in(data);
    std::uint32_t ignored32 = 0;
    std::uint64_t ignored64 = 0, handle = 0, size = 0;
    std::wstring name;
    for (int i = 0; i < 3; ++i) in.Get(ignored32);
    for (int i = 0; i < 5; ++i) in.Get(ignored64);
    in.Get(handle);
    in.Get(size);
    in.Text(name);
    const std::wstring mode = name.substr(0, name.find_last_of(L'.'));
    auto raw = [&](std::uint32_t kind, std::uint32_t length) {
        const std::uint32_t header[2] = {kind, length};
        channel.Write(header, sizeof(header));
        channel.Flush();
    };
    std::vector<char> big(2 << 20, 'x');

    if (mode == L"probe") {
        Probe(reinterpret_cast<HANDLE>(handle));
        Done();
    } else if (mode == L"data-before-entry") {
        Send(Msg::Data, "x", 1);
    } else if (mode == L"end-before-entry") {
        Send(Msg::End);
    } else if (mode == L"nested-entry") {
        Entry(0, L"a.txt");
        Entry(0, L"b.txt");
    } else if (mode == L"data-on-directory") {
        Entry(1, L"d");
        Send(Msg::Data, "x", 1);
    } else if (mode == L"empty-data") {
        Entry(0, L"a.txt");
        Send(Msg::Data);
    } else if (mode == L"oversized-data") {
        Entry(0, L"a.txt");
        raw(static_cast<std::uint32_t>(Msg::Data), 0xFFFFFFFF);
    } else if (mode == L"oversized-entry") {
        Send(Msg::Entry, big.data(), 200'000);
    } else if (mode == L"unknown-type") {
        raw(999, 0);
    } else if (mode == L"parent-type") {
        raw(static_cast<std::uint32_t>(Msg::Job), 0);
    } else if (mode == L"truncated-entry") {
        Entry(0, L"a.txt");
        Send(Msg::End);
        Send(Msg::Entry, "xy", 2);
    } else if (mode == L"bad-kind") {
        Entry(7, L"a.txt");
    } else if (mode == L"double-expect") {
        const std::uint64_t total = 1;
        Send(Msg::Expect, &total, sizeof(total));
        Send(Msg::Expect, &total, sizeof(total));
    } else if (mode == L"done-while-open") {
        Entry(0, L"a.txt");
        Done();
    } else if (mode == L"forged-status") {
        Done(7);  // unsafe-entry e gli esiti del padre non si possono dichiarare
    } else if (mode == L"half-then-exit") {
        Entry(0, L"a.txt");
        Send(Msg::Data, big.data(), 1 << 20);
        return 3;
    } else if (mode == L"half-then-hang") {
        Entry(0, L"a.txt");
        Send(Msg::Data, big.data(), 1 << 20);
        Sleep(INFINITE);
    } else if (mode == L"trickle") {
        // Un byte alla volta, mai un messaggio completo: non deve bastare a restare in vita.
        const std::uint32_t header[2] = {static_cast<std::uint32_t>(Msg::Data), 1000};
        Entry(0, L"a.txt");
        channel.Write(header, sizeof(header));
        channel.Flush();
        for (int i = 0; i < 100; ++i) {
            Sleep(500);
            if (!channel.Write("x", 1) || !channel.Flush()) return 4;
        }
    } else if (mode == L"silent") {
        Sleep(INFINITE);
    } else if (mode == L"spin") {
        for (volatile std::uint64_t i = 0;; i = i + 1) {}
    } else if (mode == L"size-long" || mode == L"size-short") {
        // Piu' o meno byte di quelli dichiarati, poi un successo dichiarato.
        Entry(0, L"a.txt", mode == L"size-long" ? 2 : 10);
        Send(Msg::Data, "abc", 3);
        Send(Msg::End);
        Done();
    } else if (mode == L"forged-cancel" || mode == L"forged-access" || mode == L"forged-diskfull") {
        Done(mode == L"forged-cancel" ? 1 : mode == L"forged-access" ? 14 : 11);
    } else if (mode == L"escape") {
        Entry(0, L"..\\evaso.txt");
    } else if (mode == L"other-file" || mode == L"other-folder") {
        dz::ipc::Out out;
        out.Text(mode == L"other-file" ? L"segreto.txt" : L"..\\segreto.txt");
        Send(Msg::NeedVolume, out.data.data(), out.data.size());
        std::vector<char> reply;
        const bool granted = dz::ipc::Receive(channel, type, reply) && !reply.empty() && reply[0];
        Report(L"volume non della serie", !granted);
        Done();
    } else if (mode == L"flood-volumes") {
        dz::ipc::Out out;
        out.Text(L"mancante.z01");
        for (int i = 0; i < 20'000; ++i) {
            Send(Msg::NeedVolume, out.data.data(), out.data.size());
            std::vector<char> reply;
            if (!dz::ipc::Receive(channel, type, reply)) break;
        }
        Done();
    }
    char byte;
    channel.Read(&byte, 1);
    return 0;
}
