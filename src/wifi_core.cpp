#include "wifi_core.h"

#include <wlanapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#ifndef WLAN_PROFILE_GET_PLAINTEXT_KEY
#define WLAN_PROFILE_GET_PLAINTEXT_KEY 0x00000004
#endif

namespace wifi {
namespace {

std::wstring Trim(const std::wstring& text) {
    size_t first = 0;
    while (first < text.size() && iswspace(text[first])) {
        ++first;
    }
    size_t last = text.size();
    while (last > first && iswspace(text[last - 1])) {
        --last;
    }
    return text.substr(first, last - first);
}

bool EqualsIgnoreCase(const std::wstring& left, const wchar_t* right) {
    return CompareStringOrdinal(left.c_str(), static_cast<int>(left.size()), right,
                                -1, TRUE) == CSTR_EQUAL;
}


void AppendCodePoint(std::wstring& out, unsigned long codePoint) {
    if (codePoint == 0 || codePoint > 0x10FFFF ||
        (codePoint >= 0xD800 && codePoint <= 0xDFFF)) {
        out.push_back(0xFFFD);
    } else if (codePoint <= 0xFFFF) {
        out.push_back(static_cast<wchar_t>(codePoint));
    } else {
        codePoint -= 0x10000;
        out.push_back(static_cast<wchar_t>(0xD800 + (codePoint >> 10)));
        out.push_back(static_cast<wchar_t>(0xDC00 + (codePoint & 0x3FF)));
    }
}

// WLAN profile XML uses the usual five XML entities and numeric references.
std::wstring DecodeXmlTextImpl(const std::wstring& text) {
    std::wstring out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != L'&') {
            out.push_back(text[i]);
            continue;
        }
        const size_t end = text.find(L';', i + 1);
        if (end == std::wstring::npos || end - i > 12) {
            out.push_back(L'&');
            continue;
        }
        const std::wstring entity = text.substr(i + 1, end - i - 1);
        if (entity == L"amp") {
            out.push_back(L'&');
        } else if (entity == L"lt") {
            out.push_back(L'<');
        } else if (entity == L"gt") {
            out.push_back(L'>');
        } else if (entity == L"quot") {
            out.push_back(L'"');
        } else if (entity == L"apos") {
            out.push_back(L'\'');
        } else if (entity.size() > 1 && entity[0] == L'#') {
            wchar_t* parseEnd = nullptr;
            unsigned long value = 0;
            if (entity[1] == L'x' || entity[1] == L'X') {
                value = wcstoul(entity.c_str() + 2, &parseEnd, 16);
            } else {
                value = wcstoul(entity.c_str() + 1, &parseEnd, 10);
            }
            if (parseEnd != nullptr && *parseEnd == L'\0') {
                AppendCodePoint(out, value);
            } else {
                out.append(text, i, end - i + 1);
            }
        } else {
            out.append(text, i, end - i + 1);
        }
        i = end;
    }
    return out;
}

// Finds the first element named `tag`; attributes on the opening tag are allowed.
bool FindTagValue(const std::wstring& xml, const wchar_t* tag, std::wstring& value) {
    const std::wstring open = std::wstring(L"<") + tag;
    size_t position = 0;
    while ((position = xml.find(open, position)) != std::wstring::npos) {
        const size_t afterName = position + open.size();
        if (afterName < xml.size() && xml[afterName] != L'>' &&
            xml[afterName] != L'/' && !iswspace(xml[afterName])) {
            position = afterName;
            continue;
        }
        const size_t closeBracket = xml.find(L'>', afterName);
        if (closeBracket == std::wstring::npos) {
            return false;
        }
        size_t selfCloseCheck = closeBracket;
        while (selfCloseCheck > afterName &&
               iswspace(xml[selfCloseCheck - 1])) {
            --selfCloseCheck;
        }
        if (selfCloseCheck > position &&
            xml[selfCloseCheck - 1] == L'/') {
            value.clear();
            return true;
        }
        const std::wstring close = std::wstring(L"</") + tag + L">";
        const size_t closePosition = xml.find(close, closeBracket + 1);
        if (closePosition == std::wstring::npos) {
            return false;
        }
        value = DecodeXmlTextImpl(
            xml.substr(closeBracket + 1, closePosition - closeBracket - 1));
        return true;
    }
    return false;
}

std::wstring FormatTimestamp() {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    wchar_t buffer[64]{};
    swprintf(buffer, std::size(buffer), L"%04u-%02u-%02u %02u:%02u:%02u",
             t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return buffer;
}

std::wstring ComputerName() {
    wchar_t buffer[256]{};
    DWORD size = static_cast<DWORD>(std::size(buffer));
    if (!GetComputerNameW(buffer, &size)) {
        return L"未知";
    }
    return std::wstring(buffer);
}

std::wstring UserName() {
    wchar_t buffer[256]{};
    DWORD size = static_cast<DWORD>(std::size(buffer));
    if (!GetUserNameW(buffer, &size)) {
        return L"未知";
    }
    return std::wstring(buffer);
}

std::wstring ModulePath() {
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(),
                                            static_cast<DWORD>(buffer.size()));
    buffer.resize(length);
    return buffer;
}

std::wstring SanitizeForReport(const std::wstring& text) {
    std::wstring out = text;
    for (wchar_t& ch : out) {
        if (ch == L'\r' || ch == L'\n' || ch == L'\t') {
            ch = L' ';
        }
    }
    return out;
}

std::string WideToUtf8(const std::wstring& text) {
    if (text.empty()) {
        return {};
    }
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                                         text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    if (size <= 0) {
        return {};
    }
    std::string result(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                        static_cast<int>(text.size()), result.data(), size,
                        nullptr, nullptr);
    return result;
}

std::wstring SecurityForReport(const Network& network) {
    if (!network.authentication.empty()) {
        return BuildSecurityLabel(network.authentication, network.encryption);
    }
    if (network.state == PasswordState::AccessDenied) {
        return L"需要管理员权限";
    }
    return L"未知";
}

bool IsEnterpriseAuthentication(const std::wstring& auth) {
    return EqualsIgnoreCase(auth, L"WPA") || EqualsIgnoreCase(auth, L"WPA2") ||
           EqualsIgnoreCase(auth, L"WPA3") ||
           auth.find(L"EAP") != std::wstring::npos ||
           auth.find(L"802.1X") != std::wstring::npos;
}

}  // namespace

bool IsRunningAsAdmin() {
    BOOL isAdmin = FALSE;
    SID_IDENTIFIER_AUTHORITY authority = SECURITY_NT_AUTHORITY;
    PSID administrators = nullptr;
    if (AllocateAndInitializeSid(
            &authority, 2, SECURITY_BUILTIN_DOMAIN_RID,
            DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &administrators)) {
        CheckTokenMembership(nullptr, administrators, &isAdmin);
        FreeSid(administrators);
    }
    return isAdmin != FALSE;
}

std::wstring FormatWindowsError(DWORD code) {
    LPWSTR message = nullptr;
    DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                  FORMAT_MESSAGE_IGNORE_INSERTS;
    DWORD length = FormatMessageW(
        flags, nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<LPWSTR>(&message), 0, nullptr);

    if (length == 0) {
        HMODULE wlanModule = LoadLibraryExW(
            L"wlanapi.dll", nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        if (wlanModule != nullptr) {
            length = FormatMessageW(
                FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_HMODULE |
                    FORMAT_MESSAGE_IGNORE_INSERTS,
                wlanModule, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                reinterpret_cast<LPWSTR>(&message), 0, nullptr);
            FreeLibrary(wlanModule);
        }
    }

    std::wstring result;
    if (length != 0 && message != nullptr) {
        result.assign(message, length);
        while (!result.empty() &&
               (result.back() == L'\r' || result.back() == L'\n' ||
                result.back() == L' ' || result.back() == L'\t')) {
            result.pop_back();
        }
    }
    if (message != nullptr) {
        LocalFree(message);
    }
    if (result.empty()) {
        wchar_t fallback[96]{};
        swprintf(fallback, std::size(fallback),
                 L"错误码 %lu（0x%08lX）", code, code);
        result = fallback;
    }
    return result;
}

std::wstring DecodeXmlText(const std::wstring& text) {
    return DecodeXmlTextImpl(text);
}

std::wstring BuildSecurityLabel(const std::wstring& authentication,
                                const std::wstring& encryption) {
    const std::wstring auth = Trim(authentication);
    std::wstring authLabel;
    if (EqualsIgnoreCase(auth, L"open")) {
        authLabel = L"开放";
    } else if (EqualsIgnoreCase(auth, L"shared")) {
        authLabel = L"共享密钥";
    } else if (EqualsIgnoreCase(auth, L"WPA")) {
        authLabel = L"WPA-企业";
    } else if (EqualsIgnoreCase(auth, L"WPAPSK")) {
        authLabel = L"WPA-个人";
    } else if (EqualsIgnoreCase(auth, L"WPA2")) {
        authLabel = L"WPA2-企业";
    } else if (EqualsIgnoreCase(auth, L"WPA2PSK")) {
        authLabel = L"WPA2-个人";
    } else if (EqualsIgnoreCase(auth, L"WPA3")) {
        authLabel = L"WPA3-企业";
    } else if (EqualsIgnoreCase(auth, L"WPA3SAE")) {
        authLabel = L"WPA3-个人";
    } else if (EqualsIgnoreCase(auth, L"OWE")) {
        authLabel = L"增强开放";
    } else if (auth.empty()) {
        authLabel = L"未知";
    } else {
        authLabel = auth;
    }

    const std::wstring enc = Trim(encryption);
    std::wstring encLabel;
    if (enc.empty() || EqualsIgnoreCase(enc, L"none")) {
        encLabel = L"无加密";
    } else if (EqualsIgnoreCase(enc, L"WEP")) {
        encLabel = L"WEP";
    } else if (EqualsIgnoreCase(enc, L"TKIP")) {
        encLabel = L"TKIP";
    } else if (EqualsIgnoreCase(enc, L"AES")) {
        encLabel = L"AES";
    } else if (EqualsIgnoreCase(enc, L"GCMP")) {
        encLabel = L"GCMP";
    } else if (EqualsIgnoreCase(enc, L"GCMP256")) {
        encLabel = L"GCMP-256";
    } else {
        encLabel = enc;
    }

    if (EqualsIgnoreCase(auth, L"open") || EqualsIgnoreCase(auth, L"OWE")) {
        return authLabel + L"（无密码） / " + encLabel;
    }
    return authLabel + L" / " + encLabel;
}

bool ParseProfileXml(const std::wstring& xml, Network& network) {
    if (xml.empty()) {
        return false;
    }

    std::wstring profileName;
    std::wstring ssid;
    std::wstring ssidBlock;
    std::wstring authentication;
    std::wstring encryption;
    std::wstring keyMaterial;
    std::wstring useOneX;

    FindTagValue(xml, L"name", profileName);
    if (FindTagValue(xml, L"SSID", ssidBlock)) {
        std::wstring ssidName;
        if (FindTagValue(ssidBlock, L"name", ssidName)) {
            ssid = ssidName;
        }
    }
    FindTagValue(xml, L"authentication", authentication);
    FindTagValue(xml, L"encryption", encryption);
    const bool hasKey = FindTagValue(xml, L"keyMaterial", keyMaterial);
    FindTagValue(xml, L"useOneX", useOneX);

    if (!ssid.empty()) {
        network.ssid = ssid;
    } else if (!profileName.empty()) {
        network.ssid = profileName;
    }
    if (!profileName.empty()) {
        network.profileName = profileName;
    }
    network.authentication = Trim(authentication);
    network.encryption = Trim(encryption);
    network.password.clear();

    if (hasKey && !keyMaterial.empty()) {
        network.password = keyMaterial;
        network.state = PasswordState::Present;
    } else if (EqualsIgnoreCase(network.authentication, L"open") ||
               EqualsIgnoreCase(network.authentication, L"OWE")) {
        network.state = PasswordState::OpenNetwork;
    } else if (EqualsIgnoreCase(useOneX, L"true") ||
               IsEnterpriseAuthentication(network.authentication)) {
        network.state = PasswordState::Enterprise;
    } else {
        network.state = PasswordState::Missing;
    }
    return !network.ssid.empty();
}

std::wstring PasswordForDisplay(const Network& network) {
    switch (network.state) {
        case PasswordState::Present:
            return network.password;
        case PasswordState::OpenNetwork:
            return L"（开放网络，无密码）";
        case PasswordState::Enterprise:
            return L"（企业认证，无保存密码）";
        case PasswordState::Missing:
            return L"（未保存密码）";
        case PasswordState::AccessDenied:
            return L"需要管理员权限";
        case PasswordState::Error:
            return L"读取失败";
    }
    return L"未知";
}

bool NetworkHasReadablePassword(const Network& network) {
    return network.state == PasswordState::Present;
}

ScanResult ScanSavedNetworks() {
    ScanResult result;
    HANDLE client = nullptr;
    DWORD negotiatedVersion = 0;
    DWORD status = WlanOpenHandle(2, nullptr, &negotiatedVersion, &client);
    if (status != ERROR_SUCCESS) {
        result.error = status;
        result.errorMessage =
            L"无法连接 WLAN 服务：" + FormatWindowsError(status);
        if (status == ERROR_SERVICE_NOT_ACTIVE) {
            result.errorMessage +=
                L"\n请确认“WLAN AutoConfig”服务已启动，并已安装无线网卡驱动。";
        }
        return result;
    }

    PWLAN_INTERFACE_INFO_LIST interfaces = nullptr;
    status = WlanEnumInterfaces(client, nullptr, &interfaces);
    if (status != ERROR_SUCCESS) {
        result.error = status;
        result.errorMessage =
            L"无法枚举无线网卡：" + FormatWindowsError(status);
        WlanCloseHandle(client, nullptr);
        return result;
    }

    result.interfaceCount = static_cast<int>(interfaces->dwNumberOfItems);
    result.noWirelessInterface = interfaces->dwNumberOfItems == 0;

    for (DWORD i = 0; i < interfaces->dwNumberOfItems; ++i) {
        const WLAN_INTERFACE_INFO& info = interfaces->InterfaceInfo[i];
        std::wstring interfaceName = info.strInterfaceDescription;
        const bool connected = info.isState == wlan_interface_state_connected;
        if (connected) {
            interfaceName += L"（已连接）";
        }

        PWLAN_PROFILE_INFO_LIST profiles = nullptr;
        const DWORD listStatus =
            WlanGetProfileList(client, &info.InterfaceGuid, nullptr, &profiles);
        if (listStatus != ERROR_SUCCESS) {
            if (result.errorMessage.empty()) {
                result.errorMessage = L"无法读取网络配置列表：" +
                                      FormatWindowsError(listStatus);
            }
            continue;
        }

        for (DWORD j = 0; j < profiles->dwNumberOfItems; ++j) {
            const WLAN_PROFILE_INFO& profile = profiles->ProfileInfo[j];
            Network network;
            network.ssid = profile.strProfileName;
            network.profileName = profile.strProfileName;
            network.interfaceName = interfaceName;
            network.connected = connected;

            LPWSTR profileXml = nullptr;
            DWORD flags = WLAN_PROFILE_GET_PLAINTEXT_KEY;
            DWORD grantedAccess = 0;
            DWORD readStatus = WlanGetProfile(
                client, &info.InterfaceGuid, profile.strProfileName, nullptr,
                &profileXml, &flags, &grantedAccess);

            if (readStatus == ERROR_ACCESS_DENIED) {
                result.accessDenied = true;
                if (profileXml != nullptr) {
                    WlanFreeMemory(profileXml);
                    profileXml = nullptr;
                }
                // Retry without asking for the plaintext key so the remaining
                // profile metadata can still be shown.
                flags = 0;
                grantedAccess = 0;
                const DWORD metadataStatus = WlanGetProfile(
                    client, &info.InterfaceGuid, profile.strProfileName, nullptr,
                    &profileXml, &flags, &grantedAccess);
                if (metadataStatus == ERROR_SUCCESS && profileXml != nullptr) {
                    ParseProfileXml(profileXml, network);
                }
                network.password.clear();
                network.state = PasswordState::AccessDenied;
            } else if (readStatus == ERROR_SUCCESS && profileXml != nullptr) {
                if (!ParseProfileXml(profileXml, network)) {
                    network.state = PasswordState::Error;
                }
            } else {
                network.password.clear();
                network.state = PasswordState::Error;
                if (result.errorMessage.empty()) {
                    result.errorMessage = L"读取配置“" +
                                          std::wstring(profile.strProfileName) +
                                          L"”失败：" +
                                          FormatWindowsError(readStatus);
                }
            }

            if (profileXml != nullptr) {
                WlanFreeMemory(profileXml);
            }
            if (network.ssid.empty()) {
                network.ssid = profile.strProfileName;
            }
            result.networks.push_back(std::move(network));
        }
        WlanFreeMemory(profiles);
    }

    WlanFreeMemory(interfaces);
    WlanCloseHandle(client, nullptr);

    std::stable_sort(result.networks.begin(), result.networks.end(),
                     [](const Network& left, const Network& right) {
                         int compare = CompareStringOrdinal(
                             left.ssid.c_str(), -1, right.ssid.c_str(), -1, TRUE);
                         if (compare == CSTR_LESS_THAN) {
                             return true;
                         }
                         if (compare == CSTR_GREATER_THAN) {
                             return false;
                         }
                         compare = CompareStringOrdinal(
                             left.interfaceName.c_str(), -1,
                             right.interfaceName.c_str(), -1, TRUE);
                         return compare == CSTR_LESS_THAN;
                     });
    return result;
}

std::wstring BuildReport(const ScanResult& result) {
    std::wostringstream out;
    out << L"============================================================\r\n";
    out << L"  WiFi 密码备份\r\n";
    out << L"============================================================\r\n";
    out << L"生成时间 : " << FormatTimestamp() << L"\r\n";
    out << L"计算机名 : " << ComputerName() << L"\r\n";
    out << L"当前用户 : " << UserName() << L"\r\n";
    out << L"运行权限 : " << (IsRunningAsAdmin() ? L"管理员" : L"普通用户")
        << L"\r\n";
    out << L"网络数量 : " << result.networks.size() << L"\r\n";

    size_t readable = 0;
    for (const Network& network : result.networks) {
        if (NetworkHasReadablePassword(network)) {
            ++readable;
        }
    }
    out << L"可读密码 : " << readable << L"\r\n";
    if (!result.errorMessage.empty()) {
        out << L"扫描提示 : " << SanitizeForReport(result.errorMessage) << L"\r\n";
    }
    if (result.noWirelessInterface) {
        out << L"无线网卡 : 未检测到无线网卡或无线网卡已被禁用\r\n";
    } else {
        out << L"无线网卡 : " << result.interfaceCount << L" 个\r\n";
    }
    if (result.accessDenied) {
        out << L"权限提示 : 部分密码需要管理员权限才能读取，请以管理员身份运行本工具。\r\n";
    }
    out << L"\r\n";

    if (result.networks.empty()) {
        out << L"没有找到已保存的无线网络配置。\r\n";
    }

    for (size_t i = 0; i < result.networks.size(); ++i) {
        const Network& network = result.networks[i];
        wchar_t index[16]{};
        swprintf(index, std::size(index), L"%u",
                 static_cast<unsigned>(i + 1));
        out << L"[" << index << L"] " << SanitizeForReport(network.ssid)
            << L"\r\n";
        out << L"    密码     : "
            << SanitizeForReport(PasswordForDisplay(network)) << L"\r\n";
        out << L"    安全类型 : " << SecurityForReport(network) << L"\r\n";
        out << L"    无线网卡 : "
            << SanitizeForReport(network.interfaceName) << L"\r\n";
        if (!network.profileName.empty() &&
            network.profileName != network.ssid) {
            out << L"    配置文件 : "
                << SanitizeForReport(network.profileName) << L"\r\n";
        }
        out << L"\r\n";
    }

    out << L"------------------------------------------------------------\r\n";
    out << L"安全提示：此文件包含明文 WiFi 密码，仅供本人设备备份使用。\r\n";
    out << L"请保存在私人目录，使用后及时删除，切勿上传网盘或发送给他人。\r\n";
    out << L"工具版本：WiFi 密码查看器 " << kAppVersion << L"\r\n";
    return out.str();
}

std::wstring BackupDirectory() {
    // Optional override for portable use and automated testing.
    std::wstring overridePath(32768, L'\0');
    const DWORD overrideLength = GetEnvironmentVariableW(
        L"WIFIPASSWORDTOOL_BACKUP_DIR", overridePath.data(),
        static_cast<DWORD>(overridePath.size()));
    if (overrideLength > 0 && overrideLength < overridePath.size()) {
        overridePath.resize(overrideLength);
        return overridePath;
    }

    std::wstring documents;
    PWSTR knownFolder = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_DEFAULT,
                                       nullptr, &knownFolder)) &&
        knownFolder != nullptr) {
        documents = knownFolder;
        CoTaskMemFree(knownFolder);
    }
    if (documents.empty()) {
        wchar_t profile[MAX_PATH]{};
        const DWORD length =
            GetEnvironmentVariableW(L"USERPROFILE", profile, MAX_PATH);
        if (length > 0 && length < MAX_PATH) {
            documents = std::wstring(profile, length) + L"\\Documents";
        }
    }
    if (documents.empty()) {
        const std::wstring module = ModulePath();
        const size_t slash = module.find_last_of(L"\\/");
        if (slash != std::wstring::npos) {
            documents = module.substr(0, slash);
        } else {
            documents = L".";
        }
    }
    if (!documents.empty() && documents.back() != L'\\' &&
        documents.back() != L'/') {
        documents += L"\\";
    }
    return documents + L"WifiPasswordTool";
}

std::wstring DefaultBackupPath() {
    return BackupDirectory() + L"\\WiFi密码.txt";
}

std::wstring TimestampForFile() {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    wchar_t buffer[32]{};
    swprintf(buffer, std::size(buffer), L"%04u%02u%02u_%02u%02u%02u",
             t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return buffer;
}

std::wstring TimestampedFileName() {
    return L"WiFi密码_" + TimestampForFile() + L".txt";
}

bool EnsureDirectory(const std::wstring& path, std::wstring* error) {
    if (path.empty()) {
        if (error != nullptr) {
            *error = L"目录路径为空";
        }
        return false;
    }
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES) {
        if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            return true;
        }
        if (error != nullptr) {
            *error = L"同名文件已存在，无法创建目录：" + path;
        }
        return false;
    }

    const size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos && slash > 2) {
        const std::wstring parent = path.substr(0, slash);
        if (!EnsureDirectory(parent, error)) {
            return false;
        }
    }

    if (CreateDirectoryW(path.c_str(), nullptr)) {
        return true;
    }
    const DWORD status = GetLastError();
    if (status == ERROR_ALREADY_EXISTS) {
        return true;
    }
    if (error != nullptr) {
        *error = L"无法创建目录：" + path + L"\n" + FormatWindowsError(status);
    }
    return false;
}

bool SaveUtf8File(const std::wstring& path, const std::wstring& text,
                  std::wstring* error) {
    if (path.empty()) {
        if (error != nullptr) {
            *error = L"保存路径为空";
        }
        return false;
    }
    const size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        if (!EnsureDirectory(path.substr(0, slash), error)) {
            return false;
        }
    }

    std::string bytes("\xEF\xBB\xBF", 3);
    const std::string body = WideToUtf8(text);
    if (!text.empty() && body.empty()) {
        if (error != nullptr) {
            *error = L"文本编码转换失败";
        }
        return false;
    }
    bytes += body;

    const std::wstring temporary = path + L".tmp";
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (error != nullptr) {
            *error = L"无法写入文件：" + temporary + L"\n" +
                     FormatWindowsError(GetLastError());
        }
        return false;
    }

    bool ok = true;
    size_t writtenTotal = 0;
    while (writtenTotal < bytes.size()) {
        const DWORD chunk = static_cast<DWORD>(std::min<size_t>(
            bytes.size() - writtenTotal, 1u << 20));
        DWORD written = 0;
        if (!WriteFile(file, bytes.data() + writtenTotal, chunk, &written,
                       nullptr) ||
            written == 0) {
            ok = false;
            break;
        }
        writtenTotal += written;
    }
    if (ok && !FlushFileBuffers(file)) {
        ok = false;
    }
    const DWORD writeError = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);

    if (!ok) {
        DeleteFileW(temporary.c_str());
        if (error != nullptr) {
            *error = L"写入文件失败：" + FormatWindowsError(writeError);
        }
        return false;
    }

    if (!MoveFileExW(temporary.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD moveError = GetLastError();
        DeleteFileW(temporary.c_str());
        if (error != nullptr) {
            *error = L"无法写入目标文件：" + path + L"\n" +
                     FormatWindowsError(moveError);
        }
        return false;
    }
    return true;
}

}  // namespace wifi
