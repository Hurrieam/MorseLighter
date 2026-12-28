#pragma once
#include <windows.h>
#include <string>
#include <cwctype>

constexpr int MaxBytes = 32 * 1024 * 1024;

// The original ANSI edit control used the current Windows code page.
inline bool DecodeLegacy(std::string bytes, std::wstring& text) {
	// GetWindowTextLengthA can overestimate the byte count on DBCS systems.
	while (!bytes.empty() && bytes.back() == '\0') bytes.pop_back();
	if (bytes.find('\0') != std::string::npos || bytes.size() > MaxBytes) return false;
	if (bytes.empty()) {
		text.clear();
		return true;
	}
	int n = static_cast<int>(bytes.size());
	int count = MultiByteToWideChar(CP_ACP, MB_ERR_INVALID_CHARS, bytes.data(), n, nullptr, 0);
	if (!count) return false;
	text.resize(count);
	return MultiByteToWideChar(CP_ACP, MB_ERR_INVALID_CHARS, bytes.data(), n, text.data(), count) == count;
}

inline bool EncodeLegacy(const std::wstring& text, std::string& bytes) {
	if (text.empty()) {
		bytes.clear();
		return true;
	}
	int n = static_cast<int>(text.size());
	int count = WideCharToMultiByte(CP_ACP, 0, text.data(), n, nullptr, 0, nullptr, nullptr);
	if (!count || count > MaxBytes) return false;
	bytes.resize(count);
	if (!WideCharToMultiByte(CP_ACP, 0, text.data(), n, bytes.data(), count, nullptr, nullptr)) return false;
	std::wstring check;
	return DecodeLegacy(bytes, check) && check == text;
}

inline const char* Morse(wchar_t c) {
	static constexpr const char* table[] = {
		".-", "-...", "-.-.", "-..", ".", "..-.", "--.", "....", "..", ".---", "-.-", ".-..", "--",
		"-.", "---", ".--.", "--.-", ".-.", "...", "-", "..-", "...-", ".--", "-..-", "-.--", "--..",
		"-----", ".----", "..---", "...--", "....-", ".....", "-....", "--...", "---..", "----."
	};
	if (c >= L'A' && c <= L'Z') return table[c - L'A'];
	if (c >= L'0' && c <= L'9') return table[c - L'0' + 26];
	return nullptr;
}

inline std::wstring Normalize(const std::wstring& text) {
	std::wstring result;
	bool space = false;
	for (auto c : text) {
		if (c >= L'a' && c <= L'z') c -= L'a' - L'A';
		if (Morse(c)) {
			if (space) result += L' ';
			result += c;
			space = false;
		} else if (iswspace(c) && !result.empty()) space = true;
	}
	return result;
}
