#include "log.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

#include "core.h"

namespace voicevox {
namespace {

// Past this size the log is moved to voicevox-sapi.log.1 and a new one is started, so a browser
// that reads aloud all day cannot fill the disk. Two generations are plenty for a bug report.
constexpr long long kMaxLogBytes = 1024 * 1024;

void RotateIfLarge(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA info = {};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)) return;
    const long long size = ((long long)info.nFileSizeHigh << 32) | info.nFileSizeLow;
    if (size < kMaxLogBytes) return;
    // Several processes may race here; whichever rename wins, the others just append to the
    // fresh file it leaves behind.
    MoveFileExW(path.c_str(), (path + L".1").c_str(), MOVEFILE_REPLACE_EXISTING);
}

}  // namespace

void Log(const wchar_t* format, ...) {
    wchar_t message[1024] = {};
    va_list args;
    va_start(args, format);
    _vsnwprintf_s(message, _countof(message), _TRUNCATE, format, args);
    va_end(args);

    SYSTEMTIME now = {};
    GetLocalTime(&now);

    // logs\ rather than the data directory itself: the installer makes the data directory
    // read-only for standard users (it holds the DLLs the engine loads), and grants them write
    // access to this one subdirectory so a non-admin browser can still leave a trace.
    const std::wstring dir = Core::LogDir();
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring path = dir + L"\\voicevox-sapi.log";
    RotateIfLarge(path);

    // Fixed buffers: this also runs in handlers for a failed allocation.
    wchar_t line[1200] = {};
    _snwprintf_s(line, _countof(line), _TRUNCATE, L"%04u-%02u-%02u %02u:%02u:%02u  %lu  %s\r\n",
                 now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond,
                 GetCurrentProcessId(), message);
    char bytes[3 + 3 * _countof(line)] = {'\xEF', '\xBB', '\xBF'};
    const int length = WideCharToMultiByte(CP_UTF8, 0, line, (int)wcslen(line), bytes + 3,
                                           (int)sizeof(bytes) - 3, nullptr, nullptr);
    if (length <= 0) return;

    // The engine, every browser and the installer write this one file. The C runtime opens a log
    // for one writer at a time, so whoever came second lost the line. With append access only, the
    // system places each WriteFile at the end of the file, whole, whoever else is writing.
    // Sharing deletion keeps a rotation in another process working while this handle is open.
    HANDLE file = CreateFileW(path.c_str(), FILE_APPEND_DATA | SYNCHRONIZE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    // The byte order mark goes in front of the first line only; Notepad and PowerShell look for it.
    const int skip = GetLastError() == ERROR_ALREADY_EXISTS ? 3 : 0;
    DWORD written = 0;
    WriteFile(file, bytes + skip, (DWORD)(length + 3 - skip), &written, nullptr);
    CloseHandle(file);
}
}  // namespace voicevox
