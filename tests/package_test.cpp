#include "../app/source/package_inspect.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {
using Entry = std::pair<std::string, std::pair<std::uint64_t, std::uint64_t>>;
void put32(std::vector<unsigned char>& out, std::size_t at, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) out[at + i] = static_cast<unsigned char>(value >> (8 * i));
}
void put64(std::vector<unsigned char>& out, std::size_t at, std::uint64_t value) {
    put32(out, at, static_cast<std::uint32_t>(value));
    put32(out, at + 4, static_cast<std::uint32_t>(value >> 32));
}
bool save(const std::filesystem::path& path, const std::vector<unsigned char>& data) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(file);
}
void patch(std::vector<unsigned char>& out, std::size_t at, const char* value) {
    for (std::size_t i = 0; value[i]; ++i)
        out.at(at + i) = static_cast<unsigned char>(value[i]);
}
std::vector<unsigned char> makePfs0(const std::vector<Entry>& items) {
    std::string strings;
    std::vector<std::size_t> nameAt;
    for (const auto& item : items) {
        nameAt.push_back(strings.size());
        strings += item.first;
        strings.push_back('\0');
    }
    const std::size_t entriesBytes = items.size() * 0x18;
    const std::size_t dataBase = 0x10 + entriesBytes + strings.size();
    std::uint64_t dataEnd = 0;
    for (const auto& item : items) dataEnd = std::max(dataEnd, item.second.first + item.second.second);
    std::vector<unsigned char> out(dataBase + static_cast<std::size_t>(dataEnd), 0);
    out[0] = 'P'; out[1] = 'F'; out[2] = 'S'; out[3] = '0';
    put32(out, 4, static_cast<std::uint32_t>(items.size()));
    put32(out, 8, static_cast<std::uint32_t>(strings.size()));
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto at = 0x10 + i * 0x18;
        put64(out, at, items[i].second.first);
        put64(out, at + 8, items[i].second.second);
        put32(out, at + 16, static_cast<std::uint32_t>(nameAt[i]));
    }
    std::copy(strings.begin(), strings.end(), out.begin() + static_cast<std::ptrdiff_t>(0x10 + entriesBytes));
    return out;
}
std::vector<unsigned char> makeNsp() {
    return makePfs0({{"content.nca", {0, 32}}});
}
std::vector<unsigned char> makePfs0WithPayload(const std::string& name,
                                               const std::vector<unsigned char>& payload) {
    auto out = makePfs0({{name, {0, payload.size()}}});
    std::copy(payload.begin(), payload.end(), out.begin() + static_cast<std::ptrdiff_t>(out.size() - payload.size()));
    return out;
}
std::vector<unsigned char> makeNczStub() {
    std::vector<unsigned char> out(0x4058, 0);
    patch(out, 0x4000, "NCZSECTN");
    put64(out, 0x4008, 1);
    put64(out, 0x4010, 0x4000);
    put64(out, 0x4018, 0x100);
    put64(out, 0x4020, 1);
    return out;
}
std::vector<unsigned char> makeHfs0(const std::vector<Entry>& items) {
    std::string strings;
    std::vector<std::size_t> nameAt;
    for (const auto& item : items) {
        nameAt.push_back(strings.size());
        strings += item.first;
        strings.push_back('\0');
    }
    const std::size_t entriesBytes = items.size() * 0x40;
    const std::size_t dataBase = 0x10 + entriesBytes + strings.size();
    std::uint64_t dataEnd = 0;
    for (const auto& item : items) dataEnd = std::max(dataEnd, item.second.first + item.second.second);
    std::vector<unsigned char> out(dataBase + static_cast<std::size_t>(dataEnd), 0);
    out[0] = 'H'; out[1] = 'F'; out[2] = 'S'; out[3] = '0';
    put32(out, 4, static_cast<std::uint32_t>(items.size()));
    put32(out, 8, static_cast<std::uint32_t>(strings.size()));
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto at = 0x10 + i * 0x40;
        put64(out, at, items[i].second.first);
        put64(out, at + 8, items[i].second.second);
        put32(out, at + 16, static_cast<std::uint32_t>(nameAt[i]));
    }
    std::copy(strings.begin(), strings.end(), out.begin() + static_cast<std::ptrdiff_t>(0x10 + entriesBytes));
    return out;
}
std::vector<unsigned char> makeHfs0WithPayload(const std::string& name,
                                               const std::vector<unsigned char>& payload) {
    auto out = makeHfs0({{name, {0, payload.size()}}});
    std::copy(payload.begin(), payload.end(), out.begin() + static_cast<std::ptrdiff_t>(out.size() - payload.size()));
    return out;
}
std::vector<unsigned char> makeXciWithSecure(const std::vector<unsigned char>& secure) {
    constexpr std::size_t root = 0x400;
    const std::string partition("secure\0", 7);
    const std::size_t rootHeader = 0x10 + 0x40 + partition.size();
    std::vector<unsigned char> out(root + rootHeader + secure.size(), 0);
    out[0x100] = 'H'; out[0x101] = 'E'; out[0x102] = 'A'; out[0x103] = 'D';
    put64(out, 0x130, root); put64(out, 0x138, rootHeader);
    out[root] = 'H'; out[root + 1] = 'F'; out[root + 2] = 'S'; out[root + 3] = '0';
    put32(out, root + 4, 1); put32(out, root + 8, static_cast<std::uint32_t>(partition.size()));
    put64(out, root + 0x10, 0); put64(out, root + 0x18, secure.size()); put32(out, root + 0x20, 0);
    std::copy(partition.begin(), partition.end(), out.begin() + static_cast<std::ptrdiff_t>(root + 0x50));
    std::copy(secure.begin(), secure.end(), out.begin() + static_cast<std::ptrdiff_t>(root + rootHeader));
    return out;
}
std::vector<unsigned char> makeXci() {
    return makeXciWithSecure(makeHfs0({{"content.nca", {0, 32}}}));
}
}
int main() {
    int failures = 0;
    auto check = [&](bool ok, const char* label) {
        std::cout << (ok ? "PASS " : "FAIL ") << label << '\n';
        if (!ok) ++failures;
    };
    const auto base = std::filesystem::temp_directory_path() / "ntream-package-tests";
    std::filesystem::remove_all(base);
    std::filesystem::create_directories(base);
    const auto nspPath = base / "synthetic.NSP";
    const auto xciPath = base / "synthetic.xci";
    const auto badNspPath = base / "bad.nsp";
    const auto badXciPath = base / "bad.xci";
    const auto nszPath = base / "synthetic.nsz";
    const auto badNszPath = base / "bad.nsz";
    const auto xczPath = base / "synthetic.xcz";
    const auto badXczPath = base / "bad.xcz";
    const auto nsp = makeNsp();
    const auto xci = makeXci();
    const auto nsz = makePfs0WithPayload("00112233445566778899aabbccddeeff.ncz", makeNczStub());
    const auto xcz = makeXciWithSecure(makeHfs0WithPayload("00112233445566778899aabbccddeeff.ncz",
                                                           makeNczStub()));
    const auto badXcz = makeXciWithSecure(makeHfs0WithPayload("00112233445566778899aabbccddeeff.ncz",
                                                              std::vector<unsigned char>(0x4058, 0)));
    auto badNsz = makePfs0WithPayload("00112233445566778899aabbccddeeff.ncz",
                                      std::vector<unsigned char>(0x4058, 0));
    auto badNsp = nsp;
    put64(badNsp, 0x18, UINT64_MAX);
    auto badXci = xci;
    put64(badXci, 0x130, UINT64_MAX);
    auto noNca = nsp;
    patch(noNca, 0x28 + 8, "bin");
    auto overlap = makePfs0({{"a.nca", {0, 16}}, {"b.nca", {8, 16}}});
    auto duplicate = makePfs0({{"a.nca", {0, 16}}, {"a.nca", {16, 16}}});
    auto noSecure = xci;
    patch(noSecure, 0x450, "nor");
    auto unknownPartition = xci;
    patch(unknownPartition, 0x450, "wei");
    auto truncated = xci;
    truncated.resize(0x300);
    auto empty = std::vector<unsigned char>{};
    check(save(nspPath, nsp) && save(xciPath, xci) && save(badNspPath, badNsp) &&
          save(badXciPath, badXci) && save(nszPath, nsz) && save(badNszPath, badNsz) &&
          save(xczPath, xcz) && save(badXczPath, badXcz) &&
          save(base / "no-nca.nsp", noNca) && save(base / "overlap.nsp", overlap) &&
          save(base / "duplicate.nsp", duplicate) && save(base / "no-secure.xci", noSecure) &&
          save(base / "unknown.xci", unknownPartition) && save(base / "truncated.xci", truncated) &&
          save(base / "empty.xci", empty), "write synthetic package fixtures");
    check(ntream::isGamePackageName("game.NSP") && ntream::isGamePackageName("game.xci") &&
          ntream::isGamePackageName("game.nsz") && ntream::isGamePackageName("game.XCZ") &&
          ntream::gamePackageFormat("game.xcz") == ntream::GamePackageFormat::Xcz &&
          !ntream::isGamePackageName("game.nro"), "format eligibility");
    const auto nspResult = ntream::inspectGamePackage(nspPath.string());
    check(nspResult.valid && nspResult.format == ntream::GamePackageFormat::Nsp && nspResult.entries == 1,
          "valid synthetic NSP PFS0 table");
    const auto xciResult = ntream::inspectGamePackage(xciPath.string());
    check(xciResult.valid && xciResult.format == ntream::GamePackageFormat::Xci && xciResult.entries == 1,
          "valid synthetic XCI HEAD and HFS0 table");
    check(!ntream::inspectGamePackage(badNspPath.string()).valid, "reject NSP entry outside file bounds");
    check(!ntream::inspectGamePackage(badXciPath.string()).valid, "reject XCI root offset outside file bounds");
    check(!ntream::inspectGamePackage((base / "no-nca.nsp").string()).valid, "reject NSP without NCA entry");
    check(!ntream::inspectGamePackage((base / "overlap.nsp").string()).valid, "reject overlapping NSP data ranges");
    check(!ntream::inspectGamePackage((base / "duplicate.nsp").string()).valid, "reject duplicate NSP entry names");
    check(!ntream::inspectGamePackage((base / "no-secure.xci").string()).valid, "reject XCI without secure partition");
    check(!ntream::inspectGamePackage((base / "unknown.xci").string()).valid, "reject unknown XCI root partition");
    check(!ntream::inspectGamePackage((base / "truncated.xci").string()).valid, "reject XCI with missing HFS0 region");
    check(!ntream::inspectGamePackage((base / "empty.xci").string()).valid, "reject empty package file");
    const auto nszResult = ntream::inspectGamePackage(nszPath.string());
    check(nszResult.valid && nszResult.format == ntream::GamePackageFormat::Nsz && nszResult.entries == 1,
          "valid synthetic NSZ PFS0 with NCZ entry");
    check(!ntream::inspectGamePackage(badNszPath.string()).valid,
          "reject NSZ with invalid NCZ header");
    const auto xczResult = ntream::inspectGamePackage(xczPath.string());
    check(xczResult.valid && xczResult.format == ntream::GamePackageFormat::Xcz && xczResult.entries == 1,
          "valid synthetic XCZ secure HFS0 with NCZ entry");
    check(!ntream::inspectGamePackage(badXczPath.string()).valid,
          "reject XCZ with invalid NCZ header");
    check(!ntream::inspectGamePackage((base / "missing.nsp").string()).valid, "report missing package file");
    std::filesystem::remove_all(base);
    return failures ? 1 : 0;
}
