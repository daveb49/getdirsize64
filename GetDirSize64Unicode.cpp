// GetDirSize64Unicode.cpp
// NSIS 64bit plugin GetDirSize64,GetDirTreeSize64 Get directory size from DIR command output
//                   GetMBDirSize64,GetMBDirTreeSize64 to return MB (divides by 1048576 = 2^20, rounding)
//                   GetMBDiskFreeSpace: Get free disk space for the drive containing the specified folder, in MB (divides by 1048576 = 2^20, round down)
// DaveB: 20260209
//
/*
* USAGE:
*		push full-path-to-folder
*		getdirsize64::GetDirSize64
*		pop to get Size of specified folder
* and
*		push full-path-to-folder
*		getdirsize64::GetDirTreeSize64
*		pop to get Size of whole subtree including and under specified folder
*
*  Also returns MB (divides by 1048576 = 2^20, rounding)...
*		getdirsize64::GetMBDirSize64
*		getdirsize64::GetMBDirTreeSize64
*  and
* 	    push full-path-to-any-folder-on-drive
* 	    getdirsize64::GetMBDiskFreeSpace
*       pop to get disk free space for the drive containing the specified folder, in MB (divides by 1048576 = 2^20, round down)
* 
* Trims leading/trailing spaces from the path.
* Ensures paths with trailing backslashes or spaces work fine (quote them in the DIR command).
* Returns 0 if the folder is empty or the DIR output is missing.
* Silently handles invalid folders without crashing.
* Works in non-English locales
*
* EXAMPLE: GetDirSizeExample.nsi:
*>>>

!include "MUI2.nsh"

Name "GetDirSize Example"
OutFile "GetDirSizeExample.exe"
InstallDir "$TEMP\GetDirSizeTest"

Page Directory
Page InstFiles

Section
    ; Create test folder and file
    CreateDirectory "$INSTDIR\TestFolder"
    FileOpen $0 "$INSTDIR\TestFolder\file1.txt" w
    FileWrite $0 "Hello world"
    FileClose $0

    ; Size of specified folder
    Push "$INSTDIR\TestFolder"
    getdirsize64::GetDirSize64
    Pop $0
    MessageBox MB_OK "Non-recursive folder size: $0 bytes"

    ; Size of whole subtree including and under specified folder
    Push "$INSTDIR\TestFolder"
    getdirsize64::GetDirTreeSize64
    Pop $1
    MessageBox MB_OK "Recursive folder size: $1 bytes"
SectionEnd

*<<<
*/

#include "pch.h"          // For precompiled header support in VS2022
#include "pluginapi.h"
#include <tchar.h>
#include <windows.h>
#include <string>
#include <vector>
#include <regex>

#include <io.h>
#include <fcntl.h>

#define MAX_LINES 10  // keep last 10 non-empty lines

// Helper: run the supplied cmd silently, and capture the tail (MAX_LINES)
static void _GetTailSilent(const std::wstring& cmd, std::vector<std::wstring>& tail) {
    tail.clear();

    SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
    HANDLE hRead = nullptr, hWrite = nullptr;
    if (!CreatePipe(&hRead, &hWrite, &sa, 0))
        return;

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;
    si.wShowWindow = SW_HIDE;  // hide console

    PROCESS_INFORMATION pi{};
    std::wstring cmdCopy = cmd;  // CreateProcessW can modify the string
    if (cmdCopy.empty())
        return;   // nothing to do

    if (!CreateProcessW(nullptr, &cmdCopy[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(hRead);
        CloseHandle(hWrite);
        return;   // failed to create process
    }
    CloseHandle(hWrite);  // child has inherited write handle

    // Wrap pipe handle in FILE* for fgets
    int fd = _open_osfhandle((intptr_t)hRead, _O_RDONLY);
    if (fd == -1) {
        CloseHandle(hRead);
        WaitForSingleObject(pi.hProcess, INFINITE);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        return;
    }

    FILE* fp = _fdopen(fd, "r");
    if (!fp) {
        _close(fd);
        WaitForSingleObject(pi.hProcess, INFINITE);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        return;
    }

    char buffer[1024];
    while (fgets(buffer, sizeof(buffer), fp)) {
        // Convert ANSI to wide string
        wchar_t wline[1024];
        MultiByteToWideChar(CP_OEMCP, 0, buffer, -1, wline, 1024);
        std::wstring line = wline;

        // Trim CR/LF
        while (!line.empty() && (line.back() == L'\r' || line.back() == L'\n'))
            line.pop_back();

        if (!line.empty()) {
            tail.push_back(line);
            if (tail.size() > MAX_LINES) tail.erase(tail.begin());  // keep last MAX_LINES
        }
    }

    fclose(fp);
    WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
}

// Helper: extract folder size from tail lines (always scan backward)
static std::wstring ExtractSizeFromTail(const std::vector<std::wstring>& tail)
{
    // Anchored regex: "N File(s) X bytes" (digits only)    ...important to SetLocale to English during DIR cmd so Files string matches
    std::wregex re(LR"(^\s*\d+\s+File\(s\)\s+(\d+)\s+bytes\s*$)");
    std::wsmatch match;

    // Scan backward for last matching line
    for (auto it = tail.rbegin(); it != tail.rend(); ++it) {
        if (std::regex_match(*it, match, re) && match.size() > 1) {
            return match[1].str();
        }
    }

    // No match found
    return L"0";
}

// #define MYDEBUGMESSAGES

// _GetDirSize internal function runs DIR command, capture output, keep only last few non-empty lines
static void _GetDirSize(HWND hwndParent, stack_t** stacktop, bool recursive, bool bAsMB)
{
    TCHAR path[MAX_PATH] = { 0 };
    popstringn(path, MAX_PATH); // folder path

    // Trim leading/trailing whitespace
    std::wstring wpath = path;
    wpath.erase(0, wpath.find_first_not_of(L" \t"));
    wpath.erase(wpath.find_last_not_of(L" \t") + 1);

#ifdef MYDEBUGMESSAGES
    MessageBox(NULL, wpath.c_str(), L"DIR Path", MB_OK);
#endif

    // Build DIR command
    std::string cmd = "cmd.exe /C DIR ";
    if (recursive) cmd += "/s ";

    // Convert path to ANSI for cmd.exe
    char pathBuf[MAX_PATH * 4] = { 0 };
    WideCharToMultiByte(CP_OEMCP, 0, wpath.c_str(), -1, pathBuf, sizeof(pathBuf), nullptr, nullptr);

    cmd += "/-c \"";
    cmd += pathBuf;
    cmd += "\"";

    // ensure _popen and fgets loop gets the DIR listing in English so regex match of "Files" string works
    LCID oldLocale = GetThreadLocale();
    SetThreadLocale(MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT));

    // Capture output tail
    std::vector<std::wstring> tail;
    _GetTailSilent(std::wstring(cmd.begin(), cmd.end()), tail);

    // Restore previous thread locale
    SetThreadLocale(oldLocale);

#ifdef MYDEBUGMESSAGES
    std::wstring debugLines;        show captured tail lines
    for (const auto& line : tail) debugLines += line + L"\r\n";
    MessageBox(NULL, debugLines.c_str(), L"Captured DIR Output Tail", MB_OK);
#endif

    std::wstring sizeLine = ExtractSizeFromTail(tail);

#ifdef MYDEBUGMESSAGES
    MessageBox(NULL, sizeLine.c_str(), L"The sizeLine", MB_OK);
#endif
    // Keep only digits
    std::wstring sizeOnly;
    for (wchar_t c : sizeLine)
        if (iswdigit(c)) sizeOnly += c;

#ifdef MYDEBUGMESSAGES
    MessageBox(NULL, sizeOnly.c_str(), L"The sizeOnly", MB_OK);
#endif

    if (bAsMB) {
        // convert 64bit sizeOnly to MB, dividing by 1048576 (= 2^20)
        uint64_t nbytes = std::stoull(sizeOnly);            // Convert string to 64-bit integer
        uint64_t nMB = (nbytes + 1048576 / 2) / 1048576;    // Divide by 1048576 with rounding (add half a MB for rounding)
        sizeOnly = std::to_wstring(nMB);                    // Convert back to string
    }

    // Return to NSIS stack
    pushstring(sizeOnly.c_str());
}

// entry point GetDirSize64: Folder size only, in bytes
extern "C" __declspec(dllexport) void __stdcall GetDirSize64(HWND hwndParent, int string_size, TCHAR* variables, stack_t** stacktop) {
    EXDLL_INIT();
    _GetDirSize(hwndParent, stacktop, false /*folder*/, false /*in bytes*/);
}

// entry point GetDirTreeSize64: Folder tree size, in bytes
extern "C" __declspec(dllexport) void __stdcall GetDirTreeSize64(HWND hwndParent, int string_size, TCHAR* variables, stack_t** stacktop) {
    EXDLL_INIT();
    _GetDirSize(hwndParent, stacktop, true /*tree*/, false /*in bytes*/);
}

// entry point GetMBDirSize64: Folder size only, in MB (divides by 1048576 = 2^20)
extern "C" __declspec(dllexport) void __stdcall GetMBDirSize64(HWND hwndParent, int string_size, TCHAR* variables, stack_t** stacktop) {
    EXDLL_INIT();
    _GetDirSize(hwndParent, stacktop, false /*folder*/, true /*in MB*/);
}

// entry point GetMBDirTreeSize64: Folder tree size, in MB (divides by 1048576 = 2^20)
extern "C" __declspec(dllexport) void __stdcall GetMBDirTreeSize64(HWND hwndParent, int string_size, TCHAR* variables, stack_t** stacktop) {
    EXDLL_INIT();
    _GetDirSize(hwndParent, stacktop, true /*tree*/, true /*in MB*/);
}

// entry point GetMBDiskFreeSpace: Get free disk space for the drive containing the specified folder, in MB (divides by 1048576 = 2^20)
extern "C" __declspec(dllexport) void __stdcall GetMBDiskFreeSpace(HWND hwndParent, int string_size, TCHAR* variables, stack_t** stacktop, extra_parameters* extra) {
    EXDLL_INIT();

#ifdef MYDEBUGMESSAGES
    MessageBox(NULL, L"Entered plugin", L"GetMBDiskFreeSpace", MB_OK);
#endif

    TCHAR path[MAX_PATH] = { 0 };
    popstringn(path, MAX_PATH); // folder path

    // Trim leading/trailing whitespace
    std::wstring wpath(path);
    const wchar_t* ws = L" \t\r\n";
    wpath.erase(0, wpath.find_first_not_of(ws));
    wpath.erase(wpath.find_last_not_of(ws) + 1);

#ifdef MYDEBUGMESSAGES
    MessageBox(NULL, wpath.c_str(), L"DIR Path", MB_OK);
#endif

    ULARGE_INTEGER freeBytes{};

    if (!GetDiskFreeSpaceExW(wpath.c_str(), &freeBytes, nullptr, nullptr)) {
        pushstring(TEXT("0"));
        return;
    }

    ULONGLONG freeMB = freeBytes.QuadPart / (1024ULL * 1024ULL);

    std::wstring result = std::to_wstring(freeMB);

#ifdef MYDEBUGMESSAGES
    MessageBox(NULL, result.c_str(), L"Free space in MB", MB_OK);
#endif

    pushstring(result.c_str());
}


