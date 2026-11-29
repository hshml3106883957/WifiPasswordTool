#pragma once

#include <windows.h>

#include <string>
#include <vector>

namespace wifi {

constexpr wchar_t kAppVersion[] = L"1.0.0";

enum class PasswordState {
    Present,
    OpenNetwork,
    Enterprise,
    Missing,
    AccessDenied,
    Error,
};

struct Network {
    std::wstring ssid;
    std::wstring profileName;
    std::wstring password;
    std::wstring authentication;
    std::wstring encryption;
    std::wstring interfaceName;
    bool connected = false;
    PasswordState state = PasswordState::Missing;
};

struct ScanResult {
    std::vector<Network> networks;
    bool noWirelessInterface = false;
    bool accessDenied = false;
    DWORD error = ERROR_SUCCESS;
    std::wstring errorMessage;
    int interfaceCount = 0;
};

bool IsRunningAsAdmin();

std::wstring FormatWindowsError(DWORD code);

std::wstring DecodeXmlText(const std::wstring& text);

std::wstring BuildSecurityLabel(const std::wstring& authentication,
                                const std::wstring& encryption);

// Parses the XML returned by WlanGetProfile. Exposed for the unit tests.
bool ParseProfileXml(const std::wstring& xml, Network& network);

std::wstring PasswordForDisplay(const Network& network);

bool NetworkHasReadablePassword(const Network& network);

ScanResult ScanSavedNetworks();

std::wstring BuildReport(const ScanResult& result);

std::wstring BackupDirectory();

std::wstring DefaultBackupPath();

std::wstring TimestampForFile();

std::wstring TimestampedFileName();

bool EnsureDirectory(const std::wstring& path, std::wstring* error);

bool SaveUtf8File(const std::wstring& path, const std::wstring& text,
                  std::wstring* error);

}  // namespace wifi
