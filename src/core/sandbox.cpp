#include "sandbox.h"

#include <aclapi.h>
#include <objbase.h>
#include <sddl.h>
#include <userenv.h>

#include <memory>
#include <vector>

#include "fs.h"

namespace dz {
namespace {

// Windows avvia un AppContainer solo se il suo profilo (per utente, senza amministratore) esiste.
constexpr wchar_t kContainerName[] = L"anSofts.DeZippa.Worker";

std::wstring LowerName() {
    std::wstring name = kContainerName;
    CharLowerBuffW(name.data(), static_cast<DWORD>(name.size()));
    return name;
}

struct Sid {
    PSID value = nullptr;
    ~Sid() { if (value) FreeSid(value); }
};

struct Handle {
    HANDLE value = nullptr;
    ~Handle() { if (value) CloseHandle(value); }
};

std::wstring ProfileFolder(PSID sid) {
    LPWSTR text = nullptr;
    PWSTR path = nullptr;
    std::wstring result;
    if (ConvertSidToStringSidW(sid, &text) && SUCCEEDED(GetAppContainerFolderPath(text, &path))) result = path;
    if (path) CoTaskMemFree(path);
    if (text) LocalFree(text);
    return result;
}

bool Mentions(PACL acl, PSID sid) {
    for (DWORD i = 0; acl && i < acl->AceCount; ++i) {
        ACCESS_ALLOWED_ACE* ace = nullptr;
        if (GetAce(acl, i, reinterpret_cast<void**>(&ace)) && ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE &&
            EqualSid(&ace->SidStart, sid))
            return true;
    }
    return false;
}

// Il profilo nasce con una cartella e una chiave di registro scrivibili dal pacchetto: un worker
// compromesso potrebbe lasciarvi dati tra un'estrazione e l'altra. Si tolgono quei permessi:
// restano l'utente (proprietario), SYSTEM e gli amministratori.
bool Seal(std::wstring name, SE_OBJECT_TYPE type, PSID package) {
    PACL current = nullptr;
    PSECURITY_DESCRIPTOR existing = nullptr;
    if (GetNamedSecurityInfoW(name.c_str(), type, DACL_SECURITY_INFORMATION, nullptr, nullptr, &current, nullptr,
                              &existing) != ERROR_SUCCESS)
        return false;
    const bool open = Mentions(current, package);
    LocalFree(existing);
    if (!open) return true;

    HANDLE token = nullptr;
    alignas(8) unsigned char user[512];
    DWORD length = 0;
    LPWSTR userText = nullptr;
    const bool known = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) &&
                       GetTokenInformation(token, TokenUser, user, sizeof(user), &length) &&
                       ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(user)->User.Sid, &userText);
    if (token) CloseHandle(token);
    if (!known) return false;
    const wchar_t* all = type == SE_REGISTRY_KEY ? L"KA" : L"FA";
    std::wstring sddl = L"D:P";
    for (const std::wstring& who : {std::wstring(L"SY"), std::wstring(L"BA"), std::wstring(userText)})
        sddl += L"(A;OICI;" + std::wstring(all) + L";;;" + who + L")";
    LocalFree(userText);

    PSECURITY_DESCRIPTOR descriptor = nullptr;
    PACL wanted = nullptr;
    BOOL present = FALSE, defaulted = FALSE;
    bool done = ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &descriptor,
                                                                     nullptr) &&
                GetSecurityDescriptorDacl(descriptor, &present, &wanted, &defaulted) &&
                SetNamedSecurityInfoW(name.data(), type, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                      nullptr, nullptr, wanted, nullptr) == ERROR_SUCCESS;
    if (descriptor) LocalFree(descriptor);
    return done;
}

bool Grants(PACL acl, PSID sid) {
    constexpr DWORD kNeeded = FILE_READ_DATA | FILE_EXECUTE;
    for (DWORD i = 0; acl && i < acl->AceCount; ++i) {
        ACCESS_ALLOWED_ACE* ace = nullptr;
        if (GetAce(acl, i, reinterpret_cast<void**>(&ace)) && ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE &&
            !(ace->Header.AceFlags & INHERIT_ONLY_ACE) && EqualSid(&ace->SidStart, sid) &&
            ((ace->Mask & kNeeded) == kNeeded || (ace->Mask & GENERIC_ALL)))
            return true;
    }
    return false;
}

// Lettura ed esecuzione sul singolo file, solo per il nostro AppContainer. Se il permesso c'e' gia'
// (per esempio in Program Files, concesso a tutti i pacchetti) non si tocca nulla: false solo se
// l'accesso non c'e' e non si puo' aggiungere.
bool GrantRead(const std::wstring& path, PSID sid) {
    std::wstring name = fs::Long(path);
    PACL old = nullptr, merged = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (GetNamedSecurityInfoW(name.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &old, nullptr,
                              &descriptor) != ERROR_SUCCESS)
        return false;
    bool granted = Grants(old, sid);
    PSID packages = nullptr;  // ALL APPLICATION PACKAGES
    if (!granted && ConvertStringSidToSidW(L"S-1-15-2-1", &packages)) {
        granted = Grants(old, packages);
        LocalFree(packages);
    }
    if (!granted) {
        EXPLICIT_ACCESSW access{};
        access.grfAccessPermissions = FILE_GENERIC_READ | FILE_GENERIC_EXECUTE;
        access.grfAccessMode = GRANT_ACCESS;
        access.grfInheritance = NO_INHERITANCE;
        access.Trustee.TrusteeForm = TRUSTEE_IS_SID;
        access.Trustee.ptstrName = static_cast<LPWSTR>(sid);
        granted = SetEntriesInAclW(1, &access, old, &merged) == ERROR_SUCCESS &&
                  SetNamedSecurityInfoW(name.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr,
                                        merged, nullptr) == ERROR_SUCCESS;
    }
    if (merged) LocalFree(merged);
    LocalFree(descriptor);
    return granted;
}

// Profilo e permessi si preparano un processo alla volta: avvii contemporanei si disturbano e Windows
// risponde "accesso negato" o errori generici.
class LaunchLock {
public:
    LaunchLock() : mutex_(CreateMutexW(nullptr, FALSE, L"Local\\anSofts.DeZippa.Launch")) {
        if (!mutex_) return;
        const DWORD wait = WaitForSingleObject(mutex_, 30'000);
        held_ = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
    }
    ~LaunchLock() {
        if (held_) ReleaseMutex(mutex_);
        if (mutex_) CloseHandle(mutex_);
    }
    bool Held() const { return held_; }

private:
    HANDLE mutex_;
    bool held_ = false;
};

bool KeyExists(const std::wstring& path) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, READ_CONTROL, &key) != ERROR_SUCCESS) return false;
    RegCloseKey(key);
    return true;
}

bool MakeJob(std::uint64_t memoryBytes, std::uint64_t cpuSeconds, HANDLE& job) {
    job = CreateJobObjectW(nullptr, nullptr);
    if (!job) return false;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
    auto& basic = info.BasicLimitInformation;
    basic.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_ACTIVE_PROCESS |
                       JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;
    basic.ActiveProcessLimit = 1;
    if (memoryBytes) {
        basic.LimitFlags |= JOB_OBJECT_LIMIT_PROCESS_MEMORY;
        info.ProcessMemoryLimit = static_cast<SIZE_T>(memoryBytes);
    }
    if (cpuSeconds) {
        basic.LimitFlags |= JOB_OBJECT_LIMIT_PROCESS_TIME;
        basic.PerProcessUserTimeLimit.QuadPart = static_cast<LONGLONG>(cpuSeconds * 10'000'000);
    }
    JOBOBJECT_BASIC_UI_RESTRICTIONS ui{JOB_OBJECT_UILIMIT_DESKTOP | JOB_OBJECT_UILIMIT_DISPLAYSETTINGS |
                                       JOB_OBJECT_UILIMIT_EXITWINDOWS | JOB_OBJECT_UILIMIT_GLOBALATOMS |
                                       JOB_OBJECT_UILIMIT_HANDLES | JOB_OBJECT_UILIMIT_READCLIPBOARD |
                                       JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS | JOB_OBJECT_UILIMIT_WRITECLIPBOARD};
    return SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info)) &&
           SetInformationJobObject(job, JobObjectBasicUIRestrictions, &ui, sizeof(ui));
}

}  // namespace

WorkerProcess::~WorkerProcess() {
    Kill();
    for (HANDLE h : {process, job, read, write})
        if (h) CloseHandle(h);
}

bool LaunchWorker(const std::wstring& exe, std::uint64_t memoryBytes, std::uint64_t cpuSeconds,
                  WorkerProcess& worker, DWORD& error) {
    auto fail = [&](DWORD code) {
        error = code;
        return false;
    };
    auto lock = std::make_unique<LaunchLock>();
    if (!lock->Held()) return fail(ERROR_TIMEOUT);
    Sid sid;
    HRESULT profile = DeriveAppContainerSidFromAppContainerName(kContainerName, &sid.value);
    if (FAILED(profile)) return fail(static_cast<DWORD>(profile));
    std::wstring profileFolder = ProfileFolder(sid.value);
    const std::wstring storageKey = L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\"
                                 L"AppContainer\\Storage\\" + LowerName();
    // Si crea solo se manca: al primo uso, o dopo che qualcuno l'ha rimosso.
    if (profileFolder.empty() || GetFileAttributesW(profileFolder.c_str()) == INVALID_FILE_ATTRIBUTES ||
        !KeyExists(storageKey)) {
        PSID created = nullptr;
        profile = CreateAppContainerProfile(kContainerName, L"DeZippa decoder worker", L"Isolated archive decoder",
                                            nullptr, 0, &created);
        if (created) FreeSid(created);
        if (FAILED(profile) && profile != HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS))
            return fail(static_cast<DWORD>(profile));
        profileFolder = ProfileFolder(sid.value);
    }
    if (profileFolder.empty()) return fail(ERROR_PATH_NOT_FOUND);
    // Senza queste chiusure non si avvia: meglio non estrarre che isolare a meta'.
    if (!Seal(profileFolder, SE_FILE_OBJECT, sid.value) || !Seal(L"CURRENT_USER\\" + storageKey, SE_REGISTRY_KEY, sid.value))
        return fail(ERROR_ACCESS_DENIED);
    const std::wstring folder = exe.substr(0, exe.find_last_of(L'\\') + 1);
    if (GetFileAttributesW(fs::Long(exe).c_str()) == INVALID_FILE_ATTRIBUTES) return fail(ERROR_FILE_NOT_FOUND);
    if (!GrantRead(exe, sid.value) || !GrantRead(folder + L"7z.dll", sid.value)) return fail(ERROR_ACCESS_DENIED);
#ifdef __SANITIZE_ADDRESS__
    if (!GrantRead(folder + L"clang_rt.asan_dynamic-x86_64.dll", sid.value)) return fail(ERROR_ACCESS_DENIED);
#endif

    lock.reset();

    // Estremi del figlio ereditabili; quelli del padre no.
    Handle childRead, childWrite;
    if (!CreatePipe(&childRead.value, &worker.write, nullptr, 1 << 20) ||
        !CreatePipe(&worker.read, &childWrite.value, nullptr, 1 << 20) ||
        !SetHandleInformation(childRead.value, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) ||
        !SetHandleInformation(childWrite.value, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT))
        return fail(GetLastError());
    if (!MakeJob(memoryBytes, cpuSeconds, worker.job)) return fail(GetLastError());

    SECURITY_CAPABILITIES capabilities{};
    capabilities.AppContainerSid = sid.value;  // nessuna capability: niente rete
    HANDLE inherited[] = {childRead.value, childWrite.value};
    DWORD64 mitigations =
        PROCESS_CREATION_MITIGATION_POLICY_HEAP_TERMINATE_ALWAYS_ON |
        PROCESS_CREATION_MITIGATION_POLICY_BOTTOM_UP_ASLR_ALWAYS_ON |
        PROCESS_CREATION_MITIGATION_POLICY_HIGH_ENTROPY_ASLR_ALWAYS_ON |
        PROCESS_CREATION_MITIGATION_POLICY_STRICT_HANDLE_CHECKS_ALWAYS_ON |
        PROCESS_CREATION_MITIGATION_POLICY_EXTENSION_POINT_DISABLE_ALWAYS_ON |
#ifndef __SANITIZE_ADDRESS__  // il runtime di ASan genera codice
        PROCESS_CREATION_MITIGATION_POLICY_PROHIBIT_DYNAMIC_CODE_ALWAYS_ON |
#endif
        PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_NO_REMOTE_ALWAYS_ON |
        PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_NO_LOW_LABEL_ALWAYS_ON;
    DWORD child = PROCESS_CREATION_CHILD_PROCESS_RESTRICTED;

    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 5, 0, &size);
    std::vector<unsigned char> storage(size);
    auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (!InitializeProcThreadAttributeList(list, 5, 0, &size)) return fail(GetLastError());
    auto set = [&](DWORD_PTR attribute, void* value, SIZE_T bytes) {
        return UpdateProcThreadAttribute(list, 0, attribute, value, bytes, nullptr, nullptr) != 0;
    };
    const bool attributes =
        set(PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, &capabilities, sizeof(capabilities)) &&
        set(PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, sizeof(inherited)) &&
        set(PROC_THREAD_ATTRIBUTE_JOB_LIST, &worker.job, sizeof(worker.job)) &&  // nel Job fin dalla nascita
        set(PROC_THREAD_ATTRIBUTE_MITIGATION_POLICY, &mitigations, sizeof(mitigations)) &&
        set(PROC_THREAD_ATTRIBUTE_CHILD_PROCESS_POLICY, &child, sizeof(child));

    BOOL started = FALSE;
    DWORD code = GetLastError();
    PROCESS_INFORMATION process{};
    if (attributes) {
        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES | STARTF_FORCEOFFFEEDBACK;
        startup.StartupInfo.hStdInput = childRead.value;
        startup.StartupInfo.hStdOutput = childWrite.value;
        startup.lpAttributeList = list;

        // Ambiente minimo: nessuna variabile del padre (potrebbero contenere segreti).
        wchar_t windows[MAX_PATH], system[MAX_PATH];
        GetWindowsDirectoryW(windows, MAX_PATH);
        GetSystemDirectoryW(system, MAX_PATH);
        // LOCALAPPDATA e' richiesta da Windows per un AppContainer: e' quella del suo profilo.
        std::wstring environment = L"LOCALAPPDATA=" + profileFolder + L'\0' + L"SystemRoot=" + windows + L'\0';
        std::wstring command = L"\"" + exe + L"\"";
        started = CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, TRUE,
                                 EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT, environment.data(), system,
                                 &startup.StartupInfo, &process);
        code = GetLastError();
    }
    DeleteProcThreadAttributeList(list);
    if (!started) return fail(code);
    CloseHandle(process.hThread);
    worker.process = process.hProcess;
    return true;  // gli estremi del figlio si chiudono qui: se muore, la lettura fallisce
}

}  // namespace dz
