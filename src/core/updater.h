#pragma once

#include <string>

struct UpdateInfo {
    bool available = false;
    std::wstring tag;      // e.g. v1.0.4
    std::wstring version;  // e.g. 1.0.4
    std::wstring url;      // browser_download_url of MosClick-win64.zip
    std::wstring notes;
    long long size = 0;
};

std::wstring appVersion();

bool parseVersion(const std::wstring& s, int out[3]);
int compareVersions(const int a[3], const int b[3]);

// Queries the GitHub Releases API for the latest MosClick release and compares it with appVersion().
bool checkForUpdate(UpdateInfo& out, std::wstring& err);

// Downloads the release zip to destPath (atomically via a .part file).
bool downloadUpdate(const std::wstring& url, const std::wstring& destPath, long long expectSize, std::wstring& err);

// Extracts MosClick-win64.zip into destDir (recreates it). Fails if MosClick.exe is missing.
bool extractUpdate(const std::wstring& zipPath, const std::wstring& destDir, std::wstring& err);

// Writes apply_update.cmd into updateDir and launches it hidden. The script waits for process `pid`
// to exit (pid == 0 skips waiting), replaces MosClick.exe / WebView2Loader.dll in installDir from
// pkgDir (never touches data\, accounts or settings), restarts the app when `restart` is true and
// deletes itself.
bool launchUpdateInstaller(const std::wstring& updateDir, const std::wstring& pkgDir, const std::wstring& installDir,
                           unsigned long pid, bool restart, std::wstring& err);

// %LOCALAPPDATA%\MosClick\update (fallback: <exe dir>\update)
std::wstring updateRootDir();
