#pragma once
#include <RadianceCascade/RadianceCascadeFeatureProcessorInterface.h>
#include <RadianceCascade/Render/ProbeGrid.h>
#include <Atom/RPI.Public/Image/AttachmentImage.h>
#include <AzCore/Math/Transform.h>
#include <AzCore/std/chrono/chrono.h>
#include <AzCore/std/containers/array.h>
#include <AzCore/std/containers/vector.h>
#include <AzCore/std/smart_ptr/unique_ptr.h>

namespace RadianceCascade
{
    class CascadeBakeTour;
    class CascadeWorldBake;

    class CascadeFeatureProcessor final 
        : public RadianceCascadeFeatureProcessorInterface
    {
    public:
        CascadeFeatureProcessor();
        ~CascadeFeatureProcessor() override;

        AZ_RTTI(CascadeFeatureProcessor, "{A3F7C29E-9B2D-4A1E-8F5E-6D7C1234ABCD}", RadianceCascadeFeatureProcessorInterface);
        AZ_CLASS_ALLOCATOR(CascadeFeatureProcessor, AZ::SystemAllocator);

        static void Reflect(AZ::ReflectContext* context);

        void Activate() override;
        void Deactivate() override;
        void Simulate(const FeatureProcessor::SimulatePacket& packet) override;
        void Render(const FeatureProcessor::RenderPacket& packet) override;
        void AddRenderPasses(AZ::RPI::RenderPipeline* renderPipeline) override;

        void Enable() override;
        void Disable() override;

        const CascadeLevel& GetLevel(uint32_t i) const override;
        AZ::Data::Instance<AZ::RPI::AttachmentImage> GetRadianceImage(uint32_t i) const override;

        float GetProbeSpacing() const;

        //! The light cooked into world space (see CascadeCook.azsl). It wraps around, like a tiled texture.
        AZ::Data::Instance<AZ::RPI::AttachmentImage> GetWorldImage(uint32_t i) const { return m_worldImages[i]; }
        AZ::Vector3 GetWorldExtent() const;
        AZ::Vector3 GetWindowMin() const;
        AZ::Vector3 GetWindowMax() const;
        int32_t GetWorldBricksXY() const { return m_worldBricksXY; }
        float GetRefreshRadius() const;

        //! How far the bounce light is shown
        float GetShownRadius() const;

        //! 0 while the window is being filled, because half of it would show as an edge. Then fades in to 1.
        float GetShownAmount() const { return m_shownAmount; }

        //! The work on a volume, in order. Spread over several frames to keep the frame rate even.
        enum class Work { Voxels, RayMarch, Merge, Cook, DebugCopy };
        bool IsWorking(Work work, uint32_t level) const;

        //! The part of the window that is searched for empty space this frame, in bricks
        struct Sweep
        {
            AZStd::array<int32_t, 3> m_firstBrick = {};
            AZStd::array<uint32_t, 3> m_bricks = {}; // 0 = none
        };
        AZ::Vector3 GetSweepOrigin() const;
        AZStd::array<uint32_t, 3> GetSweepSize() const; // In voxels

        //! Captures the surfaces of the current level and saves them. Takes over the camera while it runs.
        void StartBake();

        //! A bake jumps the camera around many times per second, which must never be visible: it is dangerous for people with
        //! photosensitive epilepsy. The debug pass covers the screen, and the camera only moves after a covered frame.
        bool IsScreenCovered() const { return m_isBaking || m_coverFrames > 0; }
        void OnScreenCovered() { m_wasCovered = true; }

        AZ::Vector3 GetVolumeOrigin() const;
        uint32_t GetFrameIndex() const { return m_frameIndex; } // Counts traced volumes
        AZStd::array<uint32_t, 3> GetVolumeTexel() const;

        //! The camera's own volume when it was last traced. The debug views show this one, from a copy of its cascade.
        AZ::Vector3 GetCameraVolumeOrigin() const;
        AZ::Data::Instance<AZ::RPI::AttachmentImage> GetDebugImage() const { return m_debugImage; }

        //! Bricks whose stored light has to be emptied, because they moved to another place in the world
        using ClearMask = AZStd::array<uint32_t, 8>;
        const ClearMask& GetClearMask() const { return m_clearMask; }
        bool IsClearing() const { return m_isClearing; }
        void OnWorldCleared() { m_wasCleared = true; }

        //! Number of cascades in the pass chain, from r_rc_cascadeCount clamped to [1, MaxCascadeLevels]
        uint32_t GetCascadeCount() const { return m_cascadeCount; }

        //! The cascade bound to the debug pass, from r_rc_debugView
        uint32_t GetDebugCascade() const { return m_debugCascade; }

    private:
        //! Reads the CVars. Returns true if the pass chain has to be rebuilt.
        bool UpdateSettings();
        void AllocateResources();
        void ReleaseResources();
        void MarkPipelinesForRebuild();

        struct Brick
        {
            int32_t m_x = INT32_MIN;
            int32_t m_y = 0;
            int32_t m_z = 0;
            bool operator==(const Brick& other) const { return m_x == other.m_x && m_y == other.m_y && m_z == other.m_z; }
        };
        AZ::Vector3 GetBrickSize() const;
        Brick BrickAt(const AZ::Vector3& position) const;
        uint32_t SlotIndex(const Brick& brick) const;
        void ResetWorld();
        //! Moves the window with the camera and picks the volume to trace this frame
        void ScheduleUpdates();

        bool m_isEnabled = false;    // A Radiance Cascade component is active
        bool m_isSwitchedOn = true; // r_rc_mode is not 0
        uint32_t m_cascadeCount = MaxCascadeLevels;
        uint32_t m_debugCascade = 0;
        AZStd::unique_ptr<ProbeGrid> m_probeGrid;
        AZStd::array<CascadeLevel, MaxCascadeLevels> m_levels;
        AZStd::array<AZ::Data::Instance<AZ::RPI::AttachmentImage>, MaxCascadeLevels> m_radianceImages;

        AZStd::array<AZ::Data::Instance<AZ::RPI::AttachmentImage>, WorldImageCount> m_worldImages;
        AZStd::vector<Brick> m_worldSlots;

        //! Refreshes one brick, or the volume around the camera
        void Trace(const AZStd::array<int32_t, 3>& firstProbe, bool isCamera);
        bool PickBrick(const AZ::Vector3& position, double now);
        void UpdateLevel();
        void UploadBrick(const Brick& brick);
        void UpdateBake(); // Main thread only
        void AbortBake();

        AZStd::vector<double> m_updateTimes; // Of each slot. Negative = not since it came into the window
        AZStd::vector<Brick> m_pendingUploads;
        AZStd::unique_ptr<CascadeWorldBake> m_bake;
        AZStd::unique_ptr<CascadeBakeTour> m_bakeTour;
        AZStd::string m_levelName;
        bool m_isBaking = false;     // From the request until the camera is back
        bool m_wasCovered = false;   // The last frame hid the scene
        uint32_t m_coverFrames = 0;  // Covered frames still to go before the bake starts, or after it ended
        uint32_t m_uncoveredFrames = 0;
        float m_shownAmount = 0.0f;
        double m_lastTime = 0.0;
        bool m_isFilling = true;  // The window was just emptied, so fill it as fast as possible
        bool m_isFarTurn = false;
        AZStd::vector<uint8_t> m_isShifted; // Per slot: whether its last update was half a brick aside
        Sweep m_sweep;
        uint32_t m_sweepRow = 0;
        void ScheduleSweep(bool isWholeWindow);
        uint32_t m_stage = 0;
        uint32_t m_stageCount = 1;
        AZStd::chrono::steady_clock::time_point m_startTime = AZStd::chrono::steady_clock::now();
        AZ::Transform m_lastCamera = AZ::Transform::CreateIdentity();
        Brick m_cameraBrick;
        AZ::Data::Instance<AZ::RPI::AttachmentImage> m_debugImage;
        uint32_t m_debugImageLevel = 0;
        AZStd::array<int32_t, 3> m_cameraVolumeProbe = {};
        AZStd::array<int32_t, 3> m_volumeProbe = {}; // World index of the traced volume's first probe
        ClearMask m_clearMask = {};
        int32_t m_worldBricksXY = 0;
        float m_worldSpacing = 0.0f;
        bool m_wasCameraTraced = false;
        uint32_t m_frameIndex = 0;
        bool m_isTracing = false;
        bool m_isClearing = false;
        bool m_wasCleared = false;
    };
}
