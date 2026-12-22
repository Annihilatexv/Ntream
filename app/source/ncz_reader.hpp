#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <vector>
#include <zstd.h>

#ifdef NTREAM_SWITCH
#include <switch/crypto/aes_ctr.h>
#else
#include "aes128.hpp"
#endif

namespace ntream {

namespace ncz_detail {
inline std::uint32_t le32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
        (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}
inline std::uint64_t le64(const std::uint8_t* p) {
    return std::uint64_t(le32(p)) | (std::uint64_t(le32(p + 4)) << 32);
}
inline bool readAt(std::ifstream& file, std::uint64_t offset, void* data, std::size_t size) {
    if (offset > static_cast<std::uint64_t>(std::numeric_limits<std::streamoff>::max()) ||
        size > static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max()))
        return false;
    file.clear();
    file.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    return file && static_cast<bool>(file.read(static_cast<char*>(data), static_cast<std::streamsize>(size)));
}

struct NczSection {
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
    std::uint64_t cryptoType = 0;
    std::array<std::uint8_t, 16> key{};
    std::array<std::uint8_t, 16> counter{};
    bool encrypted() const { return cryptoType == 3 || cryptoType == 4; }
};
} // namespace ncz_detail

struct NczInfo {
    std::vector<ncz_detail::NczSection> sections;
    std::uint64_t ncaSize = 0;
    bool blockMode = false;
    std::uint8_t blockSizeExponent = 0;
    std::uint32_t blockCount = 0;
    std::uint64_t decompressedSize = 0;
    std::vector<std::uint32_t> compressedBlockSizes;
    std::uint64_t streamOffset = 0; // absolute package offset of zstd stream or NCZBLOCK header
};

inline bool parseNczHeader(std::ifstream& file, std::uint64_t fileOffset, std::uint64_t compressedSize,
                           std::uint64_t expectedSize, NczInfo& out, std::string& error) {
    out = NczInfo{};
    if (compressedSize < 0x4000 || fileOffset > std::numeric_limits<std::uint64_t>::max() - compressedSize) {
        error = "NCZ 文件过小";
        return false;
    }
    const std::uint64_t fileEnd = fileOffset + compressedSize;
    std::uint8_t magic[0x10];
    if (compressedSize < 0x4000 + sizeof(magic) ||
        !ncz_detail::readAt(file, fileOffset + 0x4000, magic, sizeof(magic)) ||
        std::memcmp(magic, "NCZSECTN", 8) != 0) {
        error = "NCZ 缺少 NCZSECTN 头";
        return false;
    }
    const std::uint64_t sectionCount = ncz_detail::le64(magic + 8);
    if (sectionCount == 0 || sectionCount > 4096) {
        error = "NCZ 区段数量无效";
        return false;
    }
    const std::uint64_t tableBytes = sectionCount * 64;
    const std::uint64_t tableOpen = 0x4010;
    if (tableBytes > compressedSize - tableOpen) {
        error = "NCZ 区段表越过容器边界";
        return false;
    }
    std::vector<std::uint8_t> raw(static_cast<std::size_t>(tableBytes));
    if (!ncz_detail::readAt(file, fileOffset + tableOpen, raw.data(), raw.size())) {
        error = "NCZ 区段表读取失败";
        return false;
    }
    for (std::uint64_t i = 0; i < sectionCount; ++i) {
        const auto* entry = raw.data() + static_cast<std::size_t>(i) * 64;
        ncz_detail::NczSection section;
        section.offset = ncz_detail::le64(entry);
        section.size = ncz_detail::le64(entry + 8);
        section.cryptoType = ncz_detail::le64(entry + 16);
        // entry + 24: padding
        std::memcpy(section.key.data(), entry + 32, 16);
        std::memcpy(section.counter.data(), entry + 48, 16);
        if (section.size > std::numeric_limits<std::uint64_t>::max() - section.offset) {
            error = "NCZ 区段范围溢出";
            return false;
        }
        if (i > 0) {
            const auto& previous = out.sections.back();
            if (section.offset != previous.offset + previous.size) {
                error = "NCZ 区段不连续或未排序";
                return false;
            }
        }
        out.sections.push_back(section);
    }
    const auto& first = out.sections.front();
    if (first.offset >= 0x4000) {
        out.ncaSize = 0x4000 + (first.offset - 0x4000);
    } else {
        if (first.offset + first.size < 0x4000) {
            error = "NCZ 首区段落在 NCA 头部内且未越过 0x4000";
            return false;
        }
        out.ncaSize = 0x4000 - (0x4000 - first.offset);
    }
    for (const auto& section : out.sections) {
        if (section.size > std::numeric_limits<std::uint64_t>::max() - out.ncaSize) {
            error = "NCZ 解压大小溢出";
            return false;
        }
        out.ncaSize += section.size;
    }
    if (expectedSize && out.ncaSize != expectedSize) {
        error = "NCZ 解压后大小与 CNMT 不一致";
        return false;
    }
    const std::uint64_t afterTable = 0x4010 + tableBytes;
    if (compressedSize - tableOpen - tableBytes < 8) {
        error = "NCZ 缺少压缩数据";
        return false;
    }
    std::uint8_t next[8];
    if (!ncz_detail::readAt(file, fileOffset + afterTable, next, sizeof(next))) {
        error = "NCZ 压缩数据读取失败";
        return false;
    }
    if (std::memcmp(next, "NCZBLOCK", 8) != 0) {
        out.blockMode = false;
        out.streamOffset = fileOffset + afterTable;
        return true;
    }
    // Extended block header: magic(8) + version/type/unused/exponent(4) + blockCount(4) + decompressedSize(8)
    std::uint8_t blockHeader[24];
    if (tableBytes > compressedSize - tableOpen ||
        compressedSize - tableOpen - tableBytes < sizeof(blockHeader) ||
        !ncz_detail::readAt(file, fileOffset + afterTable, blockHeader, sizeof(blockHeader))) {
        error = "NCZBLOCK 头不完整";
        return false;
    }
    out.blockMode = true;
    out.blockSizeExponent = blockHeader[11];
    out.blockCount = ncz_detail::le32(blockHeader + 12);
    out.decompressedSize = ncz_detail::le64(blockHeader + 16);
    if (out.blockSizeExponent < 14 || out.blockSizeExponent > 26) {
        error = "NCZBLOCK 分块大小超出支持范围";
        return false;
    }
    if (out.blockCount == 0 || out.blockCount > (1u << 22)) {
        error = "NCZBLOCK 分块数量无效";
        return false;
    }
    if (out.decompressedSize != out.ncaSize - 0x4000) {
        error = "NCZBLOCK 解压大小与区段不一致";
        return false;
    }
    const std::uint64_t listBytes = std::uint64_t(out.blockCount) * 4;
    const std::uint64_t listOpen = afterTable + sizeof(blockHeader);
    if (listBytes > fileEnd - fileOffset - listOpen) {
        error = "NCZBLOCK 分块表越过容器边界";
        return false;
    }
    std::vector<std::uint8_t> rawList(static_cast<std::size_t>(listBytes));
    if (!ncz_detail::readAt(file, fileOffset + listOpen, rawList.data(), rawList.size())) {
        error = "NCZBLOCK 分块表读取失败";
        return false;
    }
    out.compressedBlockSizes.resize(out.blockCount);
    std::uint64_t totalCompressed = 0;
    for (std::uint32_t i = 0; i < out.blockCount; ++i) {
        const std::uint32_t size = ncz_detail::le32(rawList.data() + static_cast<std::size_t>(i) * 4);
        out.compressedBlockSizes[i] = size;
        totalCompressed += size;
    }
    const std::uint64_t dataOpen = listOpen + listBytes;
    if (totalCompressed > fileEnd - fileOffset - dataOpen) {
        error = "NCZBLOCK 分块数据越过容器边界";
        return false;
    }
    out.streamOffset = fileOffset + listOpen; // unused in block mode; kept for diagnostics
    return true;
}

namespace ncz_detail {
inline void cryptAt(const std::array<std::uint8_t, 16>& key,
                    const std::array<std::uint8_t, 16>& counter,
                    std::uint64_t offset, std::uint8_t* data, std::size_t size) {
    if (!size) return;
#ifdef NTREAM_SWITCH
    std::uint8_t ctr[16];
    std::memcpy(ctr, counter.data(), 8);
    const std::uint64_t block = offset >> 4;
    for (int i = 0; i < 8; ++i)
        ctr[8 + i] = static_cast<std::uint8_t>(block >> (56 - i * 8));
    Aes128CtrContext ctx{};
    aes128CtrContextCreate(&ctx, key.data(), ctr);
    const auto skip = static_cast<std::size_t>(offset & 15);
    if (skip) {
        u8 dummy[16]{};
        aes128CtrCrypt(&ctx, dummy, dummy, skip);
    }
    aes128CtrCrypt(&ctx, data, data, size);
#else
    aes128CtrCryptAt(key.data(), counter.data(), offset, data, size);
#endif
}
} // namespace ncz_detail

// Streaming reader producing the original NCA bytes (header copy + decompressed
// stream with NCZ section AES-CTR re-encryption) in sequential form.
class NczReader {
public:
    NczReader() = default;
    NczReader(const NczReader&) = delete;
    NczReader& operator=(const NczReader&) = delete;
    ~NczReader() { close(); }

    bool open(std::ifstream& file, std::uint64_t fileOffset, std::uint64_t compressedSize,
              std::uint64_t expectedSize, std::string& error) {
        close();
        error.clear();
        file_ = &file;
        base_ = fileOffset;
        end_ = fileOffset + compressedSize;
        if (!parseNczHeader(file, fileOffset, compressedSize, expectedSize, info_, error)) {
            file_ = nullptr;
            return false;
        }
        header_.resize(0x4000);
        if (!ncz_detail::readAt(file, base_, header_.data(), header_.size())) {
            error = "NCZ 头部读取失败";
            file_ = nullptr;
            return false;
        }
        outPos_ = 0;
        if (info_.blockMode) {
            dctx_ = ZSTD_createDCtx();
            if (!dctx_) {
                error = "无法创建 zstd 解压上下文";
                file_ = nullptr;
                return false;
            }
            const std::uint64_t listOpen = 0x4010 + info_.sections.size() * 64 + 24;
            const std::uint64_t dataOpen = listOpen + std::uint64_t(info_.blockCount) * 4;
            blockDataPos_ = base_ + dataOpen;
        } else {
            dstream_ = ZSTD_createDStream();
            if (!dstream_ || ZSTD_isError(ZSTD_initDStream(dstream_))) {
                error = "无法创建 zstd 流式解压上下文";
                close();
                return false;
            }
            inBuf_.resize(ZSTD_DStreamInSize());
            zstdReadPos_ = info_.streamOffset;
            inPos_ = 0;
            inSize_ = 0;
            inputEnded_ = false;
        }
        return true;
    }

    std::uint64_t ncaSize() const { return info_.ncaSize; }
    std::uint64_t position() const { return outPos_; }
    const NczInfo& info() const { return info_; }
    bool blockMode() const { return info_.blockMode; }

    bool read(std::uint8_t* out, std::size_t maxSize, std::size_t& got, std::string& error) {
        got = 0;
        error.clear();
        if (!file_) {
            error = "NCZ 未打开";
            return false;
        }
        while (got < maxSize && outPos_ < info_.ncaSize) {
            const auto want = static_cast<std::size_t>(
                std::min<std::uint64_t>(maxSize - got, info_.ncaSize - outPos_));
            if (outPos_ < 0x4000) {
                const auto take = static_cast<std::size_t>(
                    std::min<std::uint64_t>(want, 0x4000 - outPos_));
                std::memcpy(out + got, header_.data() + outPos_, take);
                outPos_ += take;
                got += take;
                continue;
            }
            if (info_.blockMode) {
                if (!produceBlock(out + got, want, error)) return false;
            } else {
                if (!produceSolid(out + got, want, error)) return false;
            }
            applySections(out + got, outPos_, want);
            outPos_ += want;
            got += want;
        }
        return true;
    }

    void close() {
        if (dstream_) {
            ZSTD_freeDStream(dstream_);
            dstream_ = nullptr;
        }
        if (dctx_) {
            ZSTD_freeDCtx(dctx_);
            dctx_ = nullptr;
        }
        file_ = nullptr;
        header_.clear();
        inBuf_.clear();
        blockBuf_.clear();
        compBuf_.clear();
        info_ = NczInfo{};
        outPos_ = 0;
        inPos_ = inSize_ = 0;
        inputEnded_ = false;
        zstdReadPos_ = 0;
        blockIndex_ = 0;
        blockPos_ = blockLen_ = 0;
        blockDataPos_ = 0;
    }

private:
    bool produceSolid(std::uint8_t* dst, std::size_t len, std::string& error) {
        std::size_t produced = 0;
        while (produced < len) {
            if (inPos_ == inSize_) {
                if (inputEnded_ || zstdReadPos_ >= end_) {
                    error = "NCZ 压缩流提前结束";
                    return false;
                }
                const auto remaining = end_ - zstdReadPos_;
                const auto want = static_cast<std::size_t>(
                    std::min<std::uint64_t>(inBuf_.size(), remaining));
                if (!ncz_detail::readAt(*file_, zstdReadPos_, inBuf_.data(), want)) {
                    error = "NCZ 压缩数据读取失败";
                    return false;
                }
                zstdReadPos_ += want;
                inPos_ = 0;
                inSize_ = want;
                if (zstdReadPos_ >= end_) inputEnded_ = true;
            }
            ZSTD_inBuffer in{inBuf_.data(), inSize_, inPos_};
            ZSTD_outBuffer out{dst, len, produced};
            const std::size_t ret = ZSTD_decompressStream(dstream_, &out, &in);
            inPos_ = in.pos;
            produced = out.pos;
            if (ZSTD_isError(ret)) {
                error = std::string("NCZ zstd 解压失败: ") + ZSTD_getErrorName(ret);
                return false;
            }
            if (produced == len) return true;
            if (inPos_ == inSize_ && inputEnded_) {
                error = "NCZ 解压数据长度不足";
                return false;
            }
        }
        return true;
    }

    bool produceBlock(std::uint8_t* dst, std::size_t len, std::string& error) {
        std::size_t produced = 0;
        while (produced < len) {
            if (blockPos_ == blockLen_) {
                if (!loadBlock(error)) return false;
            }
            const auto take = std::min(len - produced, blockLen_ - blockPos_);
            std::memcpy(dst + produced, blockBuf_.data() + blockPos_, take);
            blockPos_ += take;
            produced += take;
        }
        return true;
    }

    bool loadBlock(std::string& error) {
        if (blockIndex_ >= info_.compressedBlockSizes.size()) {
            error = "NCZ 分块数据不足";
            return false;
        }
        const std::uint64_t blockSize = 1ULL << info_.blockSizeExponent;
        std::uint64_t decSize = blockSize;
        if (blockIndex_ + 1 == info_.compressedBlockSizes.size()) {
            const std::uint64_t remainder = info_.decompressedSize % blockSize;
            if (remainder > 0) decSize = remainder;
        }
        if (decSize == 0 || decSize > blockSize) {
            error = "NCZ 分块解压大小无效";
            return false;
        }
        const std::uint32_t compSize = info_.compressedBlockSizes[blockIndex_];
        if (compSize == 0 || compSize > decSize) {
            error = "NCZ 分块压缩大小无效";
            return false;
        }
        if (compSize > end_ - blockDataPos_) {
            error = "NCZ 分块越过文件边界";
            return false;
        }
        try {
            blockBuf_.resize(static_cast<std::size_t>(decSize));
        } catch (...) {
            error = "内存不足，无法解压 NCZ 分块";
            return false;
        }
        if (compSize < decSize) {
            try {
                compBuf_.resize(compSize);
            } catch (...) {
                error = "内存不足，无法读取 NCZ 分块";
                return false;
            }
            if (!ncz_detail::readAt(*file_, blockDataPos_, compBuf_.data(), compSize)) {
                error = "NCZ 分块数据读取失败";
                return false;
            }
            const std::size_t result = ZSTD_decompressDCtx(
                dctx_, blockBuf_.data(), blockBuf_.size(), compBuf_.data(), compSize);
            if (ZSTD_isError(result)) {
                error = std::string("NCZ 分块解压失败: ") + ZSTD_getErrorName(result);
                return false;
            }
            if (result != decSize) {
                error = "NCZ 分块解压长度不符";
                return false;
            }
        } else if (!ncz_detail::readAt(*file_, blockDataPos_, blockBuf_.data(), compSize)) {
            error = "NCZ 未压缩分块读取失败";
            return false;
        }
        blockDataPos_ += compSize;
        blockPos_ = 0;
        blockLen_ = static_cast<std::size_t>(decSize);
        ++blockIndex_;
        return true;
    }

    void applySections(std::uint8_t* data, std::uint64_t absPos, std::size_t len) {
        const std::uint64_t hi = absPos + len;
        for (const auto& section : info_.sections) {
            if (!section.encrypted()) continue;
            const std::uint64_t sectionEnd = section.offset + section.size;
            if (sectionEnd <= absPos || section.offset >= hi) continue;
            const std::uint64_t lo2 = std::max(absPos, section.offset);
            const std::uint64_t hi2 = std::min(hi, sectionEnd);
            ncz_detail::cryptAt(section.key, section.counter, lo2, data + (lo2 - absPos),
                                static_cast<std::size_t>(hi2 - lo2));
        }
    }

    std::ifstream* file_ = nullptr;
    std::uint64_t base_ = 0;
    std::uint64_t end_ = 0;
    NczInfo info_{};
    std::vector<std::uint8_t> header_;
    std::uint64_t outPos_ = 0;

    ZSTD_DStream* dstream_ = nullptr;
    std::vector<std::uint8_t> inBuf_;
    std::uint64_t zstdReadPos_ = 0;
    std::size_t inPos_ = 0;
    std::size_t inSize_ = 0;
    bool inputEnded_ = false;

    ZSTD_DCtx* dctx_ = nullptr;
    std::vector<std::uint8_t> blockBuf_;
    std::vector<std::uint8_t> compBuf_;
    std::uint64_t blockDataPos_ = 0;
    std::size_t blockIndex_ = 0;
    std::size_t blockPos_ = 0;
    std::size_t blockLen_ = 0;
};

} // namespace ntream
