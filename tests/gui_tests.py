"""Ciclo 2: DeZippa.exe come lo vede l'utente. Le finestre si cercano per processo e si guidano con
messaggi Win32: durante la prova compaiono davvero sullo schermo."""
import ctypes
import os
import tarfile
import io
import shutil
import subprocess
import time
import winreg
import zipfile
from ctypes import wintypes

user32 = ctypes.WinDLL("user32", use_last_error=True)
user32.SendMessageW.argtypes = [wintypes.HWND, wintypes.UINT, ctypes.c_size_t, ctypes.c_void_p]
user32.SendMessageW.restype = ctypes.c_ssize_t
user32.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
user32.GetDlgItem.argtypes = [wintypes.HWND, ctypes.c_int]
user32.GetDlgItem.restype = wintypes.HWND
user32.GetForegroundWindow.restype = wintypes.HWND
ENUM = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)

WM_SETTEXT, WM_GETTEXT, WM_CLOSE, WM_COMMAND, PBM_GETPOS = 0x0C, 0x0D, 0x10, 0x111, 0x408
IDOK, IDCANCEL = 1, 2
NAME, OPERATION, BAR, PROMPT, RETRY, EDIT, MESSAGE = 301, 302, 303, 304, 305, 306, 0xFFFF
PASSWORD = "Segreta-è-123"


def windows(pid):
    found = []

    def visit(hwnd, _):
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        name = ctypes.create_unicode_buffer(16)
        user32.GetClassNameW(hwnd, name, 16)
        if owner.value == pid and name.value == "#32770" and user32.IsWindowVisible(hwnd):
            found.append(hwnd)
        return True

    user32.EnumWindows(ENUM(visit), 0)
    return found


def kind(hwnd):
    for label, control in (("progress", BAR), ("password", EDIT), ("message", MESSAGE)):
        if user32.GetDlgItem(hwnd, control):
            return label
    return "other"


def text(hwnd, control):
    buffer = ctypes.create_unicode_buffer(2048)
    user32.SendMessageW(user32.GetDlgItem(hwnd, control), WM_GETTEXT, 2048, buffer)
    return buffer.value


class App:
    def __init__(self, t, *archives, exe=None):
        (t.WORK / "appdata").mkdir(exist_ok=True)  # il registro dei residui di prova va qui
        env = dict(os.environ, LOCALAPPDATA=str(t.WORK / "appdata"))
        self.started = time.monotonic()
        self.process = subprocess.Popen([str(exe or t.BIN / "DeZippa.exe"), *map(str, archives)], env=env)
        self.seen = []  # tipi di finestra comparsi

    def wait(self, wanted, timeout=60):
        """La prima finestra del tipo voluto, o None se il processo finisce prima."""
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            for hwnd in windows(self.process.pid):
                label = kind(hwnd)
                if label == "other" and not user32.IsWindowVisible(hwnd):
                    continue  # finestra distrutta tra l'elenco e la lettura dei controlli
                if label not in self.seen:
                    self.seen.append(label)
                if label == wanted:
                    return hwnd
            if self.process.poll() is not None:
                return None
            time.sleep(0.01)
        return None

    def finish(self, timeout=60):
        self.wait("nessuna", timeout)
        if self.process.poll() is None:
            self.process.kill()
            return "bloccato"
        return self.process.returncode


def gone(hwnd, timeout=10):
    end = time.monotonic() + timeout
    while user32.IsWindow(hwnd) and time.monotonic() < end:
        time.sleep(0.01)
    return not user32.IsWindow(hwnd)


def others(folder, *keep):
    return sorted(p.name for p in folder.iterdir() if p.name not in keep)


def prepare(t, label, source):
    folder = t.case("gui-" + label)
    shutil.copy(source, folder / source.name)
    return folder, folder / source.name


def expect_error(t, label, archive, code, fragment, exe=None):
    app = App(t, archive, exe=exe)
    box = app.wait("message")
    shown = text(box, MESSAGE) if box else ""
    if box:
        user32.PostMessageW(box, WM_CLOSE, 0, 0)
    result = app.finish()
    residue = others(archive.parent, archive.name)
    t.check("gui-errore-" + label,
            fragment in shown and archive.name in shown and result == code and not residue,
            f"uscita={result} residui={residue} messaggio={shown!r}")


def make_zip(path, name, data):
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr(name, data)
    return path


def make_big(path, megabytes):
    """Sotto la soglia del rapporto (1 GiB) ma lungo da scrivere."""
    block = bytes(1 << 20)
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z, z.open("grande.bin", "w", force_zip64=True) as out:
        for _ in range(megabytes):
            out.write(block)
    return path


EXTENSIONS = (".zip", ".7z", ".rar", ".tar", ".gz", ".tgz", ".bz2", ".tbz2", ".xz", ".txz", ".zst", ".tzst", ".001")
CLASSES = "Software\\Classes\\"


def dump(path):
    """La chiave e tutto cio' che contiene, o None se non esiste."""
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, path) as key:
            subkeys, values, _ = winreg.QueryInfoKey(key)
            return (sorted(winreg.EnumValue(key, i)[:2] for i in range(values)),
                    {name: dump(path + "\\" + name) for name in [winreg.EnumKey(key, i) for i in range(subkeys)]})
    except FileNotFoundError:
        return None


def value(path, name=""):
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, path) as key:
            return winreg.QueryValueEx(key, name)[0]
    except FileNotFoundError:
        return None


def snapshot():
    keys = [CLASSES + e for e in EXTENSIONS] + [CLASSES + "anSofts.DeZippa" + e for e in EXTENSIONS]
    keys += [CLASSES + "Applications\\DeZippa.exe", "Software\\anSofts",
             "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts"]
    state = {k: dump(k) for k in keys[:-1]}
    state["scelte"] = {e: [dump(keys[-1] + "\\" + e + "\\" + c) for c in ("UserChoice", "UserChoiceLatest")]
                       for e in EXTENSIONS}
    state["registrata"] = value("Software\\RegisteredApplications", "DeZippa")
    return state


class Execute(ctypes.Structure):
    _fields_ = [("cbSize", wintypes.DWORD), ("fMask", wintypes.ULONG), ("hwnd", wintypes.HWND),
                ("lpVerb", wintypes.LPCWSTR), ("lpFile", wintypes.LPCWSTR), ("lpParameters", wintypes.LPCWSTR),
                ("lpDirectory", wintypes.LPCWSTR), ("nShow", ctypes.c_int), ("hInstApp", wintypes.HINSTANCE),
                ("lpIDList", ctypes.c_void_p), ("lpClass", wintypes.LPCWSTR), ("hkeyClass", wintypes.HKEY),
                ("dwHotKey", wintypes.DWORD), ("hIcon", wintypes.HANDLE), ("hProcess", wintypes.HANDLE)]


def shell_open(path, prog_id):
    """Cio' che fa la shell al doppio clic quando il ProgID scelto e' il nostro."""
    info = Execute(cbSize=ctypes.sizeof(Execute), fMask=0x1 | 0x40 | 0x400, lpVerb="open", lpFile=str(path),
                   lpClass=prog_id, nShow=1)  # CLASSNAME, NOCLOSEPROCESS, NO_UI
    if not ctypes.windll.shell32.ShellExecuteExW(ctypes.byref(info)) or not info.hProcess:
        return f"errore {ctypes.GetLastError()}"
    kernel32 = ctypes.WinDLL("kernel32")
    kernel32.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
    kernel32.GetExitCodeProcess.argtypes = [wintypes.HANDLE, ctypes.c_void_p]
    kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
    code = wintypes.DWORD()
    kernel32.WaitForSingleObject(info.hProcess, 30000)
    kernel32.GetExitCodeProcess(info.hProcess, ctypes.byref(code))
    kernel32.CloseHandle(info.hProcess)
    return code.value


def associations(t, small):
    if value("Software\\RegisteredApplications", "DeZippa") is not None:
        t.check("gui-associazioni", False, "DeZippa risulta gia' registrata: prova saltata per non rimuoverla")
        return
    before = snapshot()
    exe = t.BIN / "DeZippa.exe"
    code = App(t, "--register").finish()
    command = f'"{exe}" "%1"'
    wrong = [e for e in EXTENSIONS
             if value(CLASSES + f"anSofts.DeZippa{e}\\shell\\open\\command") != command
             or value(CLASSES + e + "\\OpenWithProgids", "anSofts.DeZippa" + e) is None]
    during = snapshot()
    defaults = [e for e in EXTENSIONS if value(CLASSES + e) != ((before[CLASSES + e] and
                dict(before[CLASSES + e][0]).get("")) or None)]
    t.check("gui-associazioni-registrate", code == 0 and not wrong and during["registrata"] is not None,
            f"uscita={code} mancanti={wrong}")
    t.check("gui-associazioni-scelta-intatta", not defaults and during["scelte"] == before["scelte"],
            f"predefiniti cambiati={defaults}")
    try:
        deep = t.case("gui-shell con spazi è 日本")
        shutil.copy(small, deep / "un archivio.zip")
        result = shell_open(deep / "un archivio.zip", "anSofts.DeZippa.zip")
        t.check("gui-apertura-dalla-shell", result == 0 and (deep / "ciao.txt").exists(), f"esito={result}")

        long = t.case("gui-nome-oltre-260")
        for i in range(6):
            long = long / (f"cartella-molto-lunga-{i}-" + "x" * 40)
        os.makedirs("\\\\?\\" + str(long))
        shutil.copy(small, "\\\\?\\" + str(long / "a.zip"))
        result = App(t, long / "a.zip").finish()
        t.check("gui-percorso-lungo", result == 0 and os.path.exists("\\\\?\\" + str(long / "ciao.txt")),
                f"uscita={result} lunghezza={len(str(long))}")
        os.remove("\\\\?\\" + str(long / "ciao.txt"))
        result = shell_open(long / "a.zip", "anSofts.DeZippa.zip")
        print(f"OSSERVATO  apertura dalla shell di un percorso di {len(str(long))} caratteri: esito {result}")
    finally:
        code = App(t, "--unregister").finish()
    after = snapshot()
    changed = [k for k in before if before[k] != after[k]]
    t.check("gui-associazioni-rimosse", code == 0 and not changed, f"uscita={code} diversi={changed}")


def app_copy(t, label, leave_out=()):
    folder = t.fixture(label)
    for name in ("DeZippa.exe", "DeZippaWorker.exe", "7z.dll"):
        if name not in leave_out:
            shutil.copy(t.BIN / name, folder / name)
    for runtime in t.BIN.glob("clang_rt.*.dll"):
        shutil.copy(runtime, folder / runtime.name)
    return folder


def resource_errors(t, small):
    """Componenti mancanti e risorse negate: un messaggio comprensibile, mai un blocco o file parziali."""
    for label, leave_out, code, fragment in (("senza-worker", ("DeZippaWorker.exe",), 13, "secure extraction"),
                                             ("senza-7z", ("7z.dll",), 15, "load 7z.dll")):
        app = app_copy(t, "gui-app-" + label, leave_out)
        folder, archive = prepare(t, label, small)
        expect_error(t, label, archive, code, fragment, exe=app / "DeZippa.exe")

    # Il sistema rifiuta di creare il processo del worker: un Job che ammette un solo processo.
    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel32.CreateJobObjectW.restype = wintypes.HANDLE

    class Basic(ctypes.Structure):
        _fields_ = [("a", ctypes.c_int64), ("b", ctypes.c_int64), ("LimitFlags", wintypes.DWORD),
                    ("c", ctypes.c_size_t), ("d", ctypes.c_size_t), ("ActiveProcessLimit", wintypes.DWORD),
                    ("e", ctypes.c_size_t), ("f", wintypes.DWORD), ("g", wintypes.DWORD)]

    limits = Basic(LimitFlags=0x8, ActiveProcessLimit=1)  # JOB_OBJECT_LIMIT_ACTIVE_PROCESS
    job = wintypes.HANDLE(kernel32.CreateJobObjectW(None, None))
    kernel32.SetInformationJobObject(job, 2, ctypes.byref(limits), ctypes.sizeof(limits))
    folder, archive = prepare(t, "processo-negato", small)
    process = subprocess.Popen([str(t.BIN / "DeZippa.exe"), str(archive)], creationflags=0x4,  # sospeso
                               env=dict(os.environ, LOCALAPPDATA=str(t.WORK / "appdata")))
    assigned = kernel32.AssignProcessToJobObject(job, wintypes.HANDLE(int(process._handle)))
    ctypes.WinDLL("ntdll").NtResumeProcess(wintypes.HANDLE(int(process._handle)))
    box, end = None, time.monotonic() + 30
    while not box and process.poll() is None and time.monotonic() < end:
        box = next((w for w in windows(process.pid) if kind(w) == "message"), None)
        time.sleep(0.02)
    shown = text(box, MESSAGE) if box else ""
    if box:
        user32.PostMessageW(box, WM_CLOSE, 0, 0)
    try:
        code = process.wait(30)
    except subprocess.TimeoutExpired:
        process.kill()
        code = "bloccato"
    kernel32.CloseHandle(job)
    t.check("gui-errore-processo-negato", bool(assigned) and code == 13 and "secure extraction" in shown
            and others(folder, archive.name) == [], f"uscita={code} {shown!r}")


class Variant(ctypes.Structure):
    _fields_ = [("vt", ctypes.c_ushort), ("r1", ctypes.c_ushort), ("r2", ctypes.c_ushort), ("r3", ctypes.c_ushort),
                ("value", ctypes.c_longlong), ("extra", ctypes.c_longlong)]


def accessibility(hwnd):
    """Cio' che vede una tecnologia assistiva (MSAA): (ruolo, nome, raggiungibile, protetto) per controllo."""
    oleacc = ctypes.windll.oleacc
    ctypes.windll.ole32.CoInitialize(None)
    iid = (ctypes.c_byte * 16).from_buffer_copy(
        bytes.fromhex("e03687613d3ccf11810c00aa00389b71"))  # IID_IAccessible
    oleaut = ctypes.windll.oleaut32
    seen = []

    def visit(child, _):
        if user32.GetParent(child) != hwnd or not user32.IsWindowVisible(child):
            return True
        pointer = ctypes.c_void_p()
        if oleacc.AccessibleObjectFromWindow(wintypes.HWND(child), 0xFFFFFFFC, iid, ctypes.byref(pointer)) < 0:
            return True
        table = ctypes.cast(ctypes.cast(pointer, ctypes.POINTER(ctypes.c_void_p))[0], ctypes.POINTER(ctypes.c_void_p))

        def method(index, output):
            call = ctypes.WINFUNCTYPE(ctypes.c_long, ctypes.c_void_p, Variant, ctypes.POINTER(output))(table[index])
            result = output()
            return result if call(pointer, Variant(vt=3), ctypes.byref(result)) == 0 else None

        name = method(10, ctypes.c_void_p)
        label = ctypes.wstring_at(name.value) if name and name.value else ""
        if name and name.value:
            oleaut.SysFreeString(name)
        role, state = method(13, Variant), method(14, Variant)
        flags = state.value & 0xFFFFFFFF if state else 0
        seen.append((role.value & 0xFFFF if role else 0, label, bool(flags & 0x100000), bool(flags & 0x20000000)))
        ctypes.WINFUNCTYPE(ctypes.c_ulong, ctypes.c_void_p)(table[2])(pointer)
        return True

    user32.EnumChildWindows(hwnd, ENUM(visit), 0)
    return seen


def layout_problems(hwnd):
    """Controlli fuori dalla finestra, sovrapposti, o con un testo che non ci sta: vale al DPI in uso."""
    gdi32 = ctypes.windll.gdi32
    user32.GetDC.restype = wintypes.HDC
    client = wintypes.RECT()
    user32.GetClientRect(hwnd, ctypes.byref(client))
    boxes, problems = [], []

    def visit(child, _):
        if user32.GetParent(child) != hwnd or not user32.IsWindowVisible(child):
            return True
        r = wintypes.RECT()
        user32.GetWindowRect(child, ctypes.byref(r))
        points = (wintypes.POINT * 2)((r.left, r.top), (r.right, r.bottom))
        user32.MapWindowPoints(None, hwnd, points, 2)
        box = (points[0].x, points[0].y, points[1].x, points[1].y)
        ident = user32.GetDlgCtrlID(child)
        if box[0] < 0 or box[1] < 0 or box[2] > client.right or box[3] > client.bottom:
            problems.append(f"{ident} fuori dalla finestra")
        boxes.append((ident, box))
        content = ctypes.create_unicode_buffer(1024)
        user32.SendMessageW(child, WM_GETTEXT, 1024, content)
        name = ctypes.create_unicode_buffer(32)
        user32.GetClassNameW(child, name, 32)
        style = user32.GetWindowLongW(child, -16)
        if content.value and name.value in ("Static", "Button") and not style & 0x4000:  # SS_ENDELLIPSIS
            dc = wintypes.HDC(user32.GetDC(child))
            font = user32.SendMessageW(child, 0x31, 0, 0)  # WM_GETFONT
            old = gdi32.SelectObject(dc, wintypes.HANDLE(font))
            needed = wintypes.RECT(0, 0, box[2] - box[0], 0)
            user32.DrawTextW(dc, content.value, -1, ctypes.byref(needed), 0x400 | 0x10 | 0x800)  # CALCRECT|WORDBREAK
            gdi32.SelectObject(dc, wintypes.HANDLE(old))
            user32.ReleaseDC(child, dc)
            if needed.bottom > box[3] - box[1] or needed.right > box[2] - box[0]:
                problems.append(f"{ident} testo tagliato: {content.value!r}")
        return True

    user32.EnumChildWindows(hwnd, ENUM(visit), 0)
    for i, (a, x) in enumerate(boxes):
        for b, y in boxes[i + 1:]:
            if x[0] < y[2] and y[0] < x[2] and x[1] < y[3] and y[1] < x[3]:
                problems.append(f"{a} sovrapposto a {b}")
    return problems


def dialogs(t, big):
    """Disposizione e nomi per le tecnologie assistive, al fattore di scala attuale dello schermo."""
    scale = round(user32.GetDpiForSystem() * 100 / 96)
    secret = t.fixture("gui-finestre")
    (secret / "nascosto.txt").write_text("contenuto")
    t.tool([t.SEVENZZ, "a", "-mhe=on", "-p" + PASSWORD, "s.7z", "nascosto.txt"], secret)
    folder, archive = prepare(t, "disposizione-password", secret / "s.7z")
    app = App(t, archive)
    dialog = app.wait("password")
    problems, seen = ["finestra non comparsa"], []
    if dialog:
        problems, seen = layout_problems(dialog), accessibility(dialog)
        # Ordine di tabulazione: campo, OK, Cancel, e di nuovo il campo.
        user32.GetNextDlgTabItem.argtypes = [wintypes.HWND, wintypes.HWND, wintypes.BOOL]
        user32.GetNextDlgTabItem.restype = wintypes.HWND
        order, control = [], user32.GetDlgItem(dialog, EDIT)
        for _ in range(4):
            order.append(user32.GetDlgCtrlID(control))
            control = user32.GetNextDlgTabItem(dialog, control, False)
        t.check("gui-tastiera-ordine-password", order == [EDIT, IDOK, IDCANCEL, EDIT], str(order))
        user32.PostMessageW(dialog, WM_COMMAND, IDCANCEL, 0)
    app.finish()
    t.check("gui-disposizione-password", not problems, f"scala {scale}% {problems}")
    button, edit, progress = 43, 42, 48
    edits = [row for row in seen if row[0] == edit]
    buttons = {row[1] for row in seen if row[0] == button and row[2]}
    t.check("gui-accessibilita-password", len(edits) == 1 and "password" in edits[0][1].lower()
            and edits[0][2] and edits[0][3] and {"OK", "Cancel"} <= buttons, str(seen))

    folder, archive = prepare(t, "disposizione-avanzamento", big)
    app = App(t, archive)
    window = app.wait("progress")
    problems, seen = ["finestra non comparsa"], []
    if window:
        problems, seen = layout_problems(window), accessibility(window)
        user32.PostMessageW(window, WM_COMMAND, IDCANCEL, 0)
    app.finish()
    t.check("gui-disposizione-avanzamento", not problems, f"scala {scale}% {problems}")
    names = [row[1] for row in seen]
    t.check("gui-accessibilita-avanzamento", archive.name in names and "Extracting…" in names
            and any(row[0] == 43 and row[1] == "Cancel" for row in seen)
            and any(row[0] == 48 for row in seen), str(seen))


def keyboard_and_interruption(t, small, big):
    VK_RETURN, VK_ESCAPE, WM_KEYDOWN = 0x0D, 0x1B, 0x100
    folder, archive = prepare(t, "tasto-esc", big)
    app = App(t, archive)
    window = app.wait("progress")
    modules, inside = "", False
    if window:
        modules = subprocess.run(["tasklist", "/M", "/FI", f"PID eq {app.process.pid}", "/FO", "CSV"],
                                 capture_output=True).stdout.decode("mbcs", "replace").lower()
        client, child = wintypes.RECT(), wintypes.RECT()
        user32.GetWindowRect.argtypes = [wintypes.HWND, ctypes.c_void_p]
        user32.GetWindowRect(window, ctypes.byref(client))
        inside = True
        for control in (NAME, OPERATION, BAR, IDCANCEL):
            user32.GetWindowRect(user32.GetDlgItem(window, control), ctypes.byref(child))
            inside &= (client.left <= child.left < child.right <= client.right
                       and client.top <= child.top < child.bottom <= client.bottom)
        print(f"OSSERVATO  finestra di avanzamento a {user32.GetDpiForWindow(window)} DPI")
        user32.PostMessageW(window, WM_KEYDOWN, VK_ESCAPE, 0)
    result = app.finish()
    t.check("gui-controlli-nella-finestra", inside, "")
    t.check("gui-senza-decoder-nel-frontend", "comctl32.dll" in modules and "7z.dll" not in modules,
            "7z.dll assente" if "7z.dll" not in modules else "7z.dll caricata")
    t.check("gui-tasto-esc", result == 1 and others(folder, archive.name) == [], f"uscita={result}")

    secret = t.WORK / "fixtures" / "gui-password" / "s.7z"
    folder, archive = prepare(t, "tasto-invio", secret)
    app = App(t, archive)
    dialog = app.wait("password")
    if dialog:
        edit = user32.GetDlgItem(dialog, EDIT)
        user32.SendMessageW(edit, WM_SETTEXT, 0, ctypes.create_unicode_buffer(PASSWORD))
        user32.PostMessageW(edit, WM_KEYDOWN, VK_RETURN, 0)
    result = app.finish()
    t.check("gui-tasto-invio", result == 0 and (folder / "nascosto.txt").exists(), f"uscita={result}")

    # Arresto forzato a meta': nessun risultato parziale col nome finale; il residuo sparisce dopo.
    folder, archive = prepare(t, "interrotto", big)
    app = App(t, archive)
    window = app.wait("progress")
    app.process.kill()
    app.process.wait()
    time.sleep(0.5)
    visible = [n for n in others(folder, archive.name) if not n.startswith(".dezippa-")]
    t.check("gui-interruzione-senza-parziali", bool(window) and not visible, str(visible))
    other, second = prepare(t, "dopo-interruzione", small)
    App(t, second).finish()
    t.check("gui-interruzione-recuperata", others(folder, archive.name) == [], str(others(folder, archive.name)))

    folder = t.case("gui-stesso-archivio")
    shutil.copy(small, folder / small.name)
    apps = [App(t, folder / small.name) for _ in range(4)]
    codes = [a.finish() for a in apps]
    made = others(folder, small.name)
    t.check("gui-stesso-archivio", codes == [0] * 4 and len(made) == 4 and not t.leftovers(folder),
            f"uscite={codes} {made}")


def run(t):
    base = t.fixture("gui")
    small = make_zip(base / "piccolo.zip", "ciao.txt", b"ciao")
    big = make_big(base / "grande.zip", 1000)

    # Ordinario: nessuna finestra, percorso Unicode, nome preso dall'archivio e non dalla directory corrente.
    folder, archive = prepare(t, "ordinario è 日本", small)
    app = App(t, archive)
    result = app.finish()
    elapsed = time.monotonic() - app.started
    ok = result == 0 and not app.seen and (folder / "ciao.txt").read_bytes() == b"ciao"
    t.check("gui-ordinario-silenzioso", ok and others(folder, archive.name) == ["ciao.txt"],
            f"uscita={result} finestre={app.seen} {elapsed:.2f}s")
    print(f"OSSERVATO  DeZippa.exe, archivio piccolo: {elapsed * 1000:.0f} ms dal lancio alla chiusura")

    result = App(t).finish()
    t.check("gui-senza-argomenti", result == 64, f"uscita={result}")

    damaged = base / "rotto.zip"
    damaged.write_bytes(small.read_bytes()[:40])
    expect_error(t, "danneggiato", prepare(t, "danneggiato", damaged)[1], 5, "is damaged")
    unknown = base / "ignoto.zip"
    unknown.write_bytes(b"non sono un archivio" * 100)
    expect_error(t, "formato", prepare(t, "formato", unknown)[1], 2, "isn’t supported")
    unsafe = make_zip(base / "fuga.zip", "../fuori.txt", b"no")
    expect_error(t, "percorso", prepare(t, "percorso", unsafe)[1], 7, "unsafe file names")

    parts = t.fixture("gui-volumi")
    (parts / "dati.bin").write_bytes(os.urandom(3 << 20))
    t.tool([t.SEVENZZ, "a", "-v1m", "v.7z", "dati.bin"], parts)
    _, first = prepare(t, "volume", parts / "v.7z.001")
    expect_error(t, "volume", first, 6, "is incomplete")

    # Riuscita con qualcosa in meno: va detto, con il nome reso leggibile e senza inganni.
    linked = base / "collegamenti.tar"
    with tarfile.open(linked, "w") as tar:
        info = tarfile.TarInfo("vero.txt")
        info.size = 2
        tar.addfile(info, io.BytesIO(b"ok"))
        link = tarfile.TarInfo("finto")
        link.type, link.linkname = tarfile.SYMTYPE, "vero.txt"
        tar.addfile(link)
    folder, archive = prepare(t, "collegamenti", linked)
    disguised = folder / "foto\u202Egpj.tar"
    archive.rename(disguised)
    app = App(t, disguised)
    box = app.wait("message")
    shown = text(box, MESSAGE) if box else ""
    if box:
        user32.PostMessageW(box, WM_CLOSE, 0, 0)
    result = app.finish()
    t.check("gui-collegamenti-segnalati", result == 0 and "Links skipped for safety: 1." in shown
            and (folder / "foto\u202Egpj" / "vero.txt").exists() is False and (folder / "vero.txt").exists(),
            f"uscita={result} {shown!r}")
    t.check("gui-nome-ingannevole-neutralizzato", "foto[U+202E]gpj.tar" in shown and "\u202E" not in shown, repr(shown))

    # Cartella in cui non si puo' creare nulla: l'archivio resta leggibile.
    folder, archive = prepare(t, "negato", small)
    who = os.environ["USERDOMAIN"] + "\\" + os.environ["USERNAME"]
    subprocess.run(["icacls", str(folder), "/deny", f"{who}:(AD,WD)"], check=True, capture_output=True)
    try:
        expect_error(t, "accesso-negato", archive, 14, "Access was denied")
    finally:
        subprocess.run(["icacls", str(folder), "/remove:d", who], check=True, capture_output=True)

    # Worker che muore a meta': lo fa la sonda, al posto di quello vero, in una copia dell'applicazione.
    crash = t.fixture("gui-crash")
    shutil.copy(t.BIN / "DeZippa.exe", crash / "DeZippa.exe")
    shutil.copy(t.BIN / "7z.dll", crash / "7z.dll")
    shutil.copy(t.BIN / "dz_probe_worker.exe", crash / "DeZippaWorker.exe")
    for runtime in t.BIN.glob("clang_rt.*.dll"):  # solo nella build strumentata
        shutil.copy(runtime, crash / runtime.name)
    folder = t.case("gui-worker")
    archive = folder / "half-then-exit.zip"
    archive.write_bytes(b"PK\x03\x04\n")
    expect_error(t, "worker", archive, 12, "stopped unexpectedly", exe=crash / "DeZippa.exe")

    # Estrazione lunga: finestra dopo la soglia, senza fuoco, poi Cancel.
    folder, archive = prepare(t, "annulla", big)
    foreground = user32.GetForegroundWindow()
    app = App(t, archive)
    window = app.wait("progress")
    appeared = time.monotonic() - app.started
    if window:
        focus = user32.GetForegroundWindow()
        name, operation = text(window, NAME), text(window, OPERATION)
        time.sleep(0.15)
        position = user32.SendMessageW(user32.GetDlgItem(window, BAR), PBM_GETPOS, 0, None)
        t.check("gui-avanzamento-finestra",
                name == archive.name and operation == "Extracting…" and appeared >= 0.45,
                f"{name!r} {operation!r} dopo {appeared:.2f}s")
        t.check("gui-avanzamento-senza-fuoco", focus != window, f"prima={foreground} durante={focus} nostra={window}")
        t.check("gui-avanzamento-determinato", 0 < position <= 1000, f"posizione={position}")
        user32.PostMessageW(window, WM_COMMAND, IDCANCEL, 0)
    result = app.finish()
    t.check("gui-annulla", bool(window) and result == 1 and "message" not in app.seen
            and others(folder, archive.name) == [],
            f"uscita={result} finestre={app.seen} residui={others(folder, archive.name)}")

    folder, archive = prepare(t, "lungo", big)
    app = App(t, archive)
    window = app.wait("progress")
    result = app.finish()
    t.check("gui-chiusura-automatica", bool(window) and gone(window) and result == 0
            and app.seen == ["progress"] and (folder / "grande.bin").stat().st_size == 1000 << 20,
            f"uscita={result} finestre={app.seen}")
    (folder / "grande.bin").unlink()

    # Password: errata, poi giusta; e rinuncia.
    secret = t.fixture("gui-password")
    (secret / "nascosto.txt").write_text("contenuto")
    t.tool([t.SEVENZZ, "a", "-mhe=on", "-p" + PASSWORD, "s.7z", "nascosto.txt"], secret)
    folder, archive = prepare(t, "password", secret / "s.7z")
    app = App(t, archive)
    dialog = app.wait("password")
    first = retry = ""
    if dialog:
        first, before = text(dialog, PROMPT), text(dialog, RETRY)
        user32.SendMessageW(user32.GetDlgItem(dialog, EDIT), WM_SETTEXT, 0, ctypes.create_unicode_buffer("sbagliata"))
        user32.PostMessageW(dialog, WM_COMMAND, IDOK, 0)
        gone(dialog)
        dialog = app.wait("password")
        if dialog:
            retry = text(dialog, RETRY)
            user32.SendMessageW(user32.GetDlgItem(dialog, EDIT), WM_SETTEXT, 0,
                                ctypes.create_unicode_buffer(PASSWORD))
            user32.PostMessageW(dialog, WM_COMMAND, IDOK, 0)
    result = app.finish()
    t.check("gui-password-richiesta", archive.name in first and before == "", f"{first!r} {before!r}")
    t.check("gui-password-errata-poi-giusta", "didn’t work" in retry and result == 0 and "message" not in app.seen
            and (folder / "nascosto.txt").read_text() == "contenuto", f"uscita={result} {retry!r}")

    folder, archive = prepare(t, "rinuncia", secret / "s.7z")
    app = App(t, archive)
    dialog = app.wait("password")
    if dialog:
        user32.PostMessageW(dialog, WM_COMMAND, IDCANCEL, 0)
    result = app.finish()
    t.check("gui-password-rinuncia", bool(dialog) and result == 1 and "message" not in app.seen
            and others(folder, archive.name) == [], f"uscita={result} finestre={app.seen}")

    # Piu' archivi insieme, un processo ciascuno come fa Esplora file, stessa cartella e stesso nome.
    folder = t.case("gui-contemporanei")
    archives = []
    for i in range(8):
        archives.append(folder / f"a{i}.zip")
        make_zip(archives[-1], "uguale.txt", str(i))
    apps = [App(t, a) for a in archives]
    codes = [a.finish() for a in apps]
    contents = sorted(p.read_text() for p in folder.glob("uguale*.txt"))
    t.check("gui-contemporanei", codes == [0] * 8 and contents == [str(i) for i in range(8)]
            and not t.leftovers(folder), f"uscite={codes} contenuti={contents}")

    # Piu' argomenti allo stesso processo: in sequenza.
    folder = t.case("gui-argomenti")
    for i in range(2):
        make_zip(folder / f"b{i}.zip", f"f{i}.txt", "x")
    result = App(t, folder / "b0.zip", folder / "b1.zip").finish()
    t.check("gui-piu-argomenti", result == 0 and (folder / "f0.txt").exists() and (folder / "f1.txt").exists(),
            f"uscita={result}")

    resource_errors(t, small)
    dialogs(t, big)
    associations(t, small)
    keyboard_and_interruption(t, small, big)

    listing = subprocess.run(["tasklist", "/FO", "CSV", "/NH"], capture_output=True).stdout.decode("mbcs", "replace")
    left = [line for line in listing.splitlines() if line.lower().startswith(('"dezippa', '"dz_probe'))]
    t.check("gui-nessun-processo-residuo", not left, str(left))
