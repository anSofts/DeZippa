// File davvero "solo online": una radice di sincronizzazione di prova (Cloud Files API, senza
// amministratore) crea dei segnaposto vuoti e li riempie quando qualcuno li legge.
// Uso: dz_cloud_test DZPROTO CARTELLA_ORIGINALI CARTELLA_VUOTA NOME_PRIMO_FILE
// La registrazione e' tolta alla fine. Nessun servizio cloud reale viene contattato.
#include <windows.h>
#include <winternl.h>
#include <cfapi.h>

#include <cstdio>
#include <string>
#include <vector>

namespace {

std::wstring originals;
volatile LONG fetches = 0;

std::vector<char> Load(const std::wstring& path) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    LARGE_INTEGER size{};
    GetFileSizeEx(h, &size);
    std::vector<char> data(static_cast<std::size_t>(size.QuadPart));
    DWORD got = 0;
    ReadFile(h, data.data(), static_cast<DWORD>(data.size()), &got, nullptr);
    CloseHandle(h);
    data.resize(got);
    return data;
}

void CALLBACK Fetch(const CF_CALLBACK_INFO* info, const CF_CALLBACK_PARAMETERS*) {
    InterlockedIncrement(&fetches);
    const std::wstring name(static_cast<const wchar_t*>(info->FileIdentity), info->FileIdentityLength / sizeof(wchar_t));
    const std::vector<char> data = Load(originals + L"\\" + name);
    CF_OPERATION_INFO operation{sizeof(operation), CF_OPERATION_TYPE_TRANSFER_DATA, info->ConnectionKey,
                                info->TransferKey};
    CF_OPERATION_PARAMETERS parameters{};
    parameters.ParamSize = FIELD_OFFSET(CF_OPERATION_PARAMETERS, TransferData) + sizeof(parameters.TransferData);
    parameters.TransferData.Buffer = data.data();
    parameters.TransferData.Length.QuadPart = static_cast<LONGLONG>(data.size());
    CfExecute(&operation, &parameters);
}

bool OnlineOnly(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 5) return 64;
    const std::wstring tool = argv[1], root = argv[3], first = argv[4];
    originals = argv[2];

    CF_SYNC_REGISTRATION registration{sizeof(registration)};
    registration.ProviderName = L"DeZippaTest";
    registration.ProviderVersion = L"1";
    CF_SYNC_POLICIES policies{sizeof(policies)};
    policies.Hydration.Primary = CF_HYDRATION_POLICY_FULL;
    policies.Population.Primary = CF_POPULATION_POLICY_ALWAYS_FULL;
    const HRESULT registered = CfRegisterSyncRoot(root.c_str(), &registration, &policies,
                                                  CF_REGISTER_FLAG_DISABLE_ON_DEMAND_POPULATION_ON_ROOT);
    if (FAILED(registered)) {
        std::printf("NON-VERIFICABILE registrazione %08lx\n", static_cast<unsigned long>(registered));
        return 3;
    }
    const CF_CALLBACK_REGISTRATION callbacks[] = {{CF_CALLBACK_TYPE_FETCH_DATA, Fetch}, CF_CALLBACK_REGISTRATION_END};
    CF_CONNECTION_KEY connection{};
    int result = 1;
    if (SUCCEEDED(CfConnectSyncRoot(root.c_str(), callbacks, nullptr, CF_CONNECT_FLAG_NONE, &connection))) {
        std::vector<std::wstring> names;
        WIN32_FIND_DATAW found;
        HANDLE find = FindFirstFileW((originals + L"\\*").c_str(), &found);
        if (find != INVALID_HANDLE_VALUE) {
            do {
                if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) names.push_back(found.cFileName);
            } while (FindNextFileW(find, &found));
            FindClose(find);
        }
        bool online = !names.empty();
        for (const auto& name : names) {
            CF_PLACEHOLDER_CREATE_INFO info{};
            info.RelativeFileName = name.c_str();
            info.FsMetadata.BasicInfo.FileAttributes = FILE_ATTRIBUTE_NORMAL;
            info.FsMetadata.FileSize.QuadPart = static_cast<LONGLONG>(Load(originals + L"\\" + name).size());
            info.FileIdentity = name.c_str();
            info.FileIdentityLength = static_cast<DWORD>(name.size() * sizeof(wchar_t));
            info.Flags = CF_PLACEHOLDER_CREATE_FLAG_MARK_IN_SYNC;
            DWORD processed = 0;
            online = SUCCEEDED(CfCreatePlaceholders(root.c_str(), &info, 1, CF_CREATE_FLAG_NONE, &processed)) && online;
            online = OnlineOnly(root + L"\\" + name) && online;
        }

        std::wstring command = L"\"" + tool + L"\" \"" + root + L"\\" + first + L"\"";
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION child{};
        DWORD code = 99;
        if (CreateProcessW(tool.c_str(), command.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &child)) {
            if (WaitForSingleObject(child.hProcess, 120'000) != WAIT_OBJECT_0) TerminateProcess(child.hProcess, 98);
            GetExitCodeProcess(child.hProcess, &code);
            CloseHandle(child.hThread);
            CloseHandle(child.hProcess);
        }
        std::printf("segnaposto=%zu solo-online-prima=%d richieste=%ld esito=%lu\n", names.size(), online ? 1 : 0,
                    fetches, code);
        result = online && code == 0 && fetches >= static_cast<LONG>(names.size()) ? 0 : 1;
        CfDisconnectSyncRoot(connection);
    }
    CfUnregisterSyncRoot(root.c_str());
    return result;
}
