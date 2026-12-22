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
void appendLe32(std::vector<unsigned char>& v, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) v.push_back(static_cast<unsigned char>(value >> (i * 8)));
}
void appendLe64(std::vector<unsigned char>& v, std::uint64_t value) {
    for (int i = 0; i < 8; ++i) v.push_back(static_cast<unsigned char>(value >> (i * 8)));
}
void appendBytes(std::vector<unsigned char>& v, const void* data, std::size_t size) {
    const auto* bytes = static_cast<const unsigned char*>(data);
    v.insert(v.end(), bytes, bytes + size);
}
struct TestNczSection {
    std::uint64_t offset = 0;
    std::vector<unsigned char> data;
    std::uint64_t cryptoType = 1;
    std::array<std::uint8_t, 16> key{};
    std::array<std::uint8_t, 16> counter{};
};
std::vector<unsigned char> patternBytes(std::size_t size, int seed) {
    std::vector<unsigned char> out(size);
    for (std::size_t i = 0; i < size; ++i)
        out[i] = static_cast<unsigned char>(((i / 5) + seed * 17) & 0xff);
    return out;
}
std::array<std::uint8_t, 16> fill16(std::uint8_t start) {
    std::array<std::uint8_t, 16> out{};
    for (std::size_t i = 0; i < 16; ++i) out[i] = static_cast<std::uint8_t>(start + i * 3);
    return out;
}
struct BuiltNcz {
    std::vector<unsigned char> ncz;
    std::vector<unsigned char> expected;
    std::uint64_t ncaSize = 0;
};
BuiltNcz buildNcz(const std::vector<TestNczSection>& sections, bool blockMode) {
    BuiltNcz out;
    std::vector<unsigned char> header(0x4000);
    for (std::size_t i = 0; i < header.size(); ++i)
        header[i] = static_cast<unsigned char>((i * 37 + 11) & 0xff);
    std::uint64_t total = 0;
    for (const auto& s : sections) total += s.data.size();
    out.ncaSize = sections.front().offset + total;
    assert(out.ncaSize >= 0x4000);
    std::vector<unsigned char> plain(static_cast<std::size_t>(out.ncaSize - 0x4000), 0);
    for (const auto& s : sections) {
        const std::uint64_t start = std::max<std::uint64_t>(s.offset, 0x4000);
        const std::uint64_t end = s.offset + s.data.size();
        assert(end <= out.ncaSize);
        for (std::uint64_t pos = start; pos < end; ++pos)
            plain[static_cast<std::size_t>(pos - 0x4000)] = s.data[static_cast<std::size_t>(pos - s.offset)];
    }
    out.expected.assign(header.begin(), header.end());
    out.expected.resize(static_cast<std::size_t>(out.ncaSize));
    std::copy(plain.begin(), plain.end(), out.expected.begin() + 0x4000);
    for (const auto& s : sections) {
        if (s.cryptoType != 3 && s.cryptoType != 4) continue;
        const std::uint64_t start = std::max<std::uint64_t>(s.offset, 0x4000);
        const std::uint64_t end = s.offset + s.data.size();
        if (end > start)
            aes128CtrCryptAt(s.key.data(), s.counter.data(), start,
                             out.expected.data() + start, static_cast<std::size_t>(end - start));
    }
    out.ncz = header;
    const char magic[] = "NCZSECTN";
    out.ncz.insert(out.ncz.end(), magic, magic + 8);
    appendLe64(out.ncz, sections.size());
    for (const auto& s : sections) {
        appendLe64(out.ncz, s.offset);
        appendLe64(out.ncz, s.data.size());
        appendLe64(out.ncz, s.cryptoType);
        appendLe64(out.ncz, 0);
        appendBytes(out.ncz, s.key.data(), s.key.size());
        appendBytes(out.ncz, s.counter.data(), s.counter.size());
    }
    if (!blockMode) {
        const std::size_t bound = ZSTD_compressBound(plain.size());
        std::vector<unsigned char> compressed(bound);
        const std::size_t size = ZSTD_compress(compressed.data(), compressed.size(), plain.data(),
                                               plain.size(), 3);
        assert(!ZSTD_isError(size) && size > 0);
        compressed.resize(size);
        out.ncz.insert(out.ncz.end(), compressed.begin(), compressed.end());
    } else {
        constexpr std::uint8_t exponent = 14;
        const std::size_t blockSize = std::size_t(1) << exponent;
        const std::uint32_t blockCount = static_cast<std::uint32_t>(
            (plain.size() + blockSize - 1) / blockSize);
        std::vector<std::vector<unsigned char>> blocks;
        std::vector<std::uint32_t> sizes;
        for (std::uint32_t i = 0; i < blockCount; ++i) {
            const std::size_t at = std::size_t(i) * blockSize;
            const std::size_t rawSize = std::min(blockSize, plain.size() - at);
            std::vector<unsigned char> compressed(ZSTD_compressBound(rawSize));
            const std::size_t compressedSize = ZSTD_compress(compressed.data(), compressed.size(),
                                                             plain.data() + at, rawSize, 3);
            assert(!ZSTD_isError(compressedSize) && compressedSize > 0);
            if (compressedSize < rawSize) {
                compressed.resize(compressedSize);
                blocks.push_back(std::move(compressed));
                sizes.push_back(static_cast<std::uint32_t>(compressedSize));
            } else {
                blocks.emplace_back(plain.begin() + static_cast<std::ptrdiff_t>(at),
                                    plain.begin() + static_cast<std::ptrdiff_t>(at + rawSize));
                sizes.push_back(static_cast<std::uint32_t>(rawSize));
            }
        }
        const char blockMagic[] = "NCZBLOCK";
        out.ncz.insert(out.ncz.end(), blockMagic, blockMagic + 8);
        out.ncz.push_back(1); // version
        out.ncz.push_back(0); // type
        out.ncz.push_back(0); // unused
        out.ncz.push_back(exponent);
        appendLe32(out.ncz, blockCount);
        appendLe64(out.ncz, plain.size());
        for (auto size : sizes) appendLe32(out.ncz, size);
        for (const auto& block : blocks)
            out.ncz.insert(out.ncz.end(), block.begin(), block.end());
    }
    return out;
}
bool readNcz(const std::string& path, std::uint64_t compressedSize, std::uint64_t expectedSize,
             std::vector<unsigned char>& out, std::string& error, std::size_t chunk = 777) {
    out.clear();
    std::ifstream file(path, std::ios::binary);
    if (!file) { error = "open failed"; return false; }
    NczReader reader;
    if (!reader.open(file, 0, compressedSize, expectedSize, error)) return false;
    std::vector<unsigned char> buffer(chunk);
    std::uint64_t total = 0;
    while (total < reader.ncaSize()) {
        std::size_t got = 0;
        if (!reader.read(buffer.data(), buffer.size(), got, error)) return false;
        if (!got) { error = "no progress"; return false; }
        out.insert(out.end(), buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(got));
        total += got;
    }
    return total == reader.ncaSize();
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

    // AES-128 FIPS-197 known answer vector.
    {
        const std::array<std::uint8_t, 16> key{0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,
                                               0x08,0x09,0x0a,0x0b,0x0c,0x0d,0x0e,0x0f};
        const std::array<std::uint8_t, 16> input{0x00,0x11,0x22,0x33,0x44,0x55,0x66,0x77,
                                                 0x88,0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff};
        const std::array<std::uint8_t, 16> expected{0x69,0xc4,0xe0,0xd8,0x6a,0x7b,0x04,0x30,
                                                    0xd8,0xcd,0xb7,0x80,0x70,0xb4,0xc5,0x5a};
        std::uint8_t output[16]{};
        aes128EncryptBlock(key.data(), input.data(), output);
        assert(std::memcmp(output, expected.data(), 16) == 0);
        std::vector<unsigned char> probe(input.begin(), input.end());
        aes128CtrCryptAt(key.data(), key.data(), 0, probe.data(), probe.size());
        aes128CtrCryptAt(key.data(), key.data(), 0, probe.data(), probe.size());
        assert(std::memcmp(probe.data(), input.data(), 16) == 0);
    }

    // NSZ 容器与 NSP 相同，按 PFS0 读取条目。
    const char* nszPath = "nsz-install-test.nsz";
    write(nszPath, makeNsp("00112233445566778899aabbccddeeff.cnmt.nca", std::string(0x100, 'a')));
    const auto parsedNsz = readGamePackageEntries(nszPath);
    assert(parsedNsz.valid && parsedNsz.entries.size() == 1);
    assert(parsedNsz.entries[0].name == "00112233445566778899aabbccddeeff.cnmt.nca");
    std::remove(nszPath);

    // XCZ 容器与 XCI 相同，secure 分区中的 .ncz/.nca 条目按同一 HFS0 表读取。
    const char* xczPath = "xcz-install-test.xcz";
    write(xczPath, makeXci({{"00112233445566778899aabbccddeeff.cnmt.ncz", std::string(0x100, 'a')},
                            {"000102030405060708090a0b0c0d0e0f.ncz", std::string(0x200, 'b')},
                            {"1112131415161718191a1b1c1d1e1f20.nca", std::string(0x300, 'c')},
                            {"title.tik", std::string(0x40, 'd')}}, 0x200));
    const auto parsedXcz = readGamePackageEntries(xczPath);
    if (!parsedXcz.valid) std::fprintf(stderr, "XCZ parse error: %s\n", parsedXcz.error.c_str());
    assert(parsedXcz.valid);
    assert(parsedXcz.entries.size() == 4);
    assert(parsedXcz.entries[0].name == "00112233445566778899aabbccddeeff.cnmt.ncz");
    assert(parsedXcz.entries[1].name == "000102030405060708090a0b0c0d0e0f.ncz");
    assert(parsedXcz.entries[2].name == "1112131415161718191a1b1c1d1e1f20.nca");
    assert(parsedXcz.entries[0].size == 0x100);
    assert(parsedXcz.entries[1].size == 0x200);
    assert(parsedXcz.entries[2].size == 0x300);
    std::array<std::uint8_t, 16> xczId{};
    assert(installNcaIdFromName(parsedXcz.entries[0].name, xczId));
    assert(xczId[0] == 0x00 && xczId[1] == 0x11 && xczId[15] == 0xff);
    std::remove(xczPath);

    // NCZ 固体压缩：明文区段 + AES-CTR 加密区段，分段读取并校验重建出的 NCA。
    const auto keyB = fill16(0x10);
    const auto counterB = fill16(0x80);
    std::vector<TestNczSection> solidSections;
    solidSections.push_back(TestNczSection{0x4000, patternBytes(0x5000, 3), 1, {}, {}});
    solidSections.push_back(TestNczSection{0x9000, patternBytes(0x4000, 9), 3, keyB, counterB});
    const auto solid = buildNcz(solidSections, false);
    assert(solid.expected.size() == solid.ncaSize);
    const char* solidPath = "solid-test.ncz";
    write(solidPath, solid.ncz);
    {
        std::vector<unsigned char> decoded;
        std::string reason;
        assert(readNcz(solidPath, solid.ncz.size(), solid.ncaSize, decoded, reason));
        assert(decoded.size() == solid.expected.size());
        assert(decoded == solid.expected);
        // 期望大小与 CNMT 不一致时必须拒绝。
        NczReader reader;
        std::ifstream file(solidPath, std::ios::binary);
        assert(!reader.open(file, 0, solid.ncz.size(), solid.ncaSize + 1, reason));
        // 截断的压缩流必须报错而不是返回不完整数据。
        const char* truncatedPath = "truncated-test.ncz";
        std::vector<unsigned char> truncated(solid.ncz.begin(),
            solid.ncz.begin() + static_cast<std::ptrdiff_t>(solid.ncz.size() / 2));
        write(truncatedPath, truncated);
        std::vector<unsigned char> partial;
        assert(!readNcz(truncatedPath, truncated.size(), 0, partial, reason));
        std::remove(truncatedPath);
    }

    // NCZ 分块压缩（含末尾非整块），验证 NCZBLOCK 解析、多块与重加密。
    const auto block = buildNcz(solidSections, true);
    const char* blockPath = "block-test.ncz";
    write(blockPath, block.ncz);
    {
        std::vector<unsigned char> decoded;
        std::string reason;
        assert(readNcz(blockPath, block.ncz.size(), block.ncaSize, decoded, reason, 5000));
        assert(decoded == block.expected);
    }

    // 首区段从 0x3F00 开始（部分落在 NCA 头部内）：头部原样保留，剩余部分按绝对偏移重加密。
    std::vector<TestNczSection> overlapSections;
    overlapSections.push_back(TestNczSection{0x3F00, patternBytes(0x200, 5), 3, fill16(0x40), fill16(0x90)});
    const auto overlap = buildNcz(overlapSections, false);
    assert(overlap.ncaSize == 0x4100);
    const char* overlapPath = "overlap-test.ncz";
    write(overlapPath, overlap.ncz);
    {
        std::vector<unsigned char> decoded;
        std::string reason;
        assert(readNcz(overlapPath, overlap.ncz.size(), overlap.ncaSize, decoded, reason, 61));
        assert(decoded == overlap.expected);
    }
    std::remove(solidPath);
    std::remove(blockPath);
    std::remove(overlapPath);

    std::remove(nsp);
    std::remove(xci);
    std::puts("game install parsing tests passed");
    return 0;
}
