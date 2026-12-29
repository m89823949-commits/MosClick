#pragma once

#include <cstdint>
#include <string>
#include <vector>

std::wstring exeDir();
bool readFileBytes(const std::wstring& path, std::vector<uint8_t>& out);
bool readFileText(const std::wstring& path, std::string& out);
bool writeFileBytes(const std::wstring& path, const uint8_t* data, size_t len);
std::wstring findDeepSeekFile();
std::wstring findAccountsFile();
std::wstring findDataFile(const wchar_t* name);
std::wstring settingsFile();
std::wstring envVar(const wchar_t* name);
