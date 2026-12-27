#include "CascadeWorldBake.h"
#include <RadianceCascade/Render/CascadeCommon.h>
#include <AzCore/Compression/Compression.h>
#include <AzCore/IO/FileIO.h>
#include <AzCore/IO/Path/Path.h>

namespace RadianceCascade
{
    static_assert(CascadeWorldBake::BrickSizeXY == VolumeProbesXY * VoxelsPerProbe && CascadeWorldBake::BrickSizeZ == VolumeProbesZ * VoxelsPerProbe);

    namespace
    {
        constexpr uint32_t FileMagic = 0x4B424352; // "RCBK"
        constexpr uint32_t FileVersion = 1;
        constexpr uint32_t MaxFileWords = 256u * 1024 * 1024; // 1 GB unpacked. Larger means that the file is damaged

        struct FileHeader
        {
            uint32_t m_magic = FileMagic;
            uint32_t m_version = FileVersion;
            float m_probeSpacing = 0.0f;
            uint32_t m_wordCount = 0; // Unpacked size of what follows
        };
    }

    uint64_t CascadeWorldBake::Key(int32_t x, int32_t y, int32_t z)
    {
        auto part = [](int32_t value) { return static_cast<uint64_t>(static_cast<uint32_t>(value) & 0x1FFFFF); };
        return part(x) | (part(y) << 21) | (part(z) << 42);
    }

    void CascadeWorldBake::Clear()
    {
        m_bricks.clear();
    }

    // Each block starts with (length << 1) | isRun. A run is followed by its value, anything else by the values themselves.
    void CascadeWorldBake::SetBrick(int32_t x, int32_t y, int32_t z, const AZStd::vector<uint32_t>& voxels)
    {
        AZ_Assert(voxels.size() == BrickVoxels, "Wrong brick size");
        AZStd::vector<uint32_t> packed;
        size_t i = 0;
        size_t literalStart = 0;
        auto flushLiterals = [&](size_t end)
        {
            if (end == literalStart) return;
            packed.push_back(static_cast<uint32_t>(end - literalStart) << 1);
            packed.insert(packed.end(), voxels.begin() + literalStart, voxels.begin() + end);
        };
        while (i < voxels.size())
        {
            size_t end = i + 1;
            while (end < voxels.size() && voxels[end] == voxels[i]) ++end;
            if (end - i >= 3)
            {
                flushLiterals(i);
                packed.push_back((static_cast<uint32_t>(end - i) << 1) | 1);
                packed.push_back(voxels[i]);
                literalStart = end;
            }
            i = end;
        }
        flushLiterals(voxels.size());

        const bool isUnseen = packed.size() == 2 && packed[1] == 0;
        if (isUnseen) m_bricks.erase(Key(x, y, z));
        else m_bricks[Key(x, y, z)] = AZStd::move(packed);
    }

    bool CascadeWorldBake::HasBrick(int32_t x, int32_t y, int32_t z) const
    {
        return m_bricks.contains(Key(x, y, z));
    }

    bool CascadeWorldBake::GetBrick(int32_t x, int32_t y, int32_t z, AZStd::vector<uint32_t>& voxels) const
    {
        const auto found = m_bricks.find(Key(x, y, z));
        if (found == m_bricks.end()) return false;

        const AZStd::vector<uint32_t>& packed = found->second;
        voxels.resize_no_construct(BrickVoxels);
        size_t out = 0;
        size_t i = 0;
        while (i < packed.size())
        {
            const size_t length = packed[i] >> 1;
            const bool isRun = (packed[i] & 1) != 0;
            ++i;
            if (length > BrickVoxels - out || i + (isRun ? 1 : length) > packed.size()) return false;
            if (isRun)
            {
                AZStd::fill_n(voxels.begin() + out, length, packed[i]);
                ++i;
            }
            else
            {
                AZStd::copy(packed.begin() + i, packed.begin() + i + length, voxels.begin() + out);
                i += length;
            }
            out += length;
        }
        return out == BrickVoxels;
    }

    bool CascadeWorldBake::Save(const AZStd::string& path, float probeSpacing) const
    {
        AZStd::vector<uint32_t> words;
        for (const auto& [key, packed] : m_bricks)
        {
            words.push_back(static_cast<uint32_t>(key));
            words.push_back(static_cast<uint32_t>(key >> 32));
            words.push_back(static_cast<uint32_t>(packed.size()));
            words.insert(words.end(), packed.begin(), packed.end());
        }

        AZ::ZLib zlib;
        zlib.StartCompressor(6);
        unsigned int remaining = static_cast<unsigned int>(words.size() * sizeof(uint32_t));
        AZStd::vector<uint8_t> compressed(zlib.GetMinCompressedBufferSize(remaining));
        const unsigned int compressedSize = zlib.Compress(
            words.data(), remaining, compressed.data(), static_cast<unsigned int>(compressed.size()), AZ::ZLib::FT_FINISH);
        zlib.StopCompressor();
        if (remaining != 0) return false;

        auto* fileIO = AZ::IO::FileIOBase::GetInstance();
        if (!fileIO) return false;
        fileIO->CreatePath(AZStd::string(AZ::IO::PathView(path).ParentPath().Native()).c_str());
        AZ::IO::HandleType file = AZ::IO::InvalidHandle;
        if (!fileIO->Open(path.c_str(), AZ::IO::OpenMode::ModeWrite | AZ::IO::OpenMode::ModeBinary, file)) return false;

        FileHeader header;
        header.m_probeSpacing = probeSpacing;
        header.m_wordCount = static_cast<uint32_t>(words.size());
        const bool isWritten = fileIO->Write(file, &header, sizeof(header)) && fileIO->Write(file, compressed.data(), compressedSize);
        fileIO->Close(file);
        return isWritten;
    }

    bool CascadeWorldBake::Load(const AZStd::string& path, float probeSpacing)
    {
        Clear();
        auto* fileIO = AZ::IO::FileIOBase::GetInstance();
        AZ::IO::HandleType file = AZ::IO::InvalidHandle;
        if (!fileIO || !fileIO->Exists(path.c_str()) || !fileIO->Open(path.c_str(), AZ::IO::OpenMode::ModeRead | AZ::IO::OpenMode::ModeBinary, file)) return false;

        FileHeader header;
        AZ::u64 fileSize = 0;
        fileIO->Size(file, fileSize);
        bool isRead = fileSize > sizeof(header) && fileSize < MaxFileWords && fileIO->Read(file, &header, sizeof(header), true);
        AZStd::vector<uint8_t> compressed;
        if (isRead)
        {
            compressed.resize_no_construct(fileSize - sizeof(header));
            isRead = fileIO->Read(file, compressed.data(), compressed.size(), true);
        }
        fileIO->Close(file);
        if (!isRead || header.m_magic != FileMagic || header.m_version != FileVersion || header.m_wordCount > MaxFileWords)
        {
            AZ_Warning("RadianceCascade", false, "%s is damaged or from another version. Bake the level again.", path.c_str());
            return false;
        }
        if (AZStd::abs(header.m_probeSpacing - probeSpacing) > 0.0001f)
        {
            AZ_Warning("RadianceCascade", false, "%s was baked with r_rc_probeSpacing %g, so it is not used.", path.c_str(), header.m_probeSpacing);
            return false;
        }

        AZStd::vector<uint32_t> words;
        words.resize_no_construct(header.m_wordCount);
        AZ::ZLib zlib;
        zlib.StartDecompressor();
        unsigned int remaining = static_cast<unsigned int>(words.size() * sizeof(uint32_t));
        zlib.Decompress(compressed.data(), static_cast<unsigned int>(compressed.size()), words.data(), remaining, AZ::ZLib::FT_FINISH);
        zlib.StopDecompressor();

        bool isValid = remaining == 0;
        for (size_t i = 0; isValid && i < words.size();)
        {
            isValid = words.size() - i >= 3 && words[i + 2] <= words.size() - i - 3;
            if (!isValid) break;
            const uint64_t key = words[i] | (static_cast<uint64_t>(words[i + 1]) << 32);
            const auto begin = words.begin() + i + 3;
            m_bricks[key] = AZStd::vector<uint32_t>(begin, begin + words[i + 2]);
            i += 3 + words[i + 2];
        }
        if (!isValid)
        {
            AZ_Warning("RadianceCascade", false, "%s is damaged. Bake the level again.", path.c_str());
            Clear();
        }
        return isValid;
    }
}
