#include "pch.h"
#include "TestRunner.h"
#include "Core/RelayProtocol.h"

using namespace xbv::core;

TEST_CASE("RelayProtocol", "normalizes relay URLs and splits host/port/basePath") {
    CHECK_EQ(NormalizeRelayUrl(""), std::string(""));
    CHECK_EQ(NormalizeRelayUrl("   \t\r\n  "), std::string(""));
    CHECK_EQ(NormalizeRelayUrl("10.0.0.42:8766"), std::string("http://10.0.0.42:8766"));
    CHECK_EQ(NormalizeRelayUrl("  http://10.0.0.42:8766///  "), std::string("http://10.0.0.42:8766"));
    CHECK_EQ(NormalizeRelayUrl("https://relay.local:9000/base/"), std::string("https://relay.local:9000/base"));

    std::string host, base;
    uint16_t port = 0;
    CHECK_TRUE(SplitHttpUrl("http://10.0.0.42:8766", host, port, base));
    CHECK_EQ(host, std::string("10.0.0.42"));
    CHECK_EQ(port, static_cast<uint16_t>(8766));
    CHECK_EQ(base, std::string(""));

    CHECK_TRUE(SplitHttpUrl("http://my-pc.local/api/v1/", host, port, base));
    CHECK_EQ(host, std::string("my-pc.local"));
    CHECK_EQ(port, static_cast<uint16_t>(80));
    CHECK_EQ(base, std::string("/api/v1"));

    CHECK_TRUE(SplitHttpUrl("https://companion.local/relay", host, port, base));
    CHECK_EQ(host, std::string("companion.local"));
    CHECK_EQ(port, static_cast<uint16_t>(443));
    CHECK_EQ(base, std::string("/relay"));

    CHECK_FALSE(SplitHttpUrl("ftp://10.0.0.1:8766", host, port, base));
    CHECK_FALSE(SplitHttpUrl("http://:8766", host, port, base));
    CHECK_FALSE(SplitHttpUrl("http://10.0.0.1:0", host, port, base));
    CHECK_FALSE(SplitHttpUrl("http://10.0.0.1:99999", host, port, base));
    CHECK_FALSE(SplitHttpUrl("http://10.0.0.1:abc", host, port, base));
}

TEST_CASE("RelayProtocol", "DisplayLabel prefers hostName, falls back to URL host, then raw URL") {
    RelayInfo info;
    CHECK_EQ(info.DisplayLabel(), std::string(""));

    info.relayUrl = "http://10.0.0.42:8766";
    CHECK_EQ(info.DisplayLabel(), std::string("10.0.0.42"));

    info.hostName = "Marcelo-PC";
    CHECK_EQ(info.DisplayLabel(), std::string("Marcelo-PC"));

    RelayInfo badUrl;
    badUrl.relayUrl = "not-a-url";
    CHECK_EQ(badUrl.DisplayLabel(), std::string("not-a-url"));
}

TEST_CASE("RelayProtocol", "builds discover packet and parses relay offers & ping responses") {
    const std::string pkt = BuildDiscoverPacket(8765, "0.9.3.28");
    CHECK_STR_CONTAINS(pkt, "\"type\":\"xbv-discover\"");
    CHECK_STR_CONTAINS(pkt, "\"xboxPort\":8765");
    CHECK_STR_CONTAINS(pkt, "\"version\":\"0.9.3.28\"");

    RelayInfo offer;
    CHECK_TRUE(ParseRelayOfferJson(
        R"({"type":"xbv-relay-offer","relayUrl":"10.0.0.42:8766/","token":"abc123","hostName":"Marcelo-PC","platform":"desktop","version":"3.0.0","xboxIp":"10.0.0.98"})",
        offer));
    CHECK_TRUE(offer.connected);
    CHECK_EQ(offer.relayUrl, std::string("http://10.0.0.42:8766"));
    CHECK_EQ(offer.token, std::string("abc123"));
    CHECK_EQ(offer.hostName, std::string("Marcelo-PC"));
    CHECK_EQ(offer.platform, std::string("desktop"));
    CHECK_EQ(offer.version, std::string("3.0.0"));
    CHECK_EQ(offer.xboxIp, std::string("10.0.0.98"));

    // Rejects wrong type, missing fields, or invalid JSON
    RelayInfo bad;
    CHECK_FALSE(ParseRelayOfferJson("not json", bad));
    CHECK_FALSE(ParseRelayOfferJson("[]", bad));
    CHECK_FALSE(ParseRelayOfferJson(R"({"type":"other","relayUrl":"http://10.0.0.1:8766","token":"t"})", bad));
    CHECK_FALSE(ParseRelayOfferJson(R"({"relayUrl":"","token":"t"})", bad));
    CHECK_FALSE(ParseRelayOfferJson(R"({"relayUrl":"http://10.0.0.1:8766","token":""})", bad));

    // Push registration payload without "type" is accepted
    RelayInfo pushOffer;
    CHECK_TRUE(ParseRelayOfferJson(R"({"relayUrl":"http://10.0.0.50:8766","token":"tok99","hostName":"Pixel 9","platform":"android"})", pushOffer));
    CHECK_EQ(pushOffer.hostName, std::string("Pixel 9"));
    CHECK_EQ(pushOffer.platform, std::string("android"));

    // Ping response
    CHECK_TRUE(ParsePingResponseJson(
        R"({"ok":true,"xboxConnected":true,"hostName":"Marcelo-PC-2","platform":"desktop","version":"3.0.1","xboxIp":"10.0.0.98"})",
        pushOffer));
    CHECK_EQ(pushOffer.hostName, std::string("Marcelo-PC-2"));
    CHECK_EQ(pushOffer.version, std::string("3.0.1"));

    CHECK_FALSE(ParsePingResponseJson(R"({"ok":false,"xboxConnected":true})", pushOffer));
    CHECK_FALSE(ParsePingResponseJson(R"({"ok":true,"xboxConnected":false})", pushOffer));
    CHECK_FALSE(ParsePingResponseJson("invalid", pushOffer));
}

TEST_CASE("RelayProtocol", "parses WDP install state across pending, success, failure and non-JSON statuses") {
    const auto pend = ParseWdpInstallState(204, "");
    CHECK_FALSE(pend.done);
    CHECK_TRUE(pend.pending);

    const auto pendEmpty200 = ParseWdpInstallState(200, "");
    CHECK_FALSE(pendEmpty200.done);
    CHECK_TRUE(pendEmpty200.pending);

    const auto okJson = ParseWdpInstallState(200, R"({"Code":0,"CodeText":"Success","Reason":"","Success":true})");
    CHECK_TRUE(okJson.done);
    CHECK_TRUE(okJson.ok);
    CHECK_EQ(okJson.code, 0);

    const auto failJson = ParseWdpInstallState(
        500, R"({"Code":-2147009285,"CodeText":"0x80073CFB","Reason":"Package already installed","Success":false})");
    CHECK_TRUE(failJson.done);
    CHECK_FALSE(failJson.ok);
    CHECK_EQ(failJson.code, -2147009285);
    CHECK_STR_CONTAINS(failJson.reason, "Package already installed");

    const auto failCodeText = ParseWdpInstallState(500, R"({"Code":-2147024891,"CodeText":"Access denied","Success":false})");
    CHECK_TRUE(failCodeText.done);
    CHECK_FALSE(failCodeText.ok);
    CHECK_EQ(failCodeText.reason, std::string("Access denied"));

    const auto httpErr = ParseWdpInstallState(502, "bad gateway");
    CHECK_TRUE(httpErr.done);
    CHECK_FALSE(httpErr.ok);
    CHECK_STR_CONTAINS(httpErr.reason, "502");
}

TEST_CASE("RelayProtocol", "parses WDP packages JSON and filters/maps fields accurately") {
    const char* sample = R"({
        "InstalledPackages": [
            {
                "Name": "Ymir Saturn",
                "PackageDisplayName": "Ymir Saturn Emulator",
                "PackageFamilyName": "Ymir.SaturnEmulator",
                "PackageRelativeId": "Ymir.SaturnEmulator_8yq0dn879wfzg!App",
                "PackageFullName": "Ymir.SaturnEmulator_0.4.4.1440_x64__8yq0dn879wfzg",
                "PackageOrigin": 5,
                "CanUninstall": true,
                "Publisher": "CN=YmirDev",
                "Version": {"Major": 0, "Minor": 4, "Build": 4, "Revision": 1440}
            },
            {
                "Name": "Microsoft.WindowsStore",
                "PackageFamilyName": "Microsoft.WindowsStore",
                "PackageFullName": "Microsoft.WindowsStore_22401.1401.1.0_x64__8wekyb3d8bbwe",
                "PackageOrigin": 3,
                "CanUninstall": false,
                "Publisher": "CN=Microsoft",
                "Version": {"Major": 22401, "Minor": 1401, "Build": 1, "Revision": 0}
            },
            {
                "Name": "SystemPkg",
                "PackageFamilyName": "SystemPkg",
                "PackageFullName": "SystemPkg_1.0.0.0_x64__abc",
                "PackageOrigin": 2,
                "CanUninstall": false
            },
            {
                "Name": "OtherPkg",
                "PackageFamilyName": "OtherPkg",
                "PackageFullName": "OtherPkg_1.2.3.4_x64__xyz",
                "PackageOrigin": 0,
                "CanUninstall": false
            },
            {
                "Name": "",
                "PackageFullName": ""
            }
        ]
    })";
    const auto pkgs = ParseWdpPackagesJson(sample);
    CHECK_EQ(pkgs.size(), static_cast<size_t>(4));
    CHECK_EQ(pkgs[0].name, std::string("Ymir.SaturnEmulator"));
    CHECK_EQ(pkgs[0].displayName, std::string("Ymir Saturn Emulator"));
    CHECK_EQ(pkgs[0].familyName, std::string("Ymir.SaturnEmulator_8yq0dn879wfzg"));
    CHECK_EQ(pkgs[0].fullName, std::string("Ymir.SaturnEmulator_0.4.4.1440_x64__8yq0dn879wfzg"));
    CHECK_EQ(pkgs[0].publisher, std::string("CN=YmirDev"));
    CHECK_EQ(pkgs[0].signature, SignatureKind::Developer);
    CHECK_EQ(pkgs[0].version.ToString(), std::string("0.4.4.1440"));
    CHECK_TRUE(pkgs[0].IsHomebrew());

    CHECK_EQ(pkgs[1].signature, SignatureKind::Store);
    CHECK_FALSE(pkgs[1].IsHomebrew());
    CHECK_EQ(pkgs[2].signature, SignatureKind::System);
    CHECK_EQ(pkgs[3].signature, SignatureKind::System);

    // Invalid JSON or missing array returns empty vector safely
    CHECK_TRUE(ParseWdpPackagesJson("not json").empty());
    CHECK_TRUE(ParseWdpPackagesJson("{}").empty());
}

TEST_CASE("RelayProtocol", "UrlEncode and Base64Encode produce RFC-compliant output") {
    CHECK_EQ(UrlEncode("App_1.0~x64-test"), std::string("App_1.0~x64-test"));
    CHECK_EQ(UrlEncode("My App+1&2=3!"), std::string("My%20App%2B1%262%3D3%21"));

    CHECK_EQ(Base64Encode(""), std::string(""));
    CHECK_EQ(Base64Encode("f"), std::string("Zg=="));
    CHECK_EQ(Base64Encode("fo"), std::string("Zm8="));
    CHECK_EQ(Base64Encode("foo"), std::string("Zm9v"));
    CHECK_EQ(Base64Encode("Ymir_abc!App"), std::string("WW1pcl9hYmMhQXBw"));
}
