#include <windows.h>
#include <commctrl.h>
#include <vector>
#include <string>
#include <thread>
#include <atomic>
#include <filesystem>
#include <cwchar>
#include "res/resource.h"
#include "interception.h"
#include "vision.h"
#include "mouse_input.h"

#pragma comment(lib, "comctl32.lib")

// ==== Kontrol ID'leri ====
#define IDC_LBL_STATUS    200
#define IDC_BTN_TEST      3
#define IDC_BTN_PANIC     4
#define IDC_EDIT_THRESH   500
#define IDC_LBL_THRESH    501

// ==== Yapılar ====
struct Skill {
    std::wstring key;
    int delayMs;
};

// ==== Global ====
std::vector<Skill> g_skills;
HWND hSkillList;
std::atomic<bool> g_running{ false };
std::atomic<bool> g_templateLoaded{ false };
HHOOK g_hHook = nullptr;
HWND g_mainHwnd = nullptr;
double g_threshold = 0.30; // varsayılan eşik

// ==== DPI uyumluluğu ====
static void EnableDPIAwareness() {
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    if (!hUser) return;
    auto pSetProcessDPIAware = (BOOL(WINAPI*)())GetProcAddress(hUser, "SetProcessDPIAware");
    if (pSetProcessDPIAware) pSetProcessDPIAware();
}

// ==== Yardımcı: threshold'u UI'dan oku ====
double ReadThresholdFromUI() {
    if (!g_mainHwnd) return g_threshold;
    wchar_t buf[64]{};
    GetDlgItemTextW(g_mainHwnd, IDC_EDIT_THRESH, buf, 63);
    if (wcslen(buf) == 0) return g_threshold;

    wchar_t* endptr = nullptr;
    double val = wcstod(buf, &endptr);
    if (endptr == buf || !_finite(val)) return g_threshold;

    if (val < 0.05) val = 0.05;
    if (val > 0.95) val = 0.95;
    g_threshold = val;
    return g_threshold;
}

// ==== Klavye ====
unsigned short charToScanCode(wchar_t key) {
    if (key >= L'a' && key <= L'z') key = key - L'a' + L'A';
    switch (key) {
    case L'A': return 0x1E; case L'B': return 0x30; case L'C': return 0x2E;
    case L'D': return 0x20; case L'E': return 0x12; case L'F': return 0x21;
    case L'G': return 0x22; case L'H': return 0x23; case L'I': return 0x17;
    case L'J': return 0x24; case L'K': return 0x25; case L'L': return 0x26;
    case L'M': return 0x32; case L'N': return 0x31; case L'O': return 0x18;
    case L'P': return 0x19; case L'Q': return 0x10; case L'R': return 0x13;
    case L'S': return 0x1F; case L'T': return 0x14; case L'U': return 0x16;
    case L'V': return 0x2F; case L'W': return 0x11; case L'X': return 0x2D;
    case L'Y': return 0x15; case L'Z': return 0x2C;
    case L'0': return 0x0B; case L'1': return 0x02; case L'2': return 0x03;
    case L'3': return 0x04; case L'4': return 0x05; case L'5': return 0x06;
    case L'6': return 0x07; case L'7': return 0x08; case L'8': return 0x09;
    case L'9': return 0x0A;
    case L' ': return 0x39; case L'\t': return 0x0F; case L'\n': return 0x1C; case L'\r': return 0x1C;
    }
    return 0;
}

void sendKey(unsigned short scanCode) {
    if (!scanCode) return;

    InterceptionContext context = interception_create_context();
    interception_set_filter(context, interception_is_keyboard, INTERCEPTION_FILTER_KEY_ALL);

    for (int device = 1; device <= INTERCEPTION_MAX_KEYBOARD; ++device) {
        if (!interception_is_keyboard(device)) continue;

        InterceptionKeyStroke stroke{}; stroke.code = scanCode; stroke.information = 0;
        InterceptionStroke buffer;

        stroke.state = INTERCEPTION_KEY_DOWN;
        memcpy(buffer, &stroke, sizeof(stroke));
        int ret1 = interception_send(context, device, &buffer, 1);
        if (ret1 != 1) continue;

        Sleep(100); // tek vuruş

        stroke.state = INTERCEPTION_KEY_UP;
        memcpy(buffer, &stroke, sizeof(stroke));
        interception_send(context, device, &buffer, 1);
        break;
    }
    interception_destroy_context(context);
}

// ==== Skill Ekle Dialog ====
INT_PTR CALLBACK SkillDlgProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK) {
            wchar_t keyBuf[16], delayBuf[16];
            GetDlgItemTextW(hDlg, IDC_EDIT_KEY, keyBuf, 16);
            GetDlgItemTextW(hDlg, IDC_EDIT_DELAY, delayBuf, 16);
            int delay = _wtoi(delayBuf);
            if (delay < 100) delay = 100;

            if (wcslen(keyBuf) > 0 && delay > 0) {
                g_skills.push_back({ keyBuf, delay });
                wchar_t listEntry[64];
                swprintf_s(listEntry, L"%s - %dms", keyBuf, delay);
                SendMessageW(hSkillList, LB_ADDSTRING, 0, (LPARAM)listEntry);
            }
            EndDialog(hDlg, IDOK);
            return (INT_PTR)TRUE;
        }
        else if (LOWORD(wParam) == IDCANCEL) {
            EndDialog(hDlg, IDCANCEL);
            return (INT_PTR)TRUE;
        }
        break;
    }
    return (INT_PTR)FALSE;
}

// ==== Makro Döngüsü ====
void macroLoop(HWND hwnd) {
    if (!g_templateLoaded) {
        wchar_t exePath[MAX_PATH];
        GetModuleFileNameW(NULL, exePath, MAX_PATH);
        std::filesystem::path fullPath = std::filesystem::path(exePath).parent_path() / L"res\\mob.png";
        if (!loadMobTemplate(std::filesystem::path(fullPath).u8string())) {
            MessageBoxW(hwnd, L"mob.png yüklenemedi!", L"Hata", MB_OK | MB_ICONERROR);
            g_running = false;
            return;
        }
        g_templateLoaded = true;
    }

    while (g_running) {
        auto result = findMobOnScreen(ReadThresholdFromUI());
        if (!g_running) break;

        if (result.has_value()) {
            moveMouseTo(result->x, result->y);
            Sleep(100);
            leftClick();
            Sleep(200);
        }

        for (auto& skill : g_skills) {
            if (!g_running) break;
            if (skill.key.empty()) continue;
            unsigned short code = charToScanCode(skill.key[0]);
            if (code) sendKey(code);
            Sleep(skill.delayMs);
        }
    }

    if (g_mainHwnd) SetWindowTextW(GetDlgItem(g_mainHwnd, IDC_LBL_STATUS), L"Makro Durumu: Çalışmıyor");
}

// ==== Low-Level Keyboard Hook (F11 toggle) ====
LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION) {
        KBDLLHOOKSTRUCT* p = (KBDLLHOOKSTRUCT*)lParam;
        if (p->vkCode == VK_F11 && (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN)) {
            g_running = !g_running;
            if (g_running) {
                if (g_mainHwnd) SetWindowTextW(GetDlgItem(g_mainHwnd, IDC_LBL_STATUS), L"Makro Durumu: Çalışıyor");
                std::thread(macroLoop, g_mainHwnd).detach();
            }
            else {
                if (g_mainHwnd) SetWindowTextW(GetDlgItem(g_mainHwnd, IDC_LBL_STATUS), L"Makro Durumu: Çalışmıyor");
            }
            return 1; // F11'i tüket
        }
    }
    return CallNextHookEx(g_hHook, nCode, wParam, lParam);
}

// ==== GUI ====
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        g_mainHwnd = hwnd;

        CreateWindowW(L"BUTTON", L"Skill Ekle", WS_CHILD | WS_VISIBLE,
            20, 20, 100, 30, hwnd, (HMENU)1, nullptr, nullptr);

        hSkillList = CreateWindowW(L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | LBS_NOTIFY,
            20, 60, 200, 200, hwnd, (HMENU)100, nullptr, nullptr);

        CreateWindowW(L"STATIC", L"Makro Durumu: Çalışmıyor", WS_CHILD | WS_VISIBLE,
            250, 20, 220, 20, hwnd, (HMENU)IDC_LBL_STATUS, nullptr, nullptr);

        CreateWindowW(L"STATIC", L"Eşik (0.05–0.95):", WS_CHILD | WS_VISIBLE,
            250, 60, 120, 20, hwnd, (HMENU)IDC_LBL_THRESH, nullptr, nullptr);

        CreateWindowW(L"EDIT", L"0.30",
            WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            370, 58, 80, 22, hwnd, (HMENU)IDC_EDIT_THRESH, nullptr, nullptr);

        CreateWindowW(L"BUTTON", L"MOB Tara (Test)", WS_CHILD | WS_VISIBLE,
            250, 100, 200, 30, hwnd, (HMENU)IDC_BTN_TEST, nullptr, nullptr);

        CreateWindowW(L"BUTTON", L"Panik Durdur", WS_CHILD | WS_VISIBLE,
            250, 140, 200, 30, hwnd, (HMENU)IDC_BTN_PANIC, nullptr, nullptr);

        break;
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == 1) { // Skill Ekle
            DialogBoxParamW(GetModuleHandle(NULL),
                MAKEINTRESOURCE(IDD_SKILL_DIALOG), hwnd, SkillDlgProc, 0);
        }
        else if (LOWORD(wParam) == IDC_BTN_TEST) { // MOB Tara
            const double thr = ReadThresholdFromUI();

            wchar_t exePath[MAX_PATH];
            GetModuleFileNameW(NULL, exePath, MAX_PATH);
            std::filesystem::path fullPath = std::filesystem::path(exePath).parent_path() / L"res\\mob.png";
            if (!g_templateLoaded) {
                if (!loadMobTemplate(std::filesystem::path(fullPath).u8string())) {
                    MessageBoxW(hwnd, L"mob.png yüklenemedi!", L"Hata", MB_OK | MB_ICONERROR);
                    break;
                }
                g_templateLoaded = true;
            }

            auto result = findMobOnScreen(thr);
            if (result.has_value()) {
                moveMouseTo(result->x, result->y);
                Sleep(100);
                leftClick();

                std::wstring msg = L"MOB bulundu ve tıklandı! X=" + std::to_wstring(result->x) +
                    L" Y=" + std::to_wstring(result->y) +
                    L" Güven: " + std::to_wstring((int)(result->confidence * 100)) + L"%";
                MessageBoxW(NULL, msg.c_str(), L"Sonuç", MB_OK);
            }
            else {
                std::wstring msg = L"MOB bulunamadı. Eşik=" + std::to_wstring((int)(thr * 100)) + L"% (last_match.png'ye bak).";
                MessageBoxW(NULL, msg.c_str(), L"Sonuç", MB_OK);
            }
        }
        else if (LOWORD(wParam) == IDC_BTN_PANIC) {
            g_running = false;
            SetWindowTextW(GetDlgItem(hwnd, IDC_LBL_STATUS), L"Makro Durumu: Çalışmıyor");
        }
        break;

    case WM_CLOSE:
        g_running = false;
        DestroyWindow(hwnd);
        break;

    case WM_DESTROY:
        PostQuitMessage(0);
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ==== WinMain ====
int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow) {
    EnableDPIAwareness(); // ✅ DPI farklarını kapat
    g_hHook = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKeyboardProc, hInst, 0);

    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"MacroWin";
    RegisterClassW(&wc);

    HWND hwnd = CreateWindowW(L"MacroWin", L"USKO AutoFarm",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 500, 400,
        nullptr, nullptr, hInst, nullptr);
    ShowWindow(hwnd, nCmdShow);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_hHook) UnhookWindowsHookEx(g_hHook);
    return 0;
}
