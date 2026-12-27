#include "CascadeBakeTour.h"
#include <RadianceCascade/Render/CascadeCommon.h>
#include <Atom/RPI.Public/Pass/PassFilter.h>
#include <Atom/RPI.Public/Pass/PassSystemInterface.h>
#include <Atom/RPI.Public/RenderPipeline.h>
#include <AzCore/Component/TransformBus.h>
#include <AzFramework/Components/CameraBus.h>

namespace RadianceCascade
{
    AZ_CVAR(float, r_rc_bakeStep, 4.0f, nullptr, AZ::ConsoleFunctorFlags::Null, "Distance in metres between the places that a bake looks from. Smaller finds more hidden corners, but takes longer");

    namespace
    {
        // For each place: forward, left, back, right, down and up, each long enough for the camera to arrive and for all pixels
        constexpr uint32_t DirectionCount = 6;
        constexpr uint32_t FramesPerDirection = 4;
        constexpr int32_t PlaceLevels = 2;        // Heights to look from: the start and one step up
        constexpr float PlaceLevelHeight = 2.5f;
        constexpr float WideFovDegrees = 95.0f;   // So that 6 directions see everything
        constexpr uint32_t MaxRounds = 24;
        constexpr size_t MaxPlacesPerRound = 150;
        constexpr uint32_t MaxReadFrames = 600;

        AZ::Quaternion GetDirection(uint32_t direction)
        {
            if (direction < 4) return AZ::Quaternion::CreateRotationZ(AZ::Constants::HalfPi * float(direction));
            return AZ::Quaternion::CreateRotationX(direction == 4 ? -AZ::Constants::HalfPi : AZ::Constants::HalfPi);
        }

        // Looks up voxels by their place in the world
        struct VoxelReader
        {
            const CascadeBakeTour::Window& m_window;
            const AZStd::vector<uint32_t>& m_voxels;
            const int32_t m_sizeXY = m_window.m_bricksXY * int32_t(CascadeWorldBake::BrickSizeXY);
            const int32_t m_sizeZ = m_window.m_bricksZ * int32_t(CascadeWorldBake::BrickSizeZ);

            bool IsInside(int32_t x, int32_t y, int32_t z) const
            {
                const int32_t minX = m_window.m_firstBrick[0] * int32_t(CascadeWorldBake::BrickSizeXY);
                const int32_t minY = m_window.m_firstBrick[1] * int32_t(CascadeWorldBake::BrickSizeXY);
                const int32_t minZ = m_window.m_firstBrick[2] * int32_t(CascadeWorldBake::BrickSizeZ);
                return x >= minX && y >= minY && z >= minZ && x < minX + m_sizeXY && y < minY + m_sizeXY && z < minZ + m_sizeZ;
            }

            size_t Index(int32_t x, int32_t y, int32_t z) const
            {
                return Wrap(x, m_sizeXY) + size_t(m_sizeXY) * (Wrap(y, m_sizeXY) + size_t(m_sizeXY) * Wrap(z, m_sizeZ));
            }

            uint32_t Get(int32_t x, int32_t y, int32_t z) const { return m_voxels[Index(x, y, z)]; }
        };
    }

    CascadeBakeTour::CascadeBakeTour()
    {
        Camera::CameraSystemRequestBus::BroadcastResult(m_camera, &Camera::CameraSystemRequestBus::Events::GetActiveCamera);
        AZ::TransformBus::EventResult(m_cameraTransform, m_camera, &AZ::TransformBus::Events::GetWorldTM);
        Camera::CameraRequestBus::EventResult(m_cameraFov, m_camera, &Camera::CameraRequestBus::Events::GetFovDegrees);
        Camera::CameraRequestBus::Event(m_camera, &Camera::CameraRequestBus::Events::SetFovDegrees, WideFovDegrees);
        m_start = m_cameraTransform.GetTranslation();
        m_places.push_back({ 0, 0, 0 });
        m_knownPlaces.insert(m_places.front());
    }

    CascadeBakeTour::~CascadeBakeTour()
    {
        AZ::TransformBus::Event(m_camera, &AZ::TransformBus::Events::SetWorldTM, m_cameraTransform);
        if (m_cameraFov > 0.0f) Camera::CameraRequestBus::Event(m_camera, &Camera::CameraRequestBus::Events::SetFovDegrees, m_cameraFov);
    }

    AZ::Vector3 CascadeBakeTour::GetPosition(const Place& place) const
    {
        const float step = AZStd::max(static_cast<float>(r_rc_bakeStep), 1.0f);
        return m_start + AZ::Vector3(float(place[0]) * step, float(place[1]) * step, float(place[2]) * PlaceLevelHeight);
    }

    bool CascadeBakeTour::IsLookingAround() const
    {
        return m_frame % FramesPerDirection == FramesPerDirection - 1;
    }

    CascadeBakeTour::State CascadeBakeTour::Update(const Window& window, AZ::RPI::RenderPipeline& pipeline)
    {
        if (!m_camera.IsValid()) return State::Failed;

        if (m_data)
        {
            if (!m_data->m_isFinished) return ++m_readFrames > MaxReadFrames ? State::Failed : State::Reading;

            const size_t voxelCount = size_t(CascadeWorldBake::BrickVoxels) * window.m_bricksXY * window.m_bricksXY * window.m_bricksZ;
            if (!m_data->m_bytes || m_data->m_bytes->size() != voxelCount * sizeof(uint32_t)) return State::Failed;
            AZStd::vector<uint32_t> voxels;
            voxels.resize_no_construct(voxelCount);
            memcpy(voxels.data(), m_data->m_bytes->data(), m_data->m_bytes->size());
            m_data.reset();
            m_readback.reset();

            FindPlaces(window, voxels);
            ++m_round;
            AZ_Printf("RadianceCascade", "Bake: round %u done, %zu more places to look from", m_round, m_places.size());
            if (m_places.empty() || m_round >= MaxRounds)
            {
                StoreResult(window, voxels);
                return State::Done;
            }
        }

        if (m_placeIndex >= m_places.size())
        {
            if (!StartReading(pipeline)) return State::Failed;
            return State::Reading;
        }

        const uint32_t direction = m_frame / FramesPerDirection;
        AZ::TransformBus::Event(m_camera, &AZ::TransformBus::Events::SetWorldTM,
            AZ::Transform::CreateFromQuaternionAndTranslation(GetDirection(direction), GetPosition(m_places[m_placeIndex])));
        if (++m_frame == DirectionCount * FramesPerDirection)
        {
            m_frame = 0;
            ++m_placeIndex;
        }
        return State::Visiting;
    }

    bool CascadeBakeTour::StartReading(AZ::RPI::RenderPipeline& pipeline)
    {
        auto pass = AZ::RPI::PassSystemInterface::Get()->FindFirstPass(
            AZ::RPI::PassFilter::CreateWithPassName(AZ::Name("CascadeVoxelWrite"), &pipeline));
        if (!pass) return false;

        m_readFrames = 0;
        m_data = AZStd::make_shared<ReadbackData>();
        m_readback = AZStd::make_shared<AZ::RPI::AttachmentReadback>(AZ::RHI::ScopeId("CascadeBakeReadback"));
        m_readback->SetCallback([data = m_data](const AZ::RPI::AttachmentReadback::ReadbackResult& result)
        {
            if (result.m_state == AZ::RPI::AttachmentReadback::ReadbackState::Success) data->m_bytes = result.m_dataBuffer;
            data->m_isFinished = true;
        });
        return pass->ReadbackAttachment(m_readback, 0, AZ::Name("WorldVoxels"));
    }

    void CascadeBakeTour::FindPlaces(const Window& window, const AZStd::vector<uint32_t>& voxels)
    {
        const VoxelReader reader{ window, voxels };
        const float voxelSize = window.m_probeSpacing / float(VoxelsPerProbe);
        const int32_t clearance = AZStd::max(static_cast<int32_t>(0.3f / voxelSize), 1);

        // Known to be empty, with some room around it
        auto isFree = [&](const Place& place)
        {
            const AZ::Vector3 center = (GetPosition(place) / voxelSize).GetFloor();
            for (int32_t z = -clearance; z <= clearance; ++z)
            {
                for (int32_t y = -clearance; y <= clearance; ++y)
                {
                    for (int32_t x = -clearance; x <= clearance; ++x)
                    {
                        const int32_t voxel[3] = { int32_t(center.GetX()) + x, int32_t(center.GetY()) + y, int32_t(center.GetZ()) + z };
                        if (!reader.IsInside(voxel[0], voxel[1], voxel[2]) || reader.Get(voxel[0], voxel[1], voxel[2]) != 1) return false;
                    }
                }
            }
            return true;
        };

        m_places.clear();
        m_placeIndex = 0;
        const float step = AZStd::max(static_cast<float>(r_rc_bakeStep), 1.0f);
        const int32_t reach = static_cast<int32_t>(float(window.m_bricksXY * VolumeProbesXY) * window.m_probeSpacing / step) + 1;
        for (int32_t z = 0; z < PlaceLevels; ++z)
        {
            for (int32_t y = -reach; y <= reach; ++y)
            {
                for (int32_t x = -reach; x <= reach; ++x)
                {
                    const Place place{ x, y, z };
                    if (m_knownPlaces.contains(place) || !isFree(place)) continue;
                    m_knownPlaces.insert(place);
                    m_places.push_back(place);
                }
            }
        }

        // Open ground has a lot of places that all see the same, so look from fewer of them
        const size_t found = m_places.size();
        for (int32_t spacing = 2; m_places.size() > MaxPlacesPerRound && spacing <= 16; ++spacing)
        {
            AZStd::vector<Place> kept;
            for (const Place& place : m_places)
            {
                if (place[0] % spacing == 0 && place[1] % spacing == 0) kept.push_back(place);
            }
            if (kept.empty()) break;
            if (kept.size() <= MaxPlacesPerRound || spacing == 16) m_places = AZStd::move(kept);
        }
        if (m_places.size() < found) AZ_Printf("RadianceCascade", "Bake: looking from %zu of %zu places", m_places.size(), found);
    }

    void CascadeBakeTour::StoreResult(const Window& window, const AZStd::vector<uint32_t>& voxels)
    {
        const VoxelReader reader{ window, voxels };
        AZStd::vector<uint32_t> brick(CascadeWorldBake::BrickVoxels);
        constexpr int32_t sizeXY = CascadeWorldBake::BrickSizeXY;
        constexpr int32_t sizeZ = CascadeWorldBake::BrickSizeZ;
        for (int32_t bz = window.m_firstBrick[2]; bz < window.m_firstBrick[2] + window.m_bricksZ; ++bz)
        {
            for (int32_t by = window.m_firstBrick[1]; by < window.m_firstBrick[1] + window.m_bricksXY; ++by)
            {
                for (int32_t bx = window.m_firstBrick[0]; bx < window.m_firstBrick[0] + window.m_bricksXY; ++bx)
                {
                    for (int32_t z = 0; z < sizeZ; ++z)
                    {
                        for (int32_t y = 0; y < sizeXY; ++y)
                        {
                            const auto row = voxels.begin() + reader.Index(bx * sizeXY, by * sizeXY + y, bz * sizeZ + z);
                            AZStd::copy(row, row + sizeXY, brick.begin() + sizeXY * (y + sizeXY * z));
                        }
                    }
                    m_result.SetBrick(bx, by, bz, brick);
                }
            }
        }
    }
}
