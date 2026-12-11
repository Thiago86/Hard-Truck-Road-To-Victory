#!/usr/bin/env python3
"""
Hard Truck: Road to Victory - Launcher
--------------------------------------
1. Escolha a(s) ISO(s) dos seus CDs originais (disco 1 e, se quiser, disco 2).
2. O launcher extrai todo o conteudo para  <pasta do launcher>/Game/CD
3. Gera/ajusta o truck.ini, aplica o modo de compatibilidade e abre o jogo.

Sem dependencias externas: leitor ISO9660/Joliet proprio, so biblioteca padrao
(tkinter vem com o Python do Windows). Funciona em Windows 10/11, 32 e 64 bits.

Uso sem janela:
    python HTruckLauncher.py --extract disco1.iso [disco2.iso]
    python HTruckLauncher.py --play
"""
import os
import sys
import json
import struct
import shutil
import subprocess
import threading

APP_DIR = os.path.dirname(os.path.abspath(sys.argv[0] if getattr(sys, "frozen", False) else __file__))
GAME_DIR = os.path.join(APP_DIR, "Game")
CD_DIR = os.path.join(GAME_DIR, "CD")
WRAPPER_DIR = os.path.join(APP_DIR, "wrapper")      # coloque aqui ddraw.dll etc. (dgVoodoo2 / DDrawCompat)
CONFIG_PATH = os.path.join(APP_DIR, "launcher.json")
EXE_NAMES = ("htruck.exe", "truck.exe")

SECTOR = 2048


# --------------------------------------------------------------------------
# Leitor de ISO9660 (+ Joliet para nomes longos/minusculos)
# --------------------------------------------------------------------------
class IsoError(Exception):
    pass


class IsoReader:
    def __init__(self, path):
        self.path = path
        self.f = open(path, "rb")
        self.stride, self.data_off = self._detect_layout()
        self.joliet = False
        self.root = self._read_volume_descriptors()

    def close(self):
        self.f.close()

    # Suporta .iso comum (2048) e imagens "raw" MODE1/2352 e MODE2/2352
    def _detect_layout(self):
        for stride, off in ((2048, 0), (2352, 16), (2352, 24)):
            self.f.seek(16 * stride + off)
            if self.f.read(6)[1:6] == b"CD001":
                return stride, off
        raise IsoError("Nao parece uma imagem ISO9660 valida.")

    def _read_sector(self, lba, count=1):
        out = []
        for i in range(count):
            self.f.seek((lba + i) * self.stride + self.data_off)
            out.append(self.f.read(SECTOR))
        return b"".join(out)

    def _read_volume_descriptors(self):
        pvd_root = None
        joliet_root = None
        lba = 16
        while True:
            d = self._read_sector(lba)
            if len(d) < SECTOR or d[1:6] != b"CD001":
                break
            t = d[0]
            if t == 255:
                break
            if t == 1 and pvd_root is None:
                pvd_root = d[156:190]
            elif t == 2 and d[88:91] in (b"%/@", b"%/C", b"%/E"):
                joliet_root = d[156:190]
            lba += 1
        if joliet_root:
            self.joliet = True
            return joliet_root
        if pvd_root:
            return pvd_root
        raise IsoError("Descritor de volume nao encontrado.")

    def _decode_name(self, raw):
        if self.joliet:
            name = raw.decode("utf-16-be", "replace")
        else:
            name = raw.decode("latin-1", "replace")
        if ";" in name:
            name = name.split(";")[0]
        if name.endswith(".") and len(name) > 1:
            name = name[:-1]
        return name

    def _list_dir(self, rec):
        lba = struct.unpack_from("<I", rec, 2)[0]
        size = struct.unpack_from("<I", rec, 10)[0]
        data = b"".join(self._read_sector(lba + i) for i in range((size + SECTOR - 1) // SECTOR))[:size]
        pos = 0
        while pos < len(data):
            ln = data[pos]
            if ln == 0:  # padding ate o fim do setor
                pos = (pos // SECTOR + 1) * SECTOR
                continue
            r = data[pos:pos + ln]
            pos += ln
            nlen = r[32]
            raw = r[33:33 + nlen]
            if raw in (b"\x00", b"\x01"):
                continue
            yield self._decode_name(raw), r

    def walk(self, rec=None, prefix=""):
        """Gera (caminho_relativo, registro, eh_pasta)."""
        rec = rec or self.root
        for name, r in self._list_dir(rec):
            is_dir = bool(r[25] & 2)
            rel = os.path.join(prefix, name) if prefix else name
            yield rel, r, is_dir
            if is_dir:
                yield from self.walk(r, rel)

    def extract_file(self, rec, dest, progress=None):
        lba = struct.unpack_from("<I", rec, 2)[0]
        size = struct.unpack_from("<I", rec, 10)[0]
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        remaining = size
        with open(dest, "wb") as out:
            while remaining > 0:
                n = min(remaining, 512 * SECTOR)
                sectors = (n + SECTOR - 1) // SECTOR
                chunk = self._read_sector(lba, sectors)[:n]
                out.write(chunk)
                lba += sectors
                remaining -= n
                if progress:
                    progress(len(chunk))
        return size

    def extract_all(self, dest_root, log=None, progress=None):
        entries = list(self.walk())
        total = sum(struct.unpack_from("<I", r, 10)[0] for _, r, d in entries if not d)
        done = [0]

        def prog(n):
            done[0] += n
            if progress:
                progress(done[0], total)

        count = 0
        for rel, r, is_dir in entries:
            target = os.path.join(dest_root, rel)
            if is_dir:
                os.makedirs(target, exist_ok=True)
            else:
                self.extract_file(r, target, prog)
                count += 1
                if log:
                    log(rel)
        return count


def read_volume_label(path):
    with open(path, "rb") as f:
        for stride, off in ((2048, 0), (2352, 16), (2352, 24)):
            f.seek(16 * stride + off)
            d = f.read(2048)
            if d[1:6] == b"CD001":
                return d[40:72].decode("latin-1", "replace").strip()
    return ""


# --------------------------------------------------------------------------
# Configuracao, ini e compatibilidade
# --------------------------------------------------------------------------
def load_config():
    try:
        with open(CONFIG_PATH, "r", encoding="utf-8") as f:
            return json.load(f)
    except Exception:
        return {"isos": [], "compat_win98": True, "compat_640": False, "use_patched": True, "exe": ""}


def save_config(cfg):
    with open(CONFIG_PATH, "w", encoding="utf-8") as f:
        json.dump(cfg, f, indent=2, ensure_ascii=False)


def find_game_exe(root=GAME_DIR):
    if os.path.isdir(root):
        for fn in os.listdir(root):                      # preferir Game\HTruck.exe
            if fn.lower() in EXE_NAMES and os.path.isfile(os.path.join(root, fn)):
                return os.path.join(root, fn)
    for base, _dirs, files in os.walk(root):
        for fn in files:
            if fn.lower() in EXE_NAMES:
                return os.path.join(base, fn)
    return None


PATCHED_EXE = os.path.join(APP_DIR, "patch", "HTruck_patched.exe")


def _index_dir(root):
    """Mapa nome-minusculo -> caminho real (Windows nao diferencia, Linux sim)."""
    idx = {}
    for base, _d, files in os.walk(root):
        for fn in files:
            rel = os.path.relpath(os.path.join(base, fn), root).replace("\\", "/").lower()
            idx[rel] = os.path.join(base, fn)
    return idx


def install_minimal(log):
    """Reproduz a instalacao minimal do jogo (arquivos pequenos em Game, dados grandes em Game/CD)."""
    lst = None
    for base, _d, files in os.walk(CD_DIR):
        for fn in files:
            if fn.lower() == "minimal.lst":
                lst = os.path.join(base, fn)
    if not lst:
        log("AVISO: SETUP\\MINIMAL.LST nao encontrado; copiando so o executavel.")
        entries = ["HTruck.exe"]
    else:
        with open(lst, "r", encoding="latin-1") as f:
            entries = [ln.strip() for ln in f if ln.strip()]
    idx = _index_dir(CD_DIR)
    skip = ("truck.ini", "uninst.exe", "setup/uninst.rtf")
    copied = 0
    for e in entries:
        key = e.replace("\\", "/").lower().rstrip("/")
        if e.endswith("\\") or key in skip or key not in idx:
            continue
        dst = os.path.join(GAME_DIR, os.path.basename(idx[key]))
        shutil.copyfile(idx[key], dst)
        copied += 1
    log("instalacao minima: %d arquivos copiados para Game\\" % copied)


def apply_patched_exe(use_patched, log):
    exe = os.path.join(GAME_DIR, "HTruck.exe")
    orig = os.path.join(GAME_DIR, "HTruck_original.exe")
    if not os.path.exists(exe):
        return
    if not os.path.exists(orig):
        shutil.copyfile(exe, orig)
    if use_patched and os.path.exists(PATCHED_EXE):
        shutil.copyfile(PATCHED_EXE, exe)
        log("usando HTruck.exe modificado (patch\\HTruck_patched.exe)")
    else:
        shutil.copyfile(orig, exe)
        log("usando HTruck.exe original da ISO")


def ensure_ini(exe_path):
    """Garante um truck.ini ao lado do executavel, apontando para a pasta CD extraida."""
    ini_dst = os.path.join(os.path.dirname(exe_path), "truck.ini")
    if os.path.exists(ini_dst):
        return ini_dst
    for cand in (os.path.join(APP_DIR, "truck.ini"),):   # o truck.ini do CD tem home=__noinst
        if os.path.exists(cand):
            shutil.copyfile(cand, ini_dst)
            return ini_dst
    return None


def copy_wrapper(exe_dir, log):
    """Copia DLLs de tradução (dgVoodoo2/DDrawCompat) se o usuario as colocou em ./wrapper."""
    if not os.path.isdir(WRAPPER_DIR):
        return
    for fn in os.listdir(WRAPPER_DIR):
        src = os.path.join(WRAPPER_DIR, fn)
        if os.path.isfile(src):
            shutil.copyfile(src, os.path.join(exe_dir, fn))
            log("wrapper copiado: " + fn)


def set_compat_layers(exe_path, win98, res640, log):
    if os.name != "nt":
        return
    import winreg
    key_path = r"Software\Microsoft\Windows NT\CurrentVersion\AppCompatFlags\Layers"
    flags = ["~"]
    if win98:
        flags.append("WIN98")
    if res640:
        flags.append("640X480")
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, key_path) as k:
        if len(flags) == 1:
            try:
                winreg.DeleteValue(k, exe_path)
            except FileNotFoundError:
                pass
        else:
            winreg.SetValueEx(k, exe_path, 0, winreg.REG_SZ, " ".join(flags))
            log("compatibilidade aplicada: " + " ".join(flags[1:]))


def launch_game(cfg, log):
    apply_patched_exe(cfg.get("use_patched", True), log)
    exe = find_game_exe()
    if not exe or not os.path.exists(exe):
        raise RuntimeError("Executavel do jogo nao encontrado. Extraia a ISO primeiro.")
    exe_dir = os.path.dirname(exe)
    ensure_ini(exe)
    copy_wrapper(exe_dir, log)
    set_compat_layers(exe, cfg.get("compat_win98", True), cfg.get("compat_640", False), log)
    log("iniciando: " + exe)
    subprocess.Popen([exe], cwd=exe_dir)


def extract_isos(isos, log, progress):
    os.makedirs(CD_DIR, exist_ok=True)
    for iso in isos:
        log("Lendo " + os.path.basename(iso) + "  (volume: " + (read_volume_label(iso) or "?") + ")")
        r = IsoReader(iso)
        try:
            n = r.extract_all(CD_DIR, log=None, progress=progress)
        finally:
            r.close()
        log("  %d arquivos extraidos" % n)
    install_minimal(log)
    exe = find_game_exe()
    if exe:
        log("Executavel encontrado: " + os.path.relpath(exe, APP_DIR))
    else:
        log("AVISO: htruck.exe/truck.exe nao encontrado no conteudo extraido.")
    return exe


# --------------------------------------------------------------------------
# Interface
# --------------------------------------------------------------------------
def run_gui():
    import tkinter as tk
    from tkinter import ttk, filedialog, messagebox

    cfg = load_config()
    root = tk.Tk()
    root.title("Hard Truck: Road to Victory - Launcher")
    root.geometry("640x470")
    root.resizable(False, False)

    frm = ttk.Frame(root, padding=12)
    frm.pack(fill="both", expand=True)

    iso_vars = [tk.StringVar(value=(cfg["isos"] + ["", ""])[i]) for i in range(2)]
    for i, var in enumerate(iso_vars):
        row = ttk.Frame(frm)
        row.pack(fill="x", pady=3)
        ttk.Label(row, text="ISO disco %d:" % (i + 1), width=12).pack(side="left")
        ttk.Entry(row, textvariable=var).pack(side="left", fill="x", expand=True, padx=4)

        def browse(v=var):
            p = filedialog.askopenfilename(filetypes=[("Imagens de CD", "*.iso *.bin *.img"), ("Todos", "*.*")])
            if p:
                v.set(p)
        ttk.Button(row, text="Procurar...", command=browse).pack(side="left")

    win98 = tk.BooleanVar(value=cfg.get("compat_win98", True))
    r640 = tk.BooleanVar(value=cfg.get("compat_640", False))
    patched = tk.BooleanVar(value=cfg.get("use_patched", True))
    ttk.Checkbutton(frm, text="Usar HTruck.exe modificado (pasta patch), em vez do original da ISO", variable=patched).pack(anchor="w", pady=(8, 0))
    ttk.Checkbutton(frm, text="Modo de compatibilidade Windows 98", variable=win98).pack(anchor="w")
    ttk.Checkbutton(frm, text="Forcar resolucao 640x480", variable=r640).pack(anchor="w")

    logbox = tk.Text(frm, height=14, state="disabled", font=("Consolas", 9))
    logbox.pack(fill="both", expand=True, pady=8)
    bar = ttk.Progressbar(frm, maximum=100)
    bar.pack(fill="x")

    def log(msg):
        def _do():
            logbox.configure(state="normal")
            logbox.insert("end", msg + "\n")
            logbox.see("end")
            logbox.configure(state="disabled")
        root.after(0, _do)

    def progress(done, total):
        pct = 100.0 * done / total if total else 0
        root.after(0, lambda: bar.configure(value=pct))

    btns = ttk.Frame(frm)
    btns.pack(fill="x", pady=(8, 0))
    b_extract = ttk.Button(btns, text="Extrair ISO(s)")
    b_play = ttk.Button(btns, text="Jogar")
    b_extract.pack(side="left")
    b_play.pack(side="right")

    def persist():
        cfg["isos"] = [v.get() for v in iso_vars if v.get()]
        cfg["compat_win98"] = win98.get()
        cfg["compat_640"] = r640.get()
        cfg["use_patched"] = patched.get()
        save_config(cfg)

    def do_extract():
        isos = [v.get() for v in iso_vars if v.get()]
        if not isos:
            messagebox.showwarning("Launcher", "Escolha pelo menos uma ISO.")
            return
        persist()
        b_extract.state(["disabled"])

        def work():
            try:
                exe = extract_isos(isos, log, progress)
                cfg["exe"] = exe or ""
                save_config(cfg)
                log("Pronto. Clique em Jogar.")
            except Exception as e:
                log("ERRO: %s" % e)
            finally:
                root.after(0, lambda: b_extract.state(["!disabled"]))
        threading.Thread(target=work, daemon=True).start()

    def do_play():
        persist()
        try:
            launch_game(cfg, log)
        except Exception as e:
            messagebox.showerror("Launcher", str(e))

    b_extract.configure(command=do_extract)
    b_play.configure(command=do_play)
    if find_game_exe():
        log("Jogo ja extraido. Clique em Jogar.")
    root.mainloop()


def main(argv):
    if "--extract" in argv:
        isos = [a for a in argv[argv.index("--extract") + 1:] if not a.startswith("--")]
        exe = extract_isos(isos, print, lambda d, t: None)
        cfg = load_config()
        cfg["exe"] = exe or ""
        save_config(cfg)
    elif "--play" in argv:
        launch_game(load_config(), print)
    else:
        run_gui()


if __name__ == "__main__":
    main(sys.argv[1:])
