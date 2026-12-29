#pragma once

#include <string>

// Current executable full path (with .exe).
std::wstring autostartExePath();

// True when HKCU\...\Run has a MosClick value pointing to this executable.
bool isAutostartEnabled();

// Adds/removes the HKCU Run entry "MosClick".
bool setAutostart(bool on);

// Registers autostart if missing or pointing to another location; returns true if the entry is in place.
bool ensureAutostartRegistered();
