#pragma once

#include "CascadeWorldBake.h"
#include <Atom/RPI.Public/Pass/AttachmentReadback.h>
#include <AzCore/Component/EntityId.h>
#include <AzCore/Math/Transform.h>
#include <AzCore/std/containers/set.h>
#include <AzCore/std/parallel/atomic.h>

namespace AZ::RPI
{
    class RenderPipeline;
}

namespace RadianceCascade
{
    //! Flies the active camera through every place it can get to, so that the voxels fill up with the surfaces of the level.
    //! Create, update and delete on the main thread. Works in rounds: visit all known places, read the voxels back, and find the places that came into sight.
    class CascadeBakeTour final
    {
    public:
        AZ_CLASS_ALLOCATOR(CascadeBakeTour, AZ::SystemAllocator);

        //! The part of the world that the voxel image holds. It wraps around, like a tiled texture.
        struct Window
        {
            AZStd::array<int32_t, 3> m_firstBrick;
            int32_t m_bricksXY = 0;
            int32_t m_bricksZ = 0;
            float m_probeSpacing = 0.0f;
        };

        enum class State
        {
            Visiting,
            Reading,
            Done,
            Failed
        };

        CascadeBakeTour();
        ~CascadeBakeTour(); //!< Puts the camera back

        //! Moves the camera on. Call once per frame, while the voxels follow the camera.
        State Update(const Window& window, AZ::RPI::RenderPipeline& pipeline);

        const AZ::Vector3& GetStart() const { return m_start; }
        //! The camera has arrived, so this is the frame to search for empty space
        bool IsLookingAround() const;
        const CascadeWorldBake& GetResult() const { return m_result; }

    private:
        void FindPlaces(const Window& window, const AZStd::vector<uint32_t>& voxels);
        void StoreResult(const Window& window, const AZStd::vector<uint32_t>& voxels);
        bool StartReading(AZ::RPI::RenderPipeline& pipeline);

        using Place = AZStd::array<int32_t, 3>;
        AZ::Vector3 GetPosition(const Place& place) const;

        AZ::EntityId m_camera;
        AZ::Transform m_cameraTransform = AZ::Transform::CreateIdentity();
        float m_cameraFov = 0.0f;
        AZ::Vector3 m_start = AZ::Vector3::CreateZero();

        AZStd::vector<Place> m_places;
        AZStd::set<Place> m_knownPlaces;
        size_t m_placeIndex = 0;
        uint32_t m_frame = 0;
        uint32_t m_round = 0;

        struct ReadbackData
        {
            AZStd::atomic_bool m_isFinished = false;
            AZStd::shared_ptr<AZStd::vector<uint8_t>> m_bytes;
        };
        AZStd::shared_ptr<AZ::RPI::AttachmentReadback> m_readback;
        AZStd::shared_ptr<ReadbackData> m_data;
        uint32_t m_readFrames = 0;
        CascadeWorldBake m_result;
    };
}
