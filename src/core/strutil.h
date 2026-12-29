#pragma once

#include <cstdint>
#include <string>
#include <vector>

std::wstring u8toW(const std::string& s);
std::string wtoU8(const std::wstring& s);

std::wstring trimW(const std::wstring& s);
std::wstring lowerAscii(std::wstring s);
bool startsWith(const std::wstring& s, const std::wstring& prefix);
bool endsWith(const std::wstring& s, const std::wstring& suffix);
bool equalsNoCase(const std::wstring& a, const std::wstring& b);
bool containsNoCase(const std::wstring& hay, const std::wstring& needle);

std::wstring collapseSpaces(const std::wstring& s);
std::vector<std::wstring> splitWs(const std::wstring& s);
std::vector<std::wstring> splitChar(const std::wstring& s, wchar_t sep);

std::string replaceAll(std::string s, const std::string& from, const std::string& to);
std::wstring replaceAllW(std::wstring s, const std::wstring& from, const std::wstring& to);

std::string formEncode(const std::wstring& s, const wchar_t* extraSafe = L"");
std::string base64urlNoPad(const uint8_t* data, size_t len);
std::wstring decodeEntitiesW(const std::wstring& s);
std::wstring htmlToWide(const std::string& utf8);
std::wstring utf8ToW(const std::string& s);
int utf8Length(const std::wstring& s);
