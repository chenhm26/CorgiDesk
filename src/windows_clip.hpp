#pragma once

#include "cliptext.hpp"

namespace fit {

bool clipboardFocus(HWND owner);
bool openWindowsFolder(HWND owner, const std::wstring& path);
DWORD clipboardSequence(HWND owner);
ClipCode writeWindowsFiles(HWND owner, DWORD expectedSequence, const std::vector<std::wstring>& paths);
void releaseWindowsFiles(HWND owner);
bool hasWindowsFiles(HWND owner);
bool hasWindowsScreenshot(HWND owner);
std::string readWindowsImage(HWND owner, DWORD expectedSequence);
std::vector<std::wstring> readWindowsFiles(HWND owner);
ClipResult readWindowsText(HWND owner, bool textOnly = false);
ClipCode writeWindowsText(HWND owner, DWORD expectedSequence, const std::string& text);

} // namespace fit
