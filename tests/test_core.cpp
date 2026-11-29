#include "../src/wifi_core.h"

#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void Check(bool condition, const char* what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++g_failures;
    } else {
        std::printf("ok: %s\n", what);
    }
}

void CheckWide(const std::wstring& actual, const std::wstring& expected,
               const char* what) {
    const bool same = actual == expected;
    if (!same) {
        std::printf("FAIL: %s\n", what);
        std::wprintf(L"  expected: [%ls]\n  actual  : [%ls]\n",
                     expected.c_str(), actual.c_str());
        ++g_failures;
    } else {
        std::printf("ok: %s\n", what);
    }
}

std::string ReadBytes(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                              nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return {};
    }
    LARGE_INTEGER size{};
    GetFileSizeEx(file, &size);
    std::string data(static_cast<size_t>(size.QuadPart), '\0');
    DWORD read = 0;
    ReadFile(file, data.data(), static_cast<DWORD>(data.size()), &read, nullptr);
    CloseHandle(file);
    data.resize(read);
    return data;
}

bool Contains(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const std::wstring output =
        argc > 1 ? argv[1] : L"build\\core_test_output.txt";

    wifi::Network network;
    const std::wstring pskXml = LR"xml(<?xml version="1.0"?>
<WLANProfile xmlns="http://www.microsoft.com/networking/WLAN/profile/v1">
  <name>Home &amp; Office</name>
  <SSIDConfig>
    <SSID>
      <hex>486F6D652026204F6666696365</hex>
      <name>Home &amp; Office</name>
    </SSID>
  </SSIDConfig>
  <connectionType>ESS</connectionType>
  <connectionMode>auto</connectionMode>
  <MSM>
    <security>
      <authEncryption>
        <authentication>WPA2PSK</authentication>
        <encryption>AES</encryption>
        <useOneX>false</useOneX>
      </authEncryption>
      <sharedKey>
        <keyType>passPhrase</keyType>
        <protected>false</protected>
        <keyMaterial>p&amp;a&lt;ss&gt;&quot;q&quot;</keyMaterial>
      </sharedKey>
    </security>
  </MSM>
</WLANProfile>)xml";

    Check(wifi::ParseProfileXml(pskXml, network), "parse WPA2 profile");
    CheckWide(network.ssid, L"Home & Office", "decode escaped SSID");
    CheckWide(network.password, L"p&a<ss>\"q\"", "decode escaped password");
    CheckWide(network.authentication, L"WPA2PSK", "parse authentication");
    CheckWide(network.encryption, L"AES", "parse encryption");
    Check(network.state == wifi::PasswordState::Present, "password present");
    Check(wifi::NetworkHasReadablePassword(network), "readable password");

    wifi::Network openNetwork;
    const std::wstring openXml = LR"xml(<WLANProfile>
  <name>Cafe</name>
  <SSIDConfig><SSID><name>Cafe</name></SSID></SSIDConfig>
  <MSM><security>
    <authEncryption><authentication>open</authentication><encryption>none</encryption><useOneX>false</useOneX></authEncryption>
  </security></MSM>
</WLANProfile>)xml";
    Check(wifi::ParseProfileXml(openXml, openNetwork), "parse open profile");
    Check(openNetwork.state == wifi::PasswordState::OpenNetwork,
          "open network state");
    Check(wifi::PasswordForDisplay(openNetwork).find(L"无密码") !=
              std::wstring::npos,
          "open network display");

    wifi::Network enterprise;
    const std::wstring enterpriseXml = LR"xml(<WLANProfile>
  <name>Corp</name>
  <SSIDConfig><SSID><name>Corp</name></SSID></SSIDConfig>
  <MSM><security>
    <authEncryption><authentication>WPA2</authentication><encryption>AES</encryption><useOneX>true</useOneX></authEncryption>
  </security></MSM>
</WLANProfile>)xml";
    Check(wifi::ParseProfileXml(enterpriseXml, enterprise),
          "parse enterprise profile");
    Check(enterprise.state == wifi::PasswordState::Enterprise,
          "enterprise network state");

    wifi::Network emptyKey;
    const std::wstring emptyKeyXml = LR"xml(<WLANProfile>
  <name>NoKey</name>
  <SSIDConfig><SSID><name>NoKey</name></SSID></SSIDConfig>
  <MSM><security>
    <authEncryption><authentication>WPA2PSK</authentication><encryption>AES</encryption><useOneX>false</useOneX></authEncryption>
    <sharedKey><keyMaterial/></sharedKey>
  </security></MSM>
</WLANProfile>)xml";
    Check(wifi::ParseProfileXml(emptyKeyXml, emptyKey),
          "parse empty key profile");
    Check(emptyKey.state == wifi::PasswordState::Missing, "empty key state");

    wifi::Network numeric;
    const std::wstring numericXml = LR"xml(<WLANProfile>
  <name>Caf&#233; &#x4E2D;</name>
  <SSIDConfig><SSID><name>Caf&#233; &#x4E2D;</name></SSID></SSIDConfig>
  <MSM><security>
    <authEncryption><authentication>WPA3SAE</authentication><encryption>AES</encryption><useOneX>false</useOneX></authEncryption>
    <sharedKey><keyMaterial>12345678</keyMaterial></sharedKey>
  </security></MSM>
</WLANProfile>)xml";
    Check(wifi::ParseProfileXml(numericXml, numeric),
          "parse numeric entities");
    CheckWide(numeric.ssid, L"Café 中", "decode numeric XML entities");
    Check(wifi::BuildSecurityLabel(L"WPA3SAE", L"AES") ==
              L"WPA3-个人 / AES",
          "WPA3 security label");
    Check(wifi::BuildSecurityLabel(L"open", L"none") ==
              L"开放（无密码） / 无加密",
          "open security label");
    Check(wifi::DecodeXmlText(L"a&amp;b&#x20;c") == L"a&b c",
          "generic XML decoding");

    wifi::Network hidden;
    const std::wstring hiddenXml = LR"xml(<WLANProfile>
  <name>Hidden-Profile</name>
  <SSIDConfig><SSID><hex>48696464656E</hex></SSID></SSIDConfig>
  <MSM><security>
    <authEncryption><authentication>WPA2PSK</authentication><encryption>AES</encryption><useOneX>false</useOneX></authEncryption>
    <sharedKey><keyMaterial>  spaces kept  </keyMaterial></sharedKey>
  </security></MSM>
</WLANProfile>)xml";
    Check(wifi::ParseProfileXml(hiddenXml, hidden),
          "parse hidden SSID profile");
    CheckWide(hidden.ssid, L"Hidden-Profile",
              "hidden SSID falls back to profile name");
    CheckWide(hidden.password, L"  spaces kept  ",
              "password whitespace preserved");

    wifi::ScanResult reportData;
    wifi::Network reportPsk = network;
    reportPsk.interfaceName = L"Intel Wi-Fi 6 AX201";
    wifi::Network denied;
    denied.ssid = L"Hidden Network";
    denied.interfaceName = L"Intel Wi-Fi 6 AX201";
    denied.state = wifi::PasswordState::AccessDenied;
    reportData.networks = {reportPsk, denied};
    reportData.interfaceCount = 1;
    reportData.accessDenied = true;

    const std::wstring report = wifi::BuildReport(reportData);
    Check(report.find(L"WiFi 密码备份") != std::wstring::npos,
          "report header");
    Check(report.find(L"Home & Office") != std::wstring::npos,
          "report includes SSID");
    Check(report.find(L"p&a<ss>\"q\"") != std::wstring::npos,
          "report includes password");
    Check(report.find(L"需要管理员权限") != std::wstring::npos,
          "report includes permission hint");
    Check(report.find(L"可读密码 : 1") != std::wstring::npos,
          "report counts readable passwords");
    Check(report.find(L'\0') == std::wstring::npos,
          "report contains no embedded NUL characters");

    std::wstring saveError;
    const bool saved = wifi::SaveUtf8File(output, report, &saveError);
    Check(saved, "save UTF-8 report");
    if (!saved) {
        std::wprintf(L"  save error: %ls\n", saveError.c_str());
    }

    const std::string bytes = ReadBytes(output);
    Check(bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF &&
              static_cast<unsigned char>(bytes[1]) == 0xBB &&
              static_cast<unsigned char>(bytes[2]) == 0xBF,
          "report starts with UTF-8 BOM");
    Check(Contains(bytes, "WiFi "), "report file contains UTF-8 text");
    Check(Contains(bytes, "Home & Office"), "report file content");

    const std::wstring chinesePath =
        L"build\\中文目录\\WiFi密码.txt";
    std::wstring chineseError;
    Check(wifi::SaveUtf8File(chinesePath, report, &chineseError),
          "save report to Chinese path");
    Check(ReadBytes(chinesePath).size() > 3, "read Chinese path report");

    const std::wstring backupPath = wifi::DefaultBackupPath();
    const std::wstring expectedSuffix = L"WiFi密码.txt";
    Check(backupPath.size() >= expectedSuffix.size() &&
              backupPath.compare(backupPath.size() - expectedSuffix.size(),
                                 expectedSuffix.size(), expectedSuffix) == 0,
          "default backup path");

    std::printf("failures=%d\n", g_failures);
    if (g_failures == 0) {
        std::printf("ALL TESTS PASSED\n");
        return 0;
    }
    return 1;
}
