#pragma once

#include <string>

// Windows DPAPI helpers: secrets are encrypted for the current Windows user only,
// so another user or a copied file cannot be read without that user's logon.
bool dpapiProtect(const std::string& plain, std::string& outB64);
bool dpapiUnprotect(const std::string& b64, std::string& out);

std::string b64Encode(const std::string& in);
bool b64Decode(const std::string& in, std::string& out);

// Local key store: data/keys.dat (DPAPI-encrypted JSON {"name":"value"}).
// A plaintext data/keys.json is migrated into keys.dat on first read.
std::string getSecretKey(const std::string& name);
bool setSecretKey(const std::string& name, const std::string& value);
std::string speechApiKey();
