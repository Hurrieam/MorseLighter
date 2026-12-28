#include <windows.h>
#include <commdlg.h>
#include <string>
#include <fstream>
#include <cwctype>
#include "Transmission.h"

#pragma comment(lib, "comdlg32.lib")

namespace {
constexpr int Open = 1001, Save = 1002, Exit = 1003, Toggle = 2001, Editor = 3001;
constexpr COLORREF Background = RGB(16,24,39), Surface = RGB(28,41,60);
constexpr COLORREF Mint = RGB(101,235,197), White = RGB(240,246,255), Muted = RGB(169,189,212);
HWND edit, toggle;
HFONT editorFont;
HBRUSH editorBrush;
bool dirty = false, playing = false, lit = false, preparing = false;
std::wstring name = L"未命名", message;
size_t position = 0, symbol = 0;
constexpr BYTE keys[]{VK_CAPITAL, VK_NUMLOCK, VK_SCROLL};
bool snapshot[3]{};

inline void Panel(HDC dc, RECT r, COLORREF color, int radius = 12) {
	auto brush = SelectObject(dc, GetStockObject(DC_BRUSH));
	auto pen = SelectObject(dc, GetStockObject(NULL_PEN));
	SetDCBrushColor(dc, color);
	RoundRect(dc, r.left, r.top, r.right + 1, r.bottom + 1, radius * 2, radius * 2);
	SelectObject(dc, pen);
	SelectObject(dc, brush);
}

inline void Label(HDC dc, RECT r, const std::wstring& text, int size, COLORREF color,
	UINT align = DT_CENTER, int weight = FW_SEMIBOLD, LPCWSTR face = L"Microsoft YaHei UI") {
	HFONT font = CreateFontW(-size, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
		0, 0, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
	auto old = SelectObject(dc, font);
	SetTextColor(dc, color);
	SetBkMode(dc, TRANSPARENT);
	DrawTextW(dc, text.c_str(), -1, &r, align | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
	SelectObject(dc, old);
	DeleteObject(font);
}

template<typename Draw>
void PaintWindow(HWND window, Draw draw) {
	RECT r;
	GetClientRect(window, &r);
	PAINTSTRUCT ps;
	HDC dc = BeginPaint(window, &ps);
	HDC buffer = CreateCompatibleDC(dc);
	HBITMAP bitmap = CreateCompatibleBitmap(dc, r.right, r.bottom);
	auto old = SelectObject(buffer, bitmap);
	if (old) {
		draw(buffer, r);
		BitBlt(dc, 0, 0, r.right, r.bottom, buffer, 0, 0, SRCCOPY);
		SelectObject(buffer, old);
	} else draw(dc, r);
	DeleteObject(bitmap);
	DeleteDC(buffer);
	EndPaint(window, &ps);
}

// Write beside the destination so a failed save never truncates the old file.
static bool ReplaceContents(const wchar_t* path, const void* data, DWORD bytes) {
	std::wstring dir(path);
	dir.resize(dir.find_last_of(L"\\/") + 1);
	wchar_t temp[MAX_PATH];
	if (!GetTempFileNameW(dir.c_str(), L"tmp", 0, temp)) return false;
	HANDLE file = CreateFileW(temp, GENERIC_WRITE, 0, nullptr, TRUNCATE_EXISTING,
		FILE_ATTRIBUTE_NORMAL, nullptr);
	bool ok = false;
	if (file != INVALID_HANDLE_VALUE) {
		DWORD written = 0;
		ok = WriteFile(file, data, bytes, &written, nullptr) && written == bytes && FlushFileBuffers(file);
		if (!CloseHandle(file)) ok = false;
	}
	if (ok && MoveFileExW(temp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
	DeleteFileW(temp);
	return false;
}

std::wstring EditorText() {
	std::wstring text(GetWindowTextLengthW(edit) + 1, L'\0');
	int length = GetWindowTextW(edit, text.data(), static_cast<int>(text.size()));
	text.resize(length);
	return text;
}

void Title(HWND window) {
	SetWindowTextW(window, (L"摩斯闪影  ·  " + name + (dirty ? L" *" : L"")).c_str());
}

bool FileDialog(HWND window, bool save) {
	wchar_t path[MAX_PATH]{};
	if (save) {
		SYSTEMTIME t;
		GetLocalTime(&t);
		swprintf_s(path, L"Morse-%04d%02d%02d%02d%02d%02d%03d.txt", t.wYear, t.wMonth,
			t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
	}
	OPENFILENAMEW ofn{};
	ofn.lStructSize = sizeof(ofn);
	ofn.hwndOwner = window;
	ofn.lpstrFile = path;
	ofn.nMaxFile = _countof(path);
	ofn.lpstrFilter = L"文本文件 (*.txt)\0*.txt\0所有文件 (*.*)\0*.*\0";
	ofn.lpstrTitle = save ? L"保存报文" : L"打开报文";
	ofn.lpstrDefExt = L"txt";
	ofn.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
	if (save ? !GetSaveFileNameW(&ofn) : !GetOpenFileNameW(&ofn)) return false;
	auto error = [window](LPCWSTR reason) {
		MessageBoxW(window, reason, L"摩斯闪影", MB_ICONERROR);
		return false;
	};
	if (save) {
		std::string bytes;
		if (!EncodeLegacy(EditorText(), bytes))
			return error(L"报文超过 32 MiB 或包含当前系统代码页无法保存的字符。原文件未更改。");
		if (!ReplaceContents(path, bytes.data(), static_cast<DWORD>(bytes.size())))
			return error(L"保存失败，请检查文件权限和剩余空间。");
	} else {
		std::ifstream file(path, std::ios::binary | std::ios::ate);
		std::streamoff length = file.tellg();
		if (length < 0 || length > MaxBytes) return error(L"无法打开文件或文件超过 32 MiB。");
		std::string bytes(static_cast<size_t>(length), '\0');
		file.seekg(0);
		if (!file.read(bytes.data(), length)) return error(L"读取文件失败。");
		std::wstring text;
		if (!DecodeLegacy(bytes, text)) return error(L"文件不是有效的本地编码文本。");
		if (!SetWindowTextW(edit, text.c_str())) return error(L"无法加载报文。");
	}
	name = std::wstring(path).substr(std::wstring(path).find_last_of(L"\\/") + 1);
	dirty = false;
	Title(window);
	return true;
}

bool AskToSave(HWND window) {
	if (!dirty) return true;
	int choice = MessageBoxW(window, L"要保存当前报文的更改吗？", L"摩斯闪影", MB_YESNOCANCEL | MB_ICONQUESTION);
	return choice == IDNO || (choice == IDYES && FileDialog(window, true));
}

bool SetLight(BYTE key, bool on) {
	if (((GetKeyState(key) & 1) != 0) == on) return true;
	INPUT events[2]{};
	for (auto& event : events) {
		event.type = INPUT_KEYBOARD;
		event.ki.wVk = key;
		if (key == VK_NUMLOCK) event.ki.dwFlags = KEYEVENTF_EXTENDEDKEY;
	}
	events[1].ki.dwFlags |= KEYEVENTF_KEYUP;
	return SendInput(2, events, sizeof(INPUT)) == 2;
}

void Stop(HWND window) {
	if (!playing) return;
	playing = lit = preparing = false;
	KillTimer(window, 1);
	bool restored = true;
	for (int i = 0; i < 3; ++i) restored &= SetLight(keys[i], snapshot[i]);
	SendMessageW(edit, EM_SETREADONLY, FALSE, 0);
	SetWindowTextW(toggle, L"开始发报     Ctrl + Enter");
	InvalidateRect(toggle, nullptr, FALSE);
	InvalidateRect(window, nullptr, FALSE);
	if (!restored) MessageBoxW(window, L"请检查键盘锁定键状态。", L"未能恢复全部指示灯", MB_ICONWARNING);
}

void Tick(HWND window) {
	if (!playing) return;
	if (preparing) {
		// Do not synthesize Ctrl+Scroll Lock when started via Ctrl+Enter.
		if (GetKeyState(VK_CONTROL) & 0x8000) {
			if (!SetTimer(window, 1, 50, nullptr)) Stop(window);
			return;
		}
		preparing = false;
		bool ready = true;
		for (BYTE key : keys) ready &= SetLight(key, false);
		if (!ready || !SetTimer(window, 1, 150, nullptr)) {
			Stop(window);
			MessageBoxW(window, L"无法开始发报。", L"摩斯闪影", MB_ICONERROR);
		}
		return;
	}
	if (position == message.size()) {
		Stop(window);
		return;
	}
	KillTimer(window, 1);
	unsigned units = 1;
	lit = !lit;
	if (lit) {
		units = Morse(message[position])[symbol] == '.' ? 1 : 3;
	} else if (!Morse(message[position])[++symbol]) {
		symbol = 0;
		++position;
		units = position == message.size() ? 1 : 3;
		if (position < message.size() && message[position] == L' ') {
			++position;
			units = 7;
		}
	}
	bool ok = true;
	for (BYTE key : keys) ok &= SetLight(key, lit);
	if (!ok || !SetTimer(window, 1, units * 150, nullptr)) {
		Stop(window);
		MessageBoxW(window, L"无法控制键盘灯或启动定时器。", L"发报中断", MB_ICONERROR);
	}
	InvalidateRect(window, nullptr, FALSE);
}

void Start(HWND window) {
	message = Normalize(EditorText());
	if (message.empty()) {
		MessageBoxW(window, L"请先输入英文字母或数字。", L"没有可发送的内容", MB_ICONINFORMATION);
		SetFocus(edit);
		return;
	}
	for (int i = 0; i < 3; ++i) snapshot[i] = (GetKeyState(keys[i]) & 1) != 0;
	position = symbol = 0;
	playing = true;
	lit = false;
	SendMessageW(edit, EM_SETREADONLY, TRUE, 0);
	SetWindowTextW(toggle, L"停止发报     Esc");
	InvalidateRect(toggle, nullptr, FALSE);
	SetFocus(toggle);
	preparing = true;
	Tick(window);
	InvalidateRect(window, nullptr, FALSE);
}

void Draw(HDC dc, RECT r) {
	int w = r.right, h = r.bottom;
	Panel(dc, r, Background, 0);
	for (int i = 0; i < 5; ++i) {
		int height = 5 + (i == 2 ? 13 : i % 2 ? 6 : 0);
		Panel(dc, {25+i*7,44-height,29+i*7,44+height}, Mint, 2);
	}
	Label(dc, {72,20,230,68}, L"摩斯闪影", 25, White, DT_LEFT, FW_BOLD);
	Panel(dc, {w-130,28,w-24,60}, Surface, 16);
	Panel(dc, {w-114,40,w-105,49}, lit ? Mint : Muted, 5);
	Label(dc, {w-100,28,w-32,60}, playing ? L"发报中" : L"待机", 14, lit ? Mint : White);
	Panel(dc, {24,86,w-24,h-178}, Surface, 16);
	Label(dc, {42,94,w-150,134}, name + (dirty ? L" *" : L""), 15, Mint, DT_LEFT);
	Label(dc, {w-150,94,w-44,134}, std::to_wstring(GetWindowTextLengthW(edit)) + L" 字符", 14, Muted, DT_RIGHT);
	Panel(dc, {42,135,w-42,136}, RGB(54,71,95), 0);
	Label(dc, {26,h-168,w-24,h-132}, L"仅发送英文字母和数字，空格或换行分词", 14, Muted, DT_LEFT);
	Label(dc, {26,h-132,w-24,h-94}, L"键盘指示灯", 15, White, DT_LEFT);
	if (playing && position < message.size()) {
		auto code = Morse(message[position]);
		std::wstring preview(1, message[position]);
		preview += L"    ";
		for (; *code; ++code) preview += *code == '.' ? L"● " : L"━ ";
		Label(dc, {121,h-132,w-24,h-94}, preview, 17, lit ? Mint : Muted, DT_RIGHT);
	} else {
		Label(dc, {121,h-132,w-24,h-94}, L"发报时会切换锁定键", 14, Muted, DT_RIGHT);
	}
}

LRESULT CALLBACK WindowProc(HWND window, UINT msg, WPARAM key, LPARAM param) {
	switch (msg) {
	case WM_CREATE: {
		HMENU menu = CreateMenu(), file = CreatePopupMenu();
		AppendMenuW(file, MF_STRING, Open, L"打开…\tCtrl+O");
		AppendMenuW(file, MF_STRING, Save, L"另存为…\tCtrl+S");
		AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
		AppendMenuW(file, MF_STRING, Exit, L"退出\tCtrl+W");
		AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(file), L"文件");
		SetMenu(window, menu);
		editorBrush = CreateSolidBrush(Surface);
		editorFont = CreateFontW(-20,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
		edit = CreateWindowW(L"EDIT", L"", WS_VISIBLE | WS_CHILD | WS_TABSTOP | WS_VSCROLL |
			ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN, 0,0,0,0,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(Editor)),nullptr,nullptr);
		toggle = CreateWindowW(L"BUTTON", L"开始发报     Ctrl + Enter", WS_VISIBLE | WS_CHILD | WS_TABSTOP |
			BS_OWNERDRAW, 0,0,0,0,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(Toggle)),nullptr,nullptr);
		if (!edit || !toggle) return -1;
		SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(editorFont), TRUE);
		SendMessageW(edit, EM_SETLIMITTEXT, MaxBytes, 0);
		Title(window);
		return 0;
	}
	case WM_GETMINMAXINFO:
		reinterpret_cast<MINMAXINFO*>(param)->ptMinTrackSize = {420,510};
		return 0;
	case WM_SIZE:
		if (key != SIZE_MINIMIZED && edit && toggle) {
			int w = LOWORD(param), h = HIWORD(param);
			MoveWindow(edit, 42,152,w-84,h-348,TRUE);
			MoveWindow(toggle, 24,h-78,w-48,54,TRUE);
			InvalidateRect(window, nullptr, FALSE);
		}
		return 0;
	case WM_ERASEBKGND: return 1;
	case WM_PAINT:
		PaintWindow(window, Draw);
		return 0;
	case WM_CTLCOLOREDIT:
	case WM_CTLCOLORSTATIC: {
		HDC dc = reinterpret_cast<HDC>(key);
		SetTextColor(dc, White);
		SetBkColor(dc, Surface);
		return reinterpret_cast<LRESULT>(editorBrush);
	}
	case WM_DRAWITEM: {
		auto& item = *reinterpret_cast<DRAWITEMSTRUCT*>(param);
		Panel(item.hDC, item.rcItem, Background, 0);
		Panel(item.hDC, item.rcItem, item.itemState & ODS_SELECTED ? Muted : playing ? RGB(255,161,136) : Mint);
		wchar_t caption[64]{};
		GetWindowTextW(toggle, caption, 64);
		Label(item.hDC, item.rcItem, caption, 17, Background);
		if (item.itemState & ODS_FOCUS) DrawFocusRect(item.hDC, &item.rcItem);
		return TRUE;
	}
	case WM_TIMER:
		if (key == 1) Tick(window);
		return 0;
	case WM_COMMAND:
		switch (LOWORD(key)) {
		case Editor:
			if (HIWORD(key) == EN_CHANGE) {
				dirty = true;
				Title(window);
				InvalidateRect(window, nullptr, FALSE);
			}
			break;
		case Toggle:
			if (playing) Stop(window); else Start(window);
			break;
		case Open:
		case Save:
			Stop(window);
			if (LOWORD(key) == Save || AskToSave(window)) FileDialog(window, LOWORD(key) == Save);
			SetFocus(edit);
			break;
		case Exit: PostMessageW(window, WM_CLOSE, 0, 0); break;
		}
		return 0;
	case WM_CLOSE:
		Stop(window);
		if (AskToSave(window)) DestroyWindow(window);
		return 0;
	case WM_DESTROY:
		Stop(window);
		DeleteObject(editorBrush);
		DeleteObject(editorFont);
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(window, msg, key, param);
}
} // namespace

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int show) {
	HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Global\\MorseLighterUniqueMutex");
	if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
		if (mutex) CloseHandle(mutex);
		return 0;
	}
	WNDCLASSW wc{};
	wc.lpfnWndProc = WindowProc;
	wc.hInstance = instance;
	wc.lpszClassName = L"MorseFinalUIClass";
	wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
	if (!RegisterClassW(&wc)) return 1;
	HWND window = CreateWindowW(wc.lpszClassName, L"摩斯闪影", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
		CW_USEDEFAULT, CW_USEDEFAULT, 580, 590, nullptr, nullptr, instance, nullptr);
	if (!window) return 1;
	ShowWindow(window, show);
	SetFocus(edit);
	MSG msg{};
	while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
		if (msg.message == WM_KEYDOWN) {
			bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
			auto key = msg.wParam;
			if (ctrl && key == 'A' && GetFocus() == edit) {
				SendMessageW(edit, EM_SETSEL, 0, -1);
				continue;
			}
			int command = ctrl ? (key == 'O' ? Open : key == 'S' ? Save : key == 'W' ? Exit :
				key == VK_RETURN ? Toggle : 0) : ((key == VK_ESCAPE && playing) ||
				(key == VK_RETURN && GetFocus() == toggle) ? Toggle : 0);
			if (command) {
				if (!(msg.lParam & 0x40000000)) SendMessageW(window, WM_COMMAND, command, 0);
				continue;
			}
			if (key == VK_TAB && IsDialogMessageW(window, &msg)) continue;
		}
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
	CloseHandle(mutex);
	return static_cast<int>(msg.wParam);
}
