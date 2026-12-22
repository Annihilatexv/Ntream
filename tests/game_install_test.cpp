#include "game_install.hpp"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <vector>

using namespace ntream;

namespace {
void put32(std::vector<unsigned char>& v, std::size_t at, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) v[at + i] = static_cast<unsigned char>(value >> (i * 8));
}
void put64(std::vector<unsigned char>& v, std::size_t at, std::uint64_t value) {
    for (int i = 0; i < 8; ++i) v[at + i] = static_cast<unsigned char>(value >> (i * 8));
}
void append(std::vector<unsigned char>& v, const std::string& s) {
    v.insert(v.end(), s.begin(), s.end());
}
std::vector<unsigned char> makeNsp(const std::string& cnmtName, const std::string& data) {
    std::vector<unsigned char> file(0x10 + 0x18 + cnmtName.size() + 1, 0);
    std::memcpy(file.data(), "PFS0", 4);
    put32(file, 4, 1);
    put32(file, 8, static_cast<std::uint32_t>(cnmtName.size() + 1));
    std::copy(cnmtName.begin(), cnmtName.end(), file.begin() + 0x10 + 0x18);
    put64(file, 0x10, 0);
    put64(file, 0x18, data.size());
    put32(file, 0x20, 0);
    file.insert(file.end(), data.begin(), data.end());
    return file;
}
std::vector<unsigned char> makeHfs0(const std::vector<std::pair<std::string, std::string>>& files,
                                    std::size_t headerSize) {
    std::string strings;
    for (const auto& f : files) { strings += f.first; strings.push_back(0); }
    std::vector<unsigned char> out(0x10 + files.size() * 0x40 + strings.size(), 0);
    std::memcpy(out.data(), "HFS0", 4);
    put32(out, 4, static_cast<std::uint32_t>(files.size()));
    put32(out, 8, static_cast<std::uint32_t>(strings.size()));
    std::size_t dataOffset = 0;
    std::size_t nameOffset = 0;
    for (std::size_t i = 0; i < files.size(); ++i) {
        const auto at = 0x10 + i * 0x40;
        put64(out, at, dataOffset);
        put64(out, at + 8, files[i].second.size());
        put32(out, at + 16, static_cast<std::uint32_t>(nameOffset));
        dataOffset += files[i].second.size();
        nameOffset += files[i].first.size() + 1;
    }
    std::copy(strings.begin(), strings.end(), out.begin() + 0x10 + files.size() * 0x40);
    for (const auto& f : files) append(out, f.second);
    out.resize(headerSize + dataOffset, 0);
    return out;
}
std::vector<unsigned char> makeXci(const std::vector<std::pair<std::string, std::string>>& secureFiles,
                                   std::size_t rootPadding) {
    const auto secure = makeHfs0(secureFiles, 0x10 + secureFiles.size() * 0x40 + [&]() {
        std::size_t n = 0;
        for (const auto& f : secureFiles) n += f.first.size() + 1;
        return n;
    }());
    const std::size_t rootOffset = 0x200;
    const std::size_t rootHeader = 0x10 + 0x40 + 7 + rootPadding;
    const std::size_t rootSize = rootOffset + rootHeader + secure.size();
    const auto root = makeHfs0({{"secure", ""}}, rootHeader);
    std::vector<unsigned char> file(rootSize, 0);
    std::memcpy(file.data() + 0x100, "HEAD", 4);
    put64(file, 0x100 + 0x30, rootOffset);
    put64(file, 0x100 + 0x38, rootHeader);
    std::copy(root.begin(), root.end(), file.begin() + rootOffset);
    put64(file, rootOffset + 0x10 + 8, secure.size());
    std::copy(secure.begin(), secure.end(), file.begin() + rootOffset + rootHeader);
    return file;
}
std::vector<unsigned char> makeCnmt() {
    std::vector<unsigned char> cnmt(0x20, 0);
    put64(cnmt, 0, 0x0100ABCDEF000000ULL);
    put32(cnmt, 8, 0x10000);
    cnmt[0xC] = 0x80;
    cnmt[0x10] = 2; // contentCount
    put32(cnmt, 0x18, 0x00070000);
    const std::array<std::uint8_t, 16> metaId{0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,
                                               0x99,0xAA,0xBB,0xCC,0xDD,0xEE,0xFF,0x00};
    const std::array<std::uint8_t, 16> programId{0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,
                                                  0x08,0x09,0x0A,0x0B,0x0C,0x0D,0x0E,0x0F};
    const auto addEntry = [&](const std::array<std::uint8_t, 16>& id, std::uint64_t size, std::uint8_t type) {
        std::vector<unsigned char> info(0x38, 0);
        std::copy(id.begin(), id.end(), info.begin() + 0x20);
        put32(info, 0x30, static_cast<std::uint32_t>(size & 0xffffffffULL));
        info[0x34] = static_cast<unsigned char>((size >> 32) & 0xff); // size_high
        info[0x35] = 0; // attr
        info[0x36] = type; // content_type
        info[0x37] = 0; // id_offset
        cnmt.insert(cnmt.end(), info.begin(), info.end());
    };
    addEntry(metaId, 0x1000, 0);
    addEntry(programId, 0x2000, 1);
    return cnmt;
}
void write(const std::string& path, const std::vector<unsigned char>& data) {
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}
}

int main() {
    const char* nsp = "nsp-install-test.nsp";
    const char* xci = "xci-install-test.xci";
    const auto cnmt = makeCnmt();
    write(nsp, makeNsp("00112233445566778899aabbccddeeff.cnmt.nca", std::string(0x100, 'a')));
    write(xci, makeXci({{"00112233445566778899aabbccddeeff.cnmt.nca", std::string(0x100, 'b')},
                        {"000102030405060708090a0b0c0d0e0f.nca", std::string(0x200, 'c')},
                        {"title.tik", std::string(0x40, 'd')},
                        {"title.cert", std::string(0x40, 'e')}}, 0x200));

    const auto parsedNsp = readGamePackageEntries(nsp);
    assert(parsedNsp.valid);
    assert(parsedNsp.entries.size() == 1);
    assert(parsedNsp.entries[0].name == "00112233445566778899aabbccddeeff.cnmt.nca");
    assert(parsedNsp.entries[0].size == 0x100);

    const auto parsedXci = readGamePackageEntries(xci);
    if (!parsedXci.valid) std::fprintf(stderr, "XCI parse error: %s\n", parsedXci.error.c_str());
    assert(parsedXci.valid);
    assert(parsedXci.entries.size() == 4);
    assert(parsedXci.entries[0].name == "00112233445566778899aabbccddeeff.cnmt.nca");
    assert(parsedXci.entries[1].name == "000102030405060708090a0b0c0d0e0f.nca");
    assert(parsedXci.entries[0].size == 0x100);
    assert(parsedXci.entries[1].size == 0x200);

    std::array<std::uint8_t, 16> id{};
    assert(installNcaIdFromName("00112233445566778899aabbccddeeff.cnmt.nca", id));
    assert(id[0] == 0x00 && id[1] == 0x11 && id[15] == 0xff);

    CnmtInfo info;
    assert(parseCnmt(cnmt, info));
    assert(info.titleId == 0x0100ABCDEF000000ULL);
    assert(info.version == 0x10000);
    assert(info.metaType == 0x80);
    assert(info.contentInfos.size() == 2);
    assert(installContentSize(info.contentInfos[0]) == 0x1000);
    assert(installContentSize(info.contentInfos[1]) == 0x2000);
    assert(installBaseTitleId(info.titleId, 0x81) == 0x0100ABCDEF000800ULL);
    assert(installBaseTitleId(0x0100ABCDEF001000ULL, 0x82) == 0x0100ABCDEF000000ULL);

    const auto installMeta = buildInstallContentMeta(info, makeCnmtContentInfo(id, 0x100));
    assert(installMeta.size() == 8 + 3 * 0x18);
    assert(installMeta[2] == 3 && installMeta[3] == 0);
    assert(std::memcmp(installMeta.data() + 8, id.data(), 16) == 0);
    assert(installMeta[8 + 0x15] == 0 && installMeta[8 + 0x16] == 0 && installMeta[8 + 0x17] == 0);
    assert(installContentSize(makeCnmtContentInfo(id, 0x100)) == 0x100);
    assert(std::memcmp(installMeta.data() + 8 + 0x18 * 2,
                       info.contentInfos[1].data(), 16) == 0);
    assert(installMeta[8 + 0x18 * 2 + 0x16] == 1);
    assert(installMeta[8 + 0x18 * 2 + 0x17] == 0);

    // 补丁 CNMT：扩展头声明 extended_data_size，但文件尾部可能不含完整扩展数据，应仍可解析。
    std::vector<unsigned char> patchCnmt(0x20 + 0x10 + 0x38, 0);
    put64(patchCnmt, 0, 0x0100ABCDEF000800ULL);
    put32(patchCnmt, 8, 0x20000);
    patchCnmt[0xC] = 0x81;
    patchCnmt[0xE] = 0x10;
    patchCnmt[0x10] = 1;
    put64(patchCnmt, 0x20, 0x0100ABCDEF000000ULL);
    put32(patchCnmt, 0x28, 0x000E0000); // required_system_version，不应被当作扩展数据长度
    put32(patchCnmt, 0x2C, 0x40);       // extended_data_size
    CnmtInfo patchInfo;
    std::string patchReason;
    assert(parseCnmt(patchCnmt, patchInfo, &patchReason));
    assert(patchInfo.metaType == 0x81);
    assert(patchInfo.contentInfos.size() == 1);
    assert(patchInfo.patchExtendedData.size() == 0x40);
    assert(installBaseTitleId(patchInfo.titleId, patchInfo.metaType) == 0x0100ABCDEF000000ULL);

    std::vector<unsigned char> broken = cnmt;
    broken.resize(0x40);
    CnmtInfo invalid;
    assert(!parseCnmt(broken, invalid));
    std::remove(nsp);
    std::remove(xci);
    std::puts("game install parsing tests passed");
    return 0;
}
