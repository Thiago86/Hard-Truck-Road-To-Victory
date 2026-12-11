/* HardTruck.exe - inicia o jogo sem precisar do .bat (faz o mesmo que JOGAR.bat) */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static int existe(const char *p) { return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES; }

int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp, LPSTR cmd, int show) {
    char root[MAX_PATH], recomp[MAX_PATH], orig[MAX_PATH], game[MAX_PATH], ini[MAX_PATH], logp[MAX_PATH], outp[MAX_PATH], linha[2 * MAX_PATH + 8], msg[600];
    (void)hi; (void)hp; (void)cmd; (void)show;
    GetModuleFileNameA(NULL, root, MAX_PATH);
    { char *q = strrchr(root, '\\'); if (q) *q = 0; }
    snprintf(recomp, sizeof recomp, "%s\\htruck_recomp.exe", root);
    snprintf(orig, sizeof orig, "%s\\HTruck_original.exe", root);
    snprintf(game, sizeof game, "%s\\Game", root);
    snprintf(ini, sizeof ini, "%s\\Game\\truck.ini", root);
    snprintf(logp, sizeof logp, "%s\\recomp_log.txt", root);
    snprintf(outp, sizeof outp, "%s\\recomp_stdout.txt", root);
    if (!existe(recomp) || !existe(orig) || !existe(game)) {
        snprintf(msg, sizeof msg, "Faltam arquivos do jogo nesta pasta:\n%s%s%s\nCopie a pasta inteira, sem separar os arquivos.",
                 existe(recomp) ? "" : "- htruck_recomp.exe\n", existe(orig) ? "" : "- HTruck_original.exe\n", existe(game) ? "" : "- pasta Game\n");
        MessageBoxA(NULL, msg, "Hard Truck", MB_OK | MB_ICONERROR);
        return 1;
    }
    /* modo de compatibilidade de cores (o Windows moderno so lista modos de 16 bits assim) */
    {
        HKEY k;
        if (RegCreateKeyExA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\Layers", 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) == ERROR_SUCCESS) {
            const char *v = "~ 16BITCOLOR";
            RegSetValueExA(k, recomp, 0, REG_SZ, (const BYTE *)v, (DWORD)strlen(v) + 1);
            RegCloseKey(k);
        }
    }
    /* truck.ini: tela cheia e opcao "Drops" (chuva) ligada */
    if (existe(ini)) {
        UINT eff = GetPrivateProfileIntA("EFFECTS", "eff", 1023, ini) | 2u;
        char b[16]; snprintf(b, sizeof b, "%u", eff);
        WritePrivateProfileStringA("ENV", "ddraw", "full", ini);
        WritePrivateProfileStringA("EFFECTS", "eff", b, ini);
    }
    {
        SECURITY_ATTRIBUTES sa; STARTUPINFOA si; PROCESS_INFORMATION pi;
        HANDLE hlog, hout;
        memset(&sa, 0, sizeof sa); sa.nLength = sizeof sa; sa.bInheritHandle = TRUE;
        hlog = CreateFileA(logp, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        hout = CreateFileA(outp, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        memset(&si, 0, sizeof si); si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE); si.hStdOutput = hout; si.hStdError = hlog;
        snprintf(linha, sizeof linha, "\"%s\" \"%s\"", recomp, orig);
        memset(&pi, 0, sizeof pi);
        if (!CreateProcessA(recomp, linha, NULL, NULL, TRUE, 0, NULL, game, &si, &pi)) {
            MessageBoxA(NULL, "Nao foi possivel iniciar htruck_recomp.exe.", "Hard Truck", MB_OK | MB_ICONERROR);
            return 1;
        }
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        if (hlog != INVALID_HANDLE_VALUE) CloseHandle(hlog);
        if (hout != INVALID_HANDLE_VALUE) CloseHandle(hout);
    }
    return 0;
}
