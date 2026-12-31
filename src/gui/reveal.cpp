// Solo interfacce documentate della Shell: IShellWindows per trovare le finestre aperte,
// IShellView::SelectItem per selezionare. Non si usa SHOpenFolderAndSelectItems, che puo' aprirne una nuova.
#include "reveal.h"

#include <ole2.h>  // prima di exdisp.h: con WIN32_LEAN_AND_MEAN non arriva da windows.h
#include <ocidl.h>
#include <exdisp.h>
#include <shlguid.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <memory>
#include <system_error>
#include <thread>

using Microsoft::WRL::ComPtr;

namespace dz {
namespace {

constexpr DWORD kRetryMs = 50;
constexpr DWORD kViewWaitMs = 3000;  // la vista riceve il nuovo elemento con un poco di ritardo

struct View {
    ComPtr<IShellView> shell;
    ComPtr<IFolderView> folder;
    int rank = 0;  // piu' basso, meglio
};

bool Same(const wchar_t* a, const wchar_t* b) { return CompareStringOrdinal(a, -1, b, -1, TRUE) == CSTR_EQUAL; }

// La vista attiva della finestra, se mostra proprio la cartella voluta.
bool Shows(IDispatch* window, const std::wstring& parent, View& view, HWND& tab) {
    ComPtr<IServiceProvider> services;
    ComPtr<IShellBrowser> browser;
    ComPtr<IPersistFolder2> persist;
    if (FAILED(window->QueryInterface(IID_PPV_ARGS(&services))) ||
        FAILED(services->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser))) ||
        FAILED(browser->QueryActiveShellView(&view.shell)) || FAILED(view.shell.As(&view.folder)) ||
        FAILED(view.folder->GetFolder(IID_PPV_ARGS(&persist))))
        return false;
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (FAILED(persist->GetCurFolder(&pidl)) || !pidl) return false;
    PWSTR path = nullptr;
    const bool same = SUCCEEDED(SHGetNameFromIDList(pidl, SIGDN_FILESYSPATH, &path)) && Same(path, parent.c_str());
    CoTaskMemFree(path);  // raccolte e cartelle virtuali non hanno un percorso: non corrispondono
    CoTaskMemFree(pidl);
    if (FAILED(browser->GetWindow(&tab))) tab = nullptr;
    return same;
}

// La finestra in primo piano viene prima, poi il Desktop se e' lui in primo piano, poi le altre dall'alto.
int Rank(HWND top, HWND tab) {
    int rank = 0;
    if (top != GetForegroundWindow()) {
        rank = 2;
        for (HWND above = GetWindow(top, GW_HWNDPREV); above && rank < 100000; above = GetWindow(above, GW_HWNDPREV))
            ++rank;
    }
    // Schede (Windows 11): quella visibile e' la prima figlia della finestra.
    const HWND active = FindWindowExW(top, nullptr, L"ShellTabWindowClass", nullptr);
    return rank * 2 + (active && tab && active != tab ? 1 : 0);
}

bool DesktopInFront() {
    wchar_t name[32]{};
    GetClassNameW(GetForegroundWindow(), name, 32);
    return Same(name, L"Progman") || Same(name, L"WorkerW");
}

View Find(const std::wstring& parent) {
    View best;
    ComPtr<IShellWindows> windows;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&windows))))
        return best;  // Esplora file non disponibile
    long count = 0;
    windows->get_Count(&count);
    for (long i = 0; i < count; ++i) {
        VARIANT index{};
        index.vt = VT_I4;
        index.lVal = i;
        ComPtr<IDispatch> window;
        View view;
        HWND tab = nullptr;
        if (windows->Item(index, &window) != S_OK || !window || !Shows(window.Get(), parent, view, tab)) continue;
        ComPtr<IWebBrowserApp> app;
        SHANDLE_PTR handle = 0;
        if (FAILED(window.As(&app)) || FAILED(app->get_HWND(&handle))) continue;
        view.rank = Rank(reinterpret_cast<HWND>(handle), tab);
        if (!best.shell || view.rank < best.rank) best = view;
    }
    // Il Desktop non e' tra le finestre numerate: si chiede a parte.
    if (!best.shell || (DesktopInFront() && best.rank > 1)) {
        VARIANT desktop{}, empty{};
        desktop.vt = VT_I4;
        desktop.lVal = CSIDL_DESKTOP;
        long handle = 0;
        ComPtr<IDispatch> window;
        View view;
        HWND tab = nullptr;
        if (windows->FindWindowSW(&desktop, &empty, SWC_DESKTOP, &handle, SWFO_NEEDDISPATCH, &window) == S_OK &&
            window && Shows(window.Get(), parent, view, tab))
            best = view;
    }
    return best;
}

bool Selected(IFolderView* view, const std::wstring& name) {
    ComPtr<IShellItemArray> items;
    ComPtr<IShellItem> item;
    DWORD count = 0;
    if (FAILED(view->Items(SVGIO_SELECTION, IID_PPV_ARGS(&items))) || FAILED(items->GetCount(&count)) ||
        count != 1 || FAILED(items->GetItemAt(0, &item)))
        return false;
    PWSTR actual = nullptr;
    const bool same =
        SUCCEEDED(item->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &actual)) && Same(actual, name.c_str());
    CoTaskMemFree(actual);
    return same;
}

bool Select(const std::wstring& path) {
    const auto slash = path.find_last_of(L'\\');
    if (slash == std::wstring::npos) return false;
    std::wstring parent = path.substr(0, slash), name = path.substr(slash + 1);
    if (parent.size() == 2) parent += L'\\';  // radice di un'unita'
    const View view = Find(parent);
    if (!view.shell) return false;
    ComPtr<IShellFolder> folder;
    PIDLIST_RELATIVE child = nullptr;
    if (FAILED(view.folder->GetFolder(IID_PPV_ARGS(&folder))) ||
        FAILED(folder->ParseDisplayName(nullptr, nullptr, name.data(), nullptr, &child, nullptr)))
        return false;
    // Si segnala il nuovo elemento alle viste senza aspettare che se ne accorgano da sole.
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES)
        SHChangeNotify(attributes & FILE_ATTRIBUTE_DIRECTORY ? SHCNE_MKDIR : SHCNE_CREATE,
                       SHCNF_PATHW | SHCNF_FLUSHNOWAIT, path.c_str(), nullptr);
    bool selected = false;
    const ULONGLONG started = GetTickCount64();
    do {
        // Solo selezione: la finestra non viene attivata ne' portata in primo piano.
        view.shell->SelectItem(reinterpret_cast<PCUITEMID_CHILD>(child),
                               SVSI_SELECT | SVSI_DESELECTOTHERS | SVSI_ENSUREVISIBLE | SVSI_FOCUSED);
        selected = Selected(view.folder.Get(), name);
        if (!selected) Sleep(kRetryMs);
    } while (!selected && GetTickCount64() - started < kViewWaitMs);
    CoTaskMemFree(child);
    return selected;
}

struct Request {
    std::wstring path;
    HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bool selected = false;
    ~Request() { if (done) CloseHandle(done); }
};

}  // namespace

bool Reveal(const std::wstring& path, DWORD timeoutMs) {
    const auto request = std::make_shared<Request>();
    request->path = path;
    if (!request->done) return false;
    // In un thread a parte: se Esplora file e' bloccato non si resta ad aspettarlo, e il processo
    // puo' terminare. La richiesta vive finche' serve a uno dei due.
    try {
        std::thread([request] {
            if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {
                try {
                    request->selected = Select(request->path);
                } catch (...) {  // e' solo una comodita': l'estrazione e' gia' riuscita
                }
                CoUninitialize();
            }
            SetEvent(request->done);
        }).detach();
    } catch (const std::system_error&) {
        return false;
    }
    return WaitForSingleObject(request->done, timeoutMs) == WAIT_OBJECT_0 && request->selected;
}

}  // namespace dz
