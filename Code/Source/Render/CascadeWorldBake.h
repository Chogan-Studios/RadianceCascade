#pragma once

#include <AzCore/Memory/SystemAllocator.h>
#include <AzCore/std/containers/unordered_map.h>
#include <AzCore/std/containers/vector.h>
#include <AzCore/std/string/string.h>

namespace RadianceCascade
{
    //! The surfaces of a level, saved so that light can bounce off them before the camera has seen them.
    //! Holds the voxels of WorldVoxels.azsli in bricks the size of the traced volume. Bricks are compressed until they are needed.
    class CascadeWorldBake final
    {
    public:
        AZ_CLASS_ALLOCATOR(CascadeWorldBake, AZ::SystemAllocator);

        //! Voxels per brick
        static constexpr uint32_t BrickSizeXY = 128;
        static constexpr uint32_t BrickSizeZ = 32;
        static constexpr uint32_t BrickVoxels = BrickSizeXY * BrickSizeXY * BrickSizeZ;

        void Clear();
        bool IsEmpty() const { return m_bricks.empty(); }
        size_t GetBrickCount() const { return m_bricks.size(); }

        //! Ignores bricks that the camera saw nothing of
        void SetBrick(int32_t x, int32_t y, int32_t z, const AZStd::vector<uint32_t>& voxels);
        bool HasBrick(int32_t x, int32_t y, int32_t z) const;
        bool GetBrick(int32_t x, int32_t y, int32_t z, AZStd::vector<uint32_t>& voxels) const;

        bool Save(const AZStd::string& path, float probeSpacing) const;
        //! Fails if there is no such file, or if it was baked with another probe spacing
        bool Load(const AZStd::string& path, float probeSpacing);

    private:
        static uint64_t Key(int32_t x, int32_t y, int32_t z);
        AZStd::unordered_map<uint64_t, AZStd::vector<uint32_t>> m_bricks; // Run-length encoded
    };
}
