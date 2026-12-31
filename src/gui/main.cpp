// DeZippa.exe: nessuna finestra principale. Ogni argomento e' un archivio da estrarre accanto a se
// stesso. Si mostra qualcosa solo se l'estrazione dura, se serve la password o se fallisce.
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <optional>
#include <string>
#include <system_error>
#include <thread>

#include "associations.h"
#include "engine.h"
#include "journal.h"
#include "paths.h"
#include "resource.h"
#include "reveal.h"

namespace {

constexpr DWORD kShowAfterMs = 500;
constexpr wchar_t kWindowMark[] = L"DeZippaProgress";

std::wstring Text(int id) {
    const wchar_t* data = nullptr;
    const int length = LoadStringW(GetModuleHandleW(nullptr), id, reinterpret_cast<LPWSTR>(&data), 0);
    return length > 0 ? std::wstring(data, length) : std::wstring();
}

// Sostituisce %1: il nome dell'archivio non passa da funzioni di formattazione.
std::wstring Text(int id, const std::wstring& argument) {
    std::wstring text = Text(id);
    const auto at = text.find(L"%1");
    if (at != std::wstring::npos) text.replace(at, 2, argument);
    return text;
}

// Evento Win32 che si chiude da se'.
struct Event {
    HANDLE handle;
    explicit Event(bool manual) : handle(CreateEventW(nullptr, manual, FALSE, nullptr)) {}
    Event(const Event&) = delete;
    Event& operator=(const Event&) = delete;
    ~Event() { if (handle) CloseHandle(handle); }
    void Set() const { SetEvent(handle); }
};

// Stato di una estrazione. Chi puo' toccare che cosa:
//  - path, name, cancel, ask, answered, done: scritti prima di avviare il thread, poi immutati;
//  - progress: atomico, scritto da chi estrae e letto dall'interfaccia;
//  - password: la scrive l'interfaccia prima di segnalare answered; la legge chi estrae dopo l'attesa;
//  - retry: lo scrive chi estrae prima di segnalare ask; l'interfaccia lo legge dopo l'attesa;
//  - status, output, skippedLinks, markMissing: di chi estrae; l'interfaccia li legge solo dopo join();
//  - il resto: solo interfaccia.
struct Job {
    std::wstring path, name;  // name e' la forma da mostrare, non quella sul disco
    Event cancel{true}, ask{false}, answered{false}, done{true};
    dz::Progress progress;
    std::optional<std::wstring> password;
    bool retry = false;
    dz::Status status = dz::Status::Ok;
    std::uint64_t skippedLinks = 0;
    bool markMissing = false;
    std::wstring output;  // cio' che e' stato creato, solo se riuscita

    ~Job() { if (password) dz::Wipe(*password); }  // anche se nessuno l'ha letta

    HWND window = nullptr;
    HICON icon = nullptr;
    bool determinate = false, waiting = false;

    bool Cancelled() const { return WaitForSingleObject(cancel.handle, 0) == WAIT_OBJECT_0; }
};

class Prompt final : public dz::PasswordProvider {
public:
    explicit Prompt(Job& job) : job_(job) {}
    bool asked = false;
    std::optional<std::wstring> Password() override {
        asked = true;
        job_.ask.Set();
        const HANDLE events[2] = {job_.answered.handle, job_.cancel.handle};
        if (WaitForMultipleObjects(2, events, FALSE, INFINITE) != WAIT_OBJECT_0 || !job_.password)
            return std::nullopt;
        std::optional<std::wstring> value;
        value.emplace(*job_.password);  // copia e azzeramento: un move lascerebbe i caratteri brevi
        dz::Wipe(*job_.password);
        job_.password.reset();
        return value;
    }

private:
    Job& job_;
};

void Extract(Job& job, const std::wstring& journal) {
    dz::Isolation isolation;
    isolation.workerPath = dz::DefaultWorkerPath();
    isolation.cancel = job.cancel.handle;
    const dz::Limits limits = dz::DefaultLimits();
    for (;;) {
        Prompt prompt(job);
        job.progress.done = 0;
        job.progress.total = 0;
        const dz::Outcome outcome = dz::Extract(job.path, &prompt, limits, journal, isolation, &job.progress);
        job.status = outcome.status;
        job.output = outcome.output;
        job.skippedLinks = outcome.skippedLinks;
        job.markMissing = std::find(outcome.warnings.begin(), outcome.warnings.end(), L"motw-non-supportato") !=
                          outcome.warnings.end();
        // Password errata: il tentativo e' gia' annullato per intero, si richiede di nuovo.
        if (job.status != dz::Status::WrongPasswordOrCorrupt || !prompt.asked || job.Cancelled()) return;
        job.retry = true;
    }
}

void Run(Job& job) {
    const std::wstring journal = dz::DefaultJournalDir();
    try {
        Extract(job, journal);
    } catch (...) {
        job.status = dz::Status::LimitExceeded;  // memoria o risorse esaurite
    }
}

void SetIcon(HWND window, Job& job) {
    const int size = MulDiv(32, GetDpiForWindow(window), 96);
    HICON icon = nullptr;
    if (FAILED(LoadIconWithScaleDown(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), size, size, &icon))) return;
    SendDlgItemMessageW(window, IDC_APP_ICON, STM_SETICON, reinterpret_cast<WPARAM>(icon), 0);
    if (job.icon) DestroyIcon(job.icon);
    job.icon = icon;
}

void Refresh(HWND window, Job& job) {
    const HWND bar = GetDlgItem(window, IDC_BAR);
    const std::uint64_t total = job.progress.total, done = job.progress.done;
    const bool determinate = total > 0 && done <= total;
    if (determinate != job.determinate) {
        job.determinate = determinate;
        const LONG_PTR style = GetWindowLongPtrW(bar, GWL_STYLE);
        if (determinate) {
            SendMessageW(bar, PBM_SETMARQUEE, FALSE, 0);
            SetWindowLongPtrW(bar, GWL_STYLE, style & ~static_cast<LONG_PTR>(PBS_MARQUEE));
            SendMessageW(bar, PBM_SETRANGE32, 0, 1000);
        } else {
            SetWindowLongPtrW(bar, GWL_STYLE, style | PBS_MARQUEE);
            SendMessageW(bar, PBM_SETMARQUEE, TRUE, 0);
        }
    }
    if (determinate) SendMessageW(bar, PBM_SETPOS, static_cast<WPARAM>(done * 1000.0 / total), 0);
    const std::wstring operation =
        Text(job.Cancelled() ? IDS_CANCELLING : job.waiting ? IDS_WAITING : IDS_EXTRACTING);
    wchar_t current[128]{};
    GetDlgItemTextW(window, IDC_OPERATION, current, 128);
    if (operation != current) SetDlgItemTextW(window, IDC_OPERATION, operation.c_str());
}

INT_PTR CALLBACK ProgressProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    Job* job = reinterpret_cast<Job*>(GetWindowLongPtrW(window, DWLP_USER));
    switch (message) {
        case WM_INITDIALOG:
            job = reinterpret_cast<Job*>(lparam);
            SetWindowLongPtrW(window, DWLP_USER, lparam);
            SetIcon(window, *job);
            SendMessageW(window, WM_SETICON, ICON_SMALL,
                         reinterpret_cast<LPARAM>(LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1))));
            SetDlgItemTextW(window, IDC_NAME, job->name.c_str());
            SendDlgItemMessageW(window, IDC_BAR, PBM_SETMARQUEE, TRUE, 0);
            Refresh(window, *job);
            SetTimer(window, 1, 100, nullptr);
            return FALSE;  // nessun cambio di fuoco
        case WM_TIMER:
            Refresh(window, *job);
            return TRUE;
        case WM_DPICHANGED:
            SetIcon(window, *job);
            return FALSE;  // il ridimensionamento lo fa il gestore dei dialoghi
        case WM_COMMAND:
            if (LOWORD(wparam) != IDCANCEL) return FALSE;
            job->cancel.Set();
            EnableWindow(GetDlgItem(window, IDCANCEL), FALSE);
            Refresh(window, *job);
            return TRUE;
        default:
            return FALSE;
    }
}

// Estrazioni contemporanee: ogni finestra si sposta un poco dalle precedenti.
int OtherWindows() {
    int count = 0;
    EnumWindows(
        [](HWND window, LPARAM total) -> BOOL {
            if (GetPropW(window, kWindowMark)) ++*reinterpret_cast<int*>(total);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&count));
    return count;
}

void ShowProgress(Job& job) {
    job.window = CreateDialogParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_PROGRESS), nullptr, ProgressProc,
                                    reinterpret_cast<LPARAM>(&job));
    if (!job.window) return;
    POINT cursor{};
    GetCursorPos(&cursor);
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST), &monitor);
    const RECT& work = monitor.rcWork;
    // Prima sul monitor giusto, poi si misura: la scala puo' cambiare.
    SetWindowPos(job.window, nullptr, work.left, work.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    RECT size{};
    GetWindowRect(job.window, &size);
    const int step = (OtherWindows() % 8) * MulDiv(28, GetDpiForWindow(job.window), 96);
    const int x = work.left + (work.right - work.left - (size.right - size.left)) / 2 + step;
    const int y = work.top + (work.bottom - work.top - (size.bottom - size.top)) / 3 + step;
    SetPropW(job.window, kWindowMark, reinterpret_cast<HANDLE>(1));
    // In primo piano rispetto alle altre finestre, senza prendere il fuoco.
    SetWindowPos(job.window, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    SetWindowPos(job.window, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

INT_PTR CALLBACK PasswordProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    Job* job = reinterpret_cast<Job*>(GetWindowLongPtrW(window, DWLP_USER));
    switch (message) {
        case WM_INITDIALOG:
            job = reinterpret_cast<Job*>(lparam);
            SetWindowLongPtrW(window, DWLP_USER, lparam);
            SendMessageW(window, WM_SETICON, ICON_SMALL,
                         reinterpret_cast<LPARAM>(LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1))));
            SetDlgItemTextW(window, IDC_PROMPT, Text(IDS_PROMPT, job->name).c_str());
            if (job->retry) SetDlgItemTextW(window, IDC_RETRY, Text(IDS_RETRY).c_str());
            SendDlgItemMessageW(window, IDC_EDIT, EM_SETLIMITTEXT, 1024, 0);
            return TRUE;
        case WM_COMMAND: {
            const int id = LOWORD(wparam);
            if (id != IDOK && id != IDCANCEL) return FALSE;
            if (id == IDOK) {
                const int length = GetWindowTextLengthW(GetDlgItem(window, IDC_EDIT));
                std::wstring value(length + 1, L'\0');
                value.resize(GetDlgItemTextW(window, IDC_EDIT, value.data(), length + 1));
                job->password.emplace(value);
                dz::Wipe(value);
            }
            SetDlgItemTextW(window, IDC_EDIT, L"");
            EndDialog(window, id);
            return TRUE;
        }
        default:
            return FALSE;
    }
}

void AskPassword(Job& job) {
    if (!job.Cancelled()) {
        job.waiting = true;
        const INT_PTR answer = DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_PASSWORD), job.window,
                                               PasswordProc, reinterpret_cast<LPARAM>(&job));
        job.waiting = false;
        // Rinunciare e' annullare. Se la finestra non si e' potuta creare, resta "serve una password".
        if (answer == IDCANCEL) job.cancel.Set();
    }
    job.answered.Set();
}

void Notice(const std::wstring& text, UINT icon) {
    MessageBoxW(nullptr, text.c_str(), L"DeZippa", MB_OK | icon | MB_SETFOREGROUND);
}

// Finestra di avanzamento e richieste, finche' il thread non ha finito. false: non si puo' attendere.
bool Pump(Job& job) {
    const ULONGLONG started = GetTickCount64();
    bool shown = false;
    const HANDLE events[2] = {job.done.handle, job.ask.handle};
    for (;;) {
        DWORD wait = INFINITE;
        if (!shown) {
            const ULONGLONG elapsed = GetTickCount64() - started;
            wait = elapsed >= kShowAfterMs ? 0 : static_cast<DWORD>(kShowAfterMs - elapsed);
        }
        const DWORD result = MsgWaitForMultipleObjects(2, events, FALSE, wait, QS_ALLINPUT);
        if (result == WAIT_OBJECT_0) return true;
        if (result == WAIT_FAILED) return false;
        if (result == WAIT_OBJECT_0 + 1) {
            AskPassword(job);
            continue;
        }
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (job.window && IsDialogMessageW(job.window, &message)) continue;
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (!shown && GetTickCount64() - started >= kShowAfterMs) {
            shown = true;
            ShowProgress(job);
        }
    }
}

dz::Status ExtractOne(const std::wstring& argument) {
    Job job;
    wchar_t full[32768];
    const DWORD length = GetFullPathNameW(argument.c_str(), 32768, full, nullptr);
    job.path = length && length < 32768 ? std::wstring(full, length) : argument;
    job.name = dz::paths::Display(job.path.substr(job.path.find_last_of(L'\\') + 1));
    std::thread thread;
    if (job.cancel.handle && job.ask.handle && job.answered.handle && job.done.handle) {
        try {
            thread = std::thread([&job] {
                Run(job);
                job.done.Set();
            });
        } catch (const std::system_error&) {
        }
    }
    if (!thread.joinable()) {
        Notice(Text(IDS_FAILED, job.name) + L"\n\n" + Text(IDS_ERROR + static_cast<int>(dz::Status::LimitExceeded)),
               MB_ICONWARNING);
        return dz::Status::LimitExceeded;
    }
    if (!Pump(job)) job.cancel.Set();
    thread.join();
    if (job.window) {
        RemovePropW(job.window, kWindowMark);
        DestroyWindow(job.window);
        job.window = nullptr;
    }
    if (job.icon) DestroyIcon(job.icon);

    const bool cancelled = job.status == dz::Status::Cancelled || (job.status != dz::Status::Ok && job.Cancelled());
    if (cancelled) return dz::Status::Cancelled;  // voluto: nessun messaggio
    // Estrazione conclusa e nessuna nostra finestra aperta: prima di un eventuale avviso.
    if (job.status == dz::Status::Ok) dz::Reveal(job.output);
    if (job.status != dz::Status::Ok) {
        Notice(Text(IDS_FAILED, job.name) + L"\n\n" + Text(IDS_ERROR + static_cast<int>(job.status)), MB_ICONWARNING);
    } else if (job.skippedLinks || job.markMissing) {
        // Riuscita, ma il risultato non e' quello che ci si aspetta: va detto.
        std::wstring text;
        if (job.skippedLinks) {
            text = Text(IDS_LINKS);
            const auto at = text.find(L"%2");
            if (at != std::wstring::npos) text.replace(at, 2, std::to_wstring(job.skippedLinks));
            const auto name = text.find(L"%1");
            if (name != std::wstring::npos) text.replace(name, 2, job.name);
        }
        if (job.markMissing) text += (text.empty() ? L"" : L"\n\n") + Text(IDS_NO_MARK, job.name);
        Notice(text, MB_ICONINFORMATION);
    }
    // Dopo l'estrazione e senza finestre: una cartella di rete irraggiungibile non deve far attendere.
    dz::Recover(dz::DefaultJournalDir());
    return job.status;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&controls);

    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 64;
    int result = argc < 2 ? 64 : 0;  // senza archivi non c'e' nulla da mostrare
    // Explorer passa percorsi completi: un archivio non puo' essere confuso con questi comandi.
    if (argc == 2 && std::wstring_view(argv[1]) == L"--register") {
        wchar_t exe[32768];
        const DWORD n = GetModuleFileNameW(nullptr, exe, 32768);
        // 0 riuscita, 1 fallita: in quel caso il registro e' rimasto com'era.
        result = n && n < 32768 ? static_cast<int>(dz::assoc::Register(std::wstring(exe, n))) : 1;
        argc = 0;
    } else if (argc == 2 && std::wstring_view(argv[1]) == L"--unregister") {
        result = static_cast<int>(dz::assoc::Unregister());
        argc = 0;
    }
    for (int i = 1; i < argc; ++i) {
        const dz::Status status = ExtractOne(argv[i]);
        if (status != dz::Status::Ok) result = static_cast<int>(status);
    }
    LocalFree(argv);
    return result;
}
