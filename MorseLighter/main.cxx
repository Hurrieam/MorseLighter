#include <windows.h>
#include <commdlg.h>
#include <process.h>
#include <stdio.h>

#pragma comment(linker, "/subsystem:windows")
#pragma comment(lib, "comdlg32.lib")

#define ID_M_OPEN      1001
#define ID_M_SAVE      1002
#define ID_M_EXIT      1003
#define ID_BTN_TOGGLE  2001
#define ID_EDIT_TEXT   3001

const int UNIT = 150;
HWND hEditText, hBtnToggle;
volatile bool isPlaying = false;
bool isDirty = false;
wchar_t currentFileName[MAX_PATH] = L"Untitled";

// 记录发报那一刻的状态
bool snapCaps, snapNum, snapScroll;

// --- 物理灯光控制 ---

void SetLightState(BYTE vk, bool on) {
    bool current = (GetKeyState(vk) & 0x0001) != 0;
    if (current != on) {
        keybd_event(vk, 0x45, KEYEVENTF_EXTENDEDKEY, 0);
        keybd_event(vk, 0x45, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP, 0);
    }
}

// 拍照：记录当前瞬间的灯光状态
void SnapshotLights() {
    snapCaps = (GetKeyState(VK_CAPITAL) & 0x0001) != 0;
    snapNum = (GetKeyState(VK_NUMLOCK) & 0x0001) != 0;
    snapScroll = (GetKeyState(VK_SCROLL) & 0x0001) != 0;
}

// 还原：恢复到拍照时的状态
void RestoreSnapshot() {
    SetLightState(VK_CAPITAL, snapCaps);
    SetLightState(VK_NUMLOCK, snapNum);
    SetLightState(VK_SCROLL, snapScroll);
}

void AllOff() {
    SetLightState(VK_CAPITAL, false);
    SetLightState(VK_NUMLOCK, false);
    SetLightState(VK_SCROLL, false);
}

void AllOn() {
    SetLightState(VK_CAPITAL, true);
    SetLightState(VK_NUMLOCK, true);
    SetLightState(VK_SCROLL, true);
}

// --- 摩斯字典 ---
const char* GetMorse(char c) {
    static const char* T[] = { ".-", "-...", "-.-.", "-..", ".", "..-.", "--.", "....", "..", ".---", "-.-", ".-..", "--", "-.", "---", ".--.", "--.-", ".-.", "...", "-", "..-", "...-", ".--", "-..-", "-.--", "--..", ".----","..---","...--","....-",".....","-....","--...","---..","----.","-----" };
    if (c >= 'A' && c <= 'Z') return T[c - 'A'];
    if (c >= '0' && c <= '9') return T[c - '0' + 26];
    if (c == ' ') return " ";
    return nullptr;
}

// --- 播放线程 ---
unsigned __stdcall PlayThread(void* pArgs) {
    // 【核心改动】在线程启动、发报开始前瞬间记录状态
    SnapshotLights();

    SetWindowTextW(hBtnToggle, L"STOP (Space)");
    int len = GetWindowTextLengthA(hEditText);
    if (len > 0) {
        char* buffer = (char*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, len + 1);
        if (buffer) {
            GetWindowTextA(hEditText, buffer, len + 1);
            for (int i = 0; i < len && isPlaying; i++) {
                const char* code = GetMorse((char)toupper((unsigned char)buffer[i]));
                if (code) {
                    for (int j = 0; code[j] != '\0' && isPlaying; j++) {
                        if (code[j] == '.') { AllOn(); Sleep(UNIT); AllOff(); }
                        else if (code[j] == '-') { AllOn(); Sleep(UNIT * 3); AllOff(); }
                        else if (code[j] == ' ') { Sleep(UNIT * 4); }
                        if (isPlaying) Sleep(UNIT);
                    }
                    if (isPlaying) Sleep(UNIT * 3);
                }
            }
            HeapFree(GetProcessHeap(), 0, buffer);
        }
    }

    isPlaying = false;
    RestoreSnapshot(); // 发报结束，恢复到刚才记录的状态
    SetWindowTextW(hBtnToggle, L"START TRANSMISSION (Space)");
    return 0;
}

// --- 文件操作逻辑 ---
void DoSaveFile(HWND hwnd) {
    OPENFILENAMEW ofn = { sizeof(ofn) };
    wchar_t szFile[MAX_PATH];
    SYSTEMTIME st; GetLocalTime(&st);
    swprintf(szFile, MAX_PATH, L"Morse-%04d%02d%02d%02d%02d%02d%03d.txt", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    ofn.hwndOwner = hwnd; ofn.lpstrFile = szFile; ofn.nMaxFile = sizeof(szFile); ofn.lpstrFilter = L"Text Files\0*.txt\0"; ofn.Flags = OFN_OVERWRITEPROMPT;
    if (GetSaveFileNameW(&ofn)) {
        HANDLE hFile = CreateFileW(szFile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hFile != INVALID_HANDLE_VALUE) {
            int len = GetWindowTextLengthA(hEditText);
            char* buffer = (char*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, len + 1);
            if (buffer) { GetWindowTextA(hEditText, buffer, len + 1); WriteFile(hFile, buffer, len, NULL, NULL); HeapFree(GetProcessHeap(), 0, buffer); }
            CloseHandle(hFile);
            wcscpy_s(currentFileName, wcsrchr(szFile, L'\\') ? wcsrchr(szFile, L'\\') + 1 : szFile);
            isDirty = false;
            wchar_t fullTitle[MAX_PATH + 100]; swprintf(fullTitle, MAX_PATH + 100, L"MorseLighter - [%s]", currentFileName); SetWindowTextW(hwnd, fullTitle);
        }
    }
}

bool AskToSave(HWND hwnd) {
    if (!isDirty) return true;
    int res = MessageBoxW(hwnd, L"Do you want to save changes?", L"MorseLighter", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (res == IDYES) { DoSaveFile(hwnd); return !isDirty; }
    return (res == IDNO);
}

// --- 窗口过程 ---
LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE: {
        HMENU hMenu = CreateMenu(); HMENU hFileMenu = CreatePopupMenu();
        AppendMenuW(hFileMenu, MF_STRING, ID_M_OPEN, L"&Open\tCtrl+O");
        AppendMenuW(hFileMenu, MF_STRING, ID_M_SAVE, L"&Save\tCtrl+S");
        AppendMenuW(hFileMenu, MF_SEPARATOR, 0, NULL);
        AppendMenuW(hFileMenu, MF_STRING, ID_M_EXIT, L"E&xit\tCtrl+W");
        AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hFileMenu, L"&File"); SetMenu(hwnd, hMenu);
        hEditText = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_VISIBLE | WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN, 0, 0, 0, 0, hwnd, (HMENU)ID_EDIT_TEXT, NULL, NULL);
        SendMessage(hEditText, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
        hBtnToggle = CreateWindowW(L"BUTTON", L"START TRANSMISSION (Space)", WS_VISIBLE | WS_CHILD | BS_DEFPUSHBUTTON, 0, 0, 0, 0, hwnd, (HMENU)ID_BTN_TOGGLE, NULL, NULL);
        SetWindowTextW(hwnd, L"MorseLighter - [Untitled]");
        break;
    }
    case WM_SIZE: {
        MoveWindow(hEditText, 10, 10, LOWORD(lParam) - 20, HIWORD(lParam) - 70, TRUE);
        MoveWindow(hBtnToggle, 10, HIWORD(lParam) - 50, LOWORD(lParam) - 20, 40, TRUE); break;
    }
    case WM_COMMAND:
        if (HIWORD(wParam) == EN_CHANGE && LOWORD(wParam) == ID_EDIT_TEXT) {
            if (!isDirty) { isDirty = true; wchar_t t[MAX_PATH + 100]; swprintf(t, MAX_PATH + 100, L"MorseLighter - [%s]*", currentFileName); SetWindowTextW(hwnd, t); }
        }
        switch (LOWORD(wParam)) {
        case ID_M_OPEN:
            if (AskToSave(hwnd)) {
                OPENFILENAMEW ofn = { sizeof(ofn) }; wchar_t szFile[MAX_PATH] = { 0 };
                ofn.hwndOwner = hwnd; ofn.lpstrFile = szFile; ofn.nMaxFile = sizeof(szFile); ofn.lpstrFilter = L"Text Files\0*.txt\0"; ofn.Flags = OFN_FILEMUSTEXIST;
                if (GetOpenFileNameW(&ofn)) {
                    HANDLE hFile = CreateFileW(szFile, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
                    if (hFile != INVALID_HANDLE_VALUE) {
                        DWORD size = GetFileSize(hFile, NULL); char* buffer = (char*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size + 1);
                        ReadFile(hFile, buffer, size, NULL, NULL); SetWindowTextA(hEditText, buffer); HeapFree(GetProcessHeap(), 0, buffer); CloseHandle(hFile);
                        wcscpy_s(currentFileName, wcsrchr(szFile, L'\\') ? wcsrchr(szFile, L'\\') + 1 : szFile);
                        isDirty = false; wchar_t ft[MAX_PATH + 100]; swprintf(ft, MAX_PATH + 100, L"MorseLighter - [%s]", currentFileName); SetWindowTextW(hwnd, ft);
                    }
                }
            }
            break;
        case ID_M_SAVE: DoSaveFile(hwnd); break;
        case ID_M_EXIT: PostMessage(hwnd, WM_CLOSE, 0, 0); break;
        case ID_BTN_TOGGLE:
            if (!isPlaying) { isPlaying = true; _beginthreadex(NULL, 0, PlayThread, NULL, 0, NULL); }
            else isPlaying = false;
            break;
        }
        break;
    case WM_CLOSE: if (AskToSave(hwnd)) DestroyWindow(hwnd); break;
    case WM_DESTROY:
        isPlaying = false;
        // 这里不需要强制恢复了，因为发报线程结束时已经恢复。
        // 且平时程序不接管灯光，直接退出即可。
        PostQuitMessage(0);
        break;
    default: return DefWindowProcW(hwnd, uMsg, wParam, lParam);
    }
    return 0;
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmd, int nShow) {
    HANDLE hM = CreateMutexW(NULL, TRUE, L"Global\\MorseLighterUniqueMutex");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;

    ACCEL accels[] = { { FCONTROL | FVIRTKEY, 'O', ID_M_OPEN }, { FCONTROL | FVIRTKEY, 'S', ID_M_SAVE }, { FCONTROL | FVIRTKEY, 'W', ID_M_EXIT } };
    HACCEL hAccel = CreateAcceleratorTable(accels, 3);

    WNDCLASSW wc = { 0 }; wc.lpfnWndProc = WindowProc; wc.hInstance = hInst; wc.lpszClassName = L"MorseFinalUIClass";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1); RegisterClassW(&wc);
    HWND hwnd = CreateWindowExW(0, L"MorseFinalUIClass", L"MorseLighter", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 450, 400, NULL, NULL, hInst, NULL);
    ShowWindow(hwnd, nShow);

    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0)) {
        if (msg.message == WM_KEYDOWN && (GetKeyState(VK_CONTROL) & 0x8000)) {
            if (msg.wParam == 'A' || msg.wParam == 'a') { if (GetFocus() == hEditText) { SendMessage(hEditText, EM_SETSEL, 0, -1); continue; } }
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_SPACE && GetFocus() != hEditText) {
            SendMessage(hwnd, WM_COMMAND, ID_BTN_TOGGLE, 0); continue;
        }
        if (!TranslateAccelerator(hwnd, hAccel, &msg)) { TranslateMessage(&msg); DispatchMessage(&msg); }
    }
    if (hM) { ReleaseMutex(hM); CloseHandle(hM); }
    return 0;
}