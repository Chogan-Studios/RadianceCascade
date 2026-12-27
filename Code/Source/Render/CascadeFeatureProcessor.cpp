#include <RadianceCascade/Render/CascadeFeatureProcessor.h>
#include "CascadeBakeTour.h"
#include "CascadeWorldBake.h"
#include <Atom/RPI.Public/PipelinePassChanges.h>
#include <Atom/RPI.Public/RenderPipeline.h>
#include <Atom/RPI.Public/Scene.h>
#include <Atom/RPI.Public/View.h>
#include <Atom/RPI.Public/Image/ImageSystemInterface.h>
#include <Atom/RPI.Public/Pass/PassSystemInterface.h>
#include <Atom/RPI.Public/Pass/PassFilter.h>
#include <Atom/RPI.Reflect/Pass/PassRequest.h>
#include <AzCore/Component/TickBus.h>
#include <AzCore/Serialization/SerializeContext.h>
#include <AzCore/IO/Path/Path.h>
#include <AzCore/std/algorithm.h>
#include <AzFramework/API/ApplicationAPI.h>

namespace RadianceCascade
{
    void ScreenSpaceProbeGrid::Update(const AZ::Matrix4x4& viewProj) { m_viewProj = viewProj; }
    
    AZ::Vector3 ScreenSpaceProbeGrid::WorldToGrid([[maybe_unused]] const AZ::Vector3& worldPos, [[maybe_unused]] uint32_t cascade) const { return worldPos; }
    uint32_t ScreenSpaceProbeGrid::GetGridSize([[maybe_unused]] uint32_t cascade) const { return 64; }
    float ScreenSpaceProbeGrid::GetSpacing([[maybe_unused]] uint32_t cascade) const { return r_rc_probeSpacing * (1 << cascade); }

    void CascadeFeatureProcessor::Reflect(AZ::ReflectContext* context)
    {
        if (auto* serialize = azrtti_cast<AZ::SerializeContext*>(context))
        {
            serialize->Class<CascadeFeatureProcessor, RadianceCascadeFeatureProcessorInterface>()->Version(1);
        }
    }

    namespace
    {
        constexpr uint32_t CoverFrames = 30;
        constexpr float FadeInSeconds = 0.4f;
        constexpr uint32_t MaxUncoveredFrames = 300;

        // The key and the console command have no scene to ask, so remember the one in use
        CascadeFeatureProcessor* s_active = nullptr;

        void r_rc_bake([[maybe_unused]] const AZ::ConsoleCommandContainer& arguments)
        {
            if (s_active) s_active->StartBake();
        }
        AZ_CONSOLEFREEFUNC(r_rc_bake, AZ::ConsoleFunctorFlags::Null, "Captures the surfaces of the current level, so that the light is there from the start. Moves the camera while it runs");
    }

    CascadeFeatureProcessor::CascadeFeatureProcessor() = default;
    CascadeFeatureProcessor::~CascadeFeatureProcessor() = default;

    void CascadeFeatureProcessor::Activate()
    {
        UpdateSettings();
    }

    bool CascadeFeatureProcessor::UpdateSettings()
    {
        const float spacing = GetProbeSpacing();
        for (uint32_t i = 0; i < MaxCascadeLevels; ++i)
        {
            m_levels[i].m_spacing = spacing * static_cast<float>(1u << i);
            m_levels[i].m_intervalStart = i == 0 ? 0.0f : spacing * static_cast<float>(1u << (i - 1));
            m_levels[i].m_intervalEnd = spacing * static_cast<float>(1u << i);
            m_levels[i].m_probeGridSize = i == 0 ? VolumeProbesXY : AZStd::max(VolumeProbesXY >> i, 1u) + 3;
        }

        // Enough bricks to reach the radius from anywhere within the middle one
        const int32_t halfWindow = static_cast<int32_t>(AZStd::ceil(GetRefreshRadius() / GetBrickSize().GetX()));
        const int32_t worldBricksXY = AZStd::min(halfWindow * 2 + 1, MaxWorldBricksXY);
        const bool worldChanged = worldBricksXY != m_worldBricksXY;
        m_worldBricksXY = worldBricksXY;
        if (worldChanged || spacing != m_worldSpacing)
        {
            m_worldSpacing = spacing;
            if (worldChanged) m_worldImages.fill({});
            ResetWorld();
        }

        const uint32_t cascadeCount = AZStd::clamp<uint32_t>(r_rc_cascadeCount, 1, MaxCascadeLevels);
        const int32_t view = m_isBaking ? 0 : static_cast<int32_t>(r_rc_debugView);
        const uint32_t debugCascade = view >= 1 && view <= static_cast<int32_t>(MaxCascadeLevels)
            ? AZStd::min(static_cast<uint32_t>(view - 1), cascadeCount - 1)
            : 0;

        const bool isSwitchedOn = r_rc_mode != 0;
        const bool changed = worldChanged || isSwitchedOn != m_isSwitchedOn || cascadeCount != m_cascadeCount || debugCascade != m_debugCascade;
        if (changed) m_isTracing = false;
        m_isSwitchedOn = isSwitchedOn;
        m_cascadeCount = cascadeCount;
        m_debugCascade = debugCascade;
        return changed;
    }

    void CascadeFeatureProcessor::Deactivate() 
    { 
        ReleaseResources(); 
    }

    void CascadeFeatureProcessor::Enable()
    {
        if (m_isEnabled) return;
        m_isEnabled = true;
        s_active = this;
        UpdateSettings();
        if (r_rc_mode == 1) m_probeGrid = AZStd::make_unique<ScreenSpaceProbeGrid>();
        AllocateResources();

        AZ_Printf("RadianceCascade", "Feature Processor Enabled. Triggering pipeline rebuild.");
        MarkPipelinesForRebuild();
    }

    void CascadeFeatureProcessor::Disable()
    {
        if (!m_isEnabled) return;
        m_isEnabled = false;
        if (s_active == this) s_active = nullptr;
        AbortBake();
        ReleaseResources();
        m_probeGrid.reset();

        AZ_Printf("RadianceCascade", "Feature Processor Disabled. Triggering pipeline rebuild.");
        MarkPipelinesForRebuild();
    }

    // TryApplyRenderPipelineChanges() is a no-op once the scene has modified a pipeline.
    // Marking it rebuilds the pipeline next frame, which calls AddRenderPasses() again.
    void CascadeFeatureProcessor::MarkPipelinesForRebuild()
    {
        if (auto* scene = GetParentScene())
        {
            for (auto& pipeline : scene->GetRenderPipelines())
            {
                pipeline->MarkPipelinePassChanges(AZ::RPI::PipelinePassChanges::PipelineChangedByFeatureProcessor);
            }
        }
    }

    void CascadeFeatureProcessor::AllocateResources()
    {
        auto* pool = AZ::RPI::ImageSystemInterface::Get()->GetSystemAttachmentPool().get();
        if (!pool) return;

        for (uint32_t i = 0; i < MaxCascadeLevels; ++i)
        {
            if (!m_isSwitchedOn || i >= m_cascadeCount)
            {
                m_radianceImages[i] = {};
                continue;
            }
            if (m_radianceImages[i]) continue;

            const uint32_t probesZ = i == 0 ? VolumeProbesZ : AZStd::max(VolumeProbesZ >> i, 1u) + 3;
            const uint32_t sliceSize = m_levels[i].m_probeGridSize * AZStd::min(BaseRayTile << i, MaxRayTile);
            const uint32_t sliceRows = (probesZ + AtlasSlicesPerRow - 1) / AtlasSlicesPerRow;

            AZ::RHI::ImageDescriptor desc;
            desc.m_bindFlags = AZ::RHI::ImageBindFlags::ShaderReadWrite;
            desc.m_dimension = AZ::RHI::ImageDimension::Image2D;
            desc.m_size = AZ::RHI::Size(sliceSize * AtlasSlicesPerRow, sliceSize * sliceRows, 1);
            desc.m_format = AZ::RHI::Format::R16G16B16A16_FLOAT;
            desc.m_arraySize = 1;
            desc.m_mipLevels = 1;

            AZ::RPI::CreateAttachmentImageRequest req;
            req.m_imageDescriptor = desc;
            req.m_imageName = AZ::Name(AZStd::string::format("CascadeRadiance_L%u", i));
            req.m_isUniqueName = false;
            req.m_imagePool = pool;
            m_radianceImages[i] = AZ::RPI::AttachmentImage::Create(req);
        }

        if (m_radianceImages[m_debugCascade] && (!m_debugImage || m_debugImageLevel != m_debugCascade))
        {
            AZ::RPI::CreateAttachmentImageRequest req;
            req.m_imageDescriptor = m_radianceImages[m_debugCascade]->GetDescriptor();
            req.m_imageName = AZ::Name("CascadeDebugCopy");
            req.m_isUniqueName = false;
            req.m_imagePool = pool;
            m_debugImage = AZ::RPI::AttachmentImage::Create(req);
            m_debugImageLevel = m_debugCascade;
        }

        // Kept while the cascades are switched off, so that the cooked light is still there afterwards
        const char* worldNames[WorldImageCount] = {
            "CascadeWorldPosX", "CascadeWorldNegX", "CascadeWorldPosY", "CascadeWorldNegY", "CascadeWorldPosZ", "CascadeWorldNegZ", "CascadeWorldVoxels" };
        for (uint32_t i = 0; i < WorldImageCount; ++i)
        {
            if (m_worldImages[i]) continue;

            const bool isVoxels = i == WorldImageCount - 1;
            const uint32_t scale = isVoxels ? VoxelsPerProbe : 1;
            const uint32_t sizeXY = static_cast<uint32_t>(m_worldBricksXY) * VolumeProbesXY * scale;
            AZ::RPI::CreateAttachmentImageRequest req;
            req.m_imageDescriptor = AZ::RHI::ImageDescriptor::Create3D(
                AZ::RHI::ImageBindFlags::ShaderReadWrite, sizeXY, sizeXY, WorldLayers * VolumeProbesZ * scale,
                isVoxels ? AZ::RHI::Format::R32_UINT : AZ::RHI::Format::R16G16B16A16_FLOAT);
            req.m_imageName = AZ::Name(worldNames[i]);
            req.m_isUniqueName = false;
            req.m_imagePool = pool;
            m_worldImages[i] = AZ::RPI::AttachmentImage::Create(req);
        }
    }

    void CascadeFeatureProcessor::ReleaseResources()
    {
        m_radianceImages.fill({});
        m_worldImages.fill({});
        m_debugImage = {};
        ResetWorld();
    }

    void CascadeFeatureProcessor::Simulate([[maybe_unused]] const FeatureProcessor::SimulatePacket& packet)
    {
        if (!m_isEnabled) return;

        if (UpdateSettings())
        {
            AZ_Printf("RadianceCascade", "Settings changed: %u cascades. Triggering pipeline rebuild.", m_isSwitchedOn ? m_cascadeCount : 0);
            AllocateResources();
            MarkPipelinesForRebuild();
        }

        UpdateLevel();
        ScheduleUpdates();

        if (m_isBaking && !m_isSwitchedOn) AbortBake();
        if (m_isBaking)
        {
            // This can run on a worker thread that the main thread waits for, and only the main thread may move the camera
            AZ::SystemTickBus::QueueFunction([]() { if (s_active && s_active->m_isBaking) s_active->UpdateBake(); });
        }
        else if (m_coverFrames > 0)
        {
            --m_coverFrames;
        }

        if (!m_probeGrid) return;
        m_probeGrid->Update(AZ::Matrix4x4::CreateIdentity());
    }

    void CascadeFeatureProcessor::Render([[maybe_unused]] const FeatureProcessor::RenderPacket& packet) {}

    void CascadeFeatureProcessor::AddRenderPasses(AZ::RPI::RenderPipeline* renderPipeline)
    {
        if (!m_isEnabled || !m_isSwitchedOn) return;
        
        AZ_Printf("RadianceCascade", "AddRenderPasses called for pipeline: %s", renderPipeline->GetId().GetCStr());

        auto* passSystem = AZ::RPI::PassSystemInterface::Get();
        if (!passSystem) return;

        // The passes read the resolved depth and draw the debug view over the final image, so skip
        // pipelines without those (e.g. cubemap captures).
        for (const char* required : { "DepthPrePass", "OpaquePass", "PostProcessPass" })
        {
            if (!renderPipeline->FindFirstPass(AZ::Name(required)))
            {
                AZ_Printf("RadianceCascade", "Skipping pipeline %s: it has no %s.", renderPipeline->GetId().GetCStr(), required);
                return;
            }
        }

        struct Connection
        {
            const char* m_slot;
            AZStd::string m_sourcePass;
            const char* m_sourceSlot;
        };

        auto insertPass = [&](const char* templateName, const AZStd::string& passName, const AZStd::string& afterPass,
                              std::initializer_list<Connection> connections)
        {
            AZ::Name name(passName);
            if (passSystem->FindFirstPass(AZ::RPI::PassFilter::CreateWithPassName(name, renderPipeline)))
                return; // Already inserted

            AZ::RPI::PassRequest req;
            req.m_passName = name;
            req.m_templateName = templateName;
            for (const Connection& connection : connections)
            {
                req.AddInputConnection(AZ::RPI::PassConnection{
                    AZ::Name(connection.m_slot),
                    AZ::RPI::PassAttachmentRef{ AZ::Name(connection.m_sourcePass), AZ::Name(connection.m_sourceSlot) } });
            }

            auto pass = passSystem->CreatePassFromRequest(&req);
            if (!pass)
            {
                AZ_Error("RadianceCascade", false, "Failed to create pass: %s (Template: %s)", passName.c_str(), templateName);
                return;
            }

            if (renderPipeline->AddPassAfter(pass, AZ::Name(afterPass)))
            {
                AZ_Printf("RadianceCascade", "Successfully inserted pass: %s after %s", passName.c_str(), afterPass.c_str());
            }
            else
            {
                AZ_Error("RadianceCascade", false, "Failed to insert pass %s after %s", passName.c_str(), afterPass.c_str());
            }
        };

        // These are siblings of OpaquePass rather than children, which lets them connect to DepthPrePass.
        // The passes attach the cascade and world images, and the outputs of the forward pass, in BuildInternal().
        const Connection depth{ "DepthInput", "DepthPrePass", "Depth" };

        AZStd::string previousPass = "OpaquePass";
        auto appendPass = [&](const char* templateName, const AZStd::string& passName, std::initializer_list<Connection> connections)
        {
            insertPass(templateName, passName, previousPass, connections);
            previousPass = passName;
        };
        auto levelName = [](const char* prefix, uint32_t level) { return AZStd::string::format("%s_C%u", prefix, level); };

        appendPass("CascadeWorldClearPassTemplate", "CascadeWorldClear", {});
        appendPass("CascadeVoxelEmptyPassTemplate", "CascadeVoxelEmpty", { depth });
        appendPass("CascadeVoxelWritePassTemplate", "CascadeVoxelWrite", { depth });
        for (uint32_t i = 0; i < m_cascadeCount; ++i)
        {
            appendPass("CascadeRayMarchPassTemplate", levelName("CascadeRayMarch", i), {});
        }

        // CascadeMerge_C<i> merges cascade i+1 into cascade i, so start from the coarsest pair
        for (uint32_t i = m_cascadeCount - 1; i-- > 0;)
        {
            appendPass("CascadeMergePassTemplate", levelName("CascadeMerge", i), {});
        }

        appendPass("CascadeCookPassTemplate", "CascadeCook", {});
        appendPass("CascadeDebugCopyPassTemplate", "CascadeDebugCopy", {});
        appendPass("CascadeResolvePassTemplate", "CascadeResolve", { depth });
        appendPass("CascadeCompositePassTemplate", "CascadeComposite", {
            { "Bounce", "CascadeResolve", "Output" },
            { "ColorInputOutput", "OpaquePass", "Output" } });

        insertPass("CascadeDebugPassTemplate", "CascadeDebug", "PostProcessPass", {
            { "ResolvedGI", "CascadeResolve", "Output" },
            depth,
            { "ColorInputOutput", "PostProcessPass", "Output" } });
    }

    AZ::Vector3 CascadeFeatureProcessor::GetBrickSize() const
    {
        return AZ::Vector3(float(VolumeProbesXY), float(VolumeProbesXY), float(VolumeProbesZ)) * GetProbeSpacing();
    }

    CascadeFeatureProcessor::Brick CascadeFeatureProcessor::BrickAt(const AZ::Vector3& position) const
    {
        const AZ::Vector3 brick = (position / GetBrickSize()).GetFloor();
        return { static_cast<int32_t>(brick.GetX()), static_cast<int32_t>(brick.GetY()), static_cast<int32_t>(brick.GetZ()) };
    }

    uint32_t CascadeFeatureProcessor::SlotIndex(const Brick& brick) const
    {
        return Wrap(brick.m_x, m_worldBricksXY) + m_worldBricksXY * (Wrap(brick.m_y, m_worldBricksXY) + m_worldBricksXY * Wrap(brick.m_z, WorldLayers));
    }

    void CascadeFeatureProcessor::ResetWorld()
    {
        const size_t slotCount = m_worldBricksXY * m_worldBricksXY * WorldLayers;
        m_worldSlots.clear();
        m_worldSlots.resize(slotCount);
        m_updateTimes.clear();
        m_updateTimes.resize(slotCount, -1.0);
        m_isShifted.clear();
        m_isShifted.resize(slotCount, 1);
        m_sweep = {};
        m_pendingUploads.clear();
        m_clearMask = {};
        m_isFilling = true;
        m_isTracing = false;
        m_isClearing = false;
        m_wasCleared = false;
    }

    // Loads what was baked for the level, when another one opens
    void CascadeFeatureProcessor::UpdateLevel()
    {
        auto* levelSystem = AzFramework::LevelSystemLifecycleInterface::Get();
        const char* currentLevel = levelSystem ? levelSystem->GetCurrentLevelName() : nullptr;
        if (!currentLevel) currentLevel = "";
        if (m_bake && m_levelName == currentLevel) return;

        m_levelName = currentLevel;
        AbortBake();
        m_bake = AZStd::make_unique<CascadeWorldBake>();
        ResetWorld();

        AZStd::string name(AZ::IO::PathView(m_levelName).Stem().Native());
        AZStd::to_lower(name.begin(), name.end());
        if (name.empty() || !r_rc_useBake) return;

        // Your own latest bake first, then the one that comes with the level
        for (const AZStd::string& path : { AZStd::string::format("@user@/RadianceCascade/%s.rcbake", name.c_str()),
                                           AZStd::string::format("@products@/levels/%s/%s.rcbake", name.c_str(), name.c_str()) })
        {
            if (!m_bake->Load(path, GetProbeSpacing())) continue;
            AZ_Printf("RadianceCascade", "Loaded %zu baked bricks from %s", m_bake->GetBrickCount(), path.c_str());
            return;
        }
        AZ_Printf("RadianceCascade", "%s has no bake. Light builds up as the camera sees it.", name.c_str());
    }

    void CascadeFeatureProcessor::StartBake()
    {
        if (!m_isEnabled || !m_isSwitchedOn || !m_bake || IsScreenCovered()) return;

        AZ_Printf("RadianceCascade", "Bake started. The screen stays plain until it is done.");
        r_rc_debugView = 0;
        m_isBaking = true;
        m_coverFrames = CoverFrames;
        m_uncoveredFrames = 0;
    }

    void CascadeFeatureProcessor::AbortBake()
    {
        if (!m_isBaking) return;
        AZ_Printf("RadianceCascade", "Bake stopped.");
        m_isBaking = false;
        m_coverFrames = CoverFrames;

        // Puts the camera back, which has to happen on the main thread
        AZ::SystemTickBus::QueueFunction([tour = m_bakeTour.release()]() { delete tour; });
    }

    void CascadeFeatureProcessor::UpdateBake()
    {
        // Never move the camera while the scene can be seen
        if (!m_wasCovered)
        {
            if (++m_uncoveredFrames < MaxUncoveredFrames) return;
            AZ_Error("RadianceCascade", false, "Bake refused: the screen can't be covered, and the moving camera would flash.");
            AbortBake();
            ResetWorld();
            return;
        }
        m_wasCovered = false;
        m_uncoveredFrames = 0;

        if (!m_bakeTour)
        {
            if (m_coverFrames > 0) --m_coverFrames;
            if (m_coverFrames > 0) return;
            m_bakeTour = AZStd::make_unique<CascadeBakeTour>();
            ResetWorld();
            return;
        }

        auto pipeline = GetParentScene()->GetDefaultRenderPipeline();
        const int32_t half = m_worldBricksXY / 2;
        CascadeBakeTour::Window window;
        window.m_firstBrick = { m_cameraBrick.m_x - half, m_cameraBrick.m_y - half, m_cameraBrick.m_z - WorldLayers / 2 };
        window.m_bricksXY = m_worldBricksXY;
        window.m_bricksZ = WorldLayers;
        window.m_probeSpacing = GetProbeSpacing();

        const auto state = m_bakeTour->Update(window, *pipeline);
        if (state != CascadeBakeTour::State::Done && state != CascadeBakeTour::State::Failed) return;

        if (state == CascadeBakeTour::State::Failed)
        {
            AZ_Error("RadianceCascade", false, "Bake failed: there is no camera to move, or the result could not be read back.");
        }
        else
        {
            AZStd::string name(AZ::IO::PathView(m_levelName).Stem().Native());
            AZStd::to_lower(name.begin(), name.end());
            const AZStd::string path = AZStd::string::format("@user@/RadianceCascade/%s.rcbake", name.c_str());
            *m_bake = m_bakeTour->GetResult();
            const bool isSaved = !name.empty() && m_bake->Save(path, GetProbeSpacing());
            AZ_Error("RadianceCascade", isSaved, "Could not save the bake to %s", path.c_str());
            if (isSaved) AZ_Printf("RadianceCascade", "Bake done: %zu bricks saved to %s", m_bake->GetBrickCount(), path.c_str());
        }
        m_bakeTour.reset();
        m_isBaking = false;
        m_coverFrames = CoverFrames; // Until the camera is back
        ResetWorld(); // Start over from the result
    }

    void CascadeFeatureProcessor::UploadBrick(const Brick& brick)
    {
        AZStd::vector<uint32_t> voxels;
        auto image = m_worldImages[WorldImageCount - 1];
        if (!image || !m_bake->GetBrick(brick.m_x, brick.m_y, brick.m_z, voxels)) return;

        constexpr uint32_t sizeXY = CascadeWorldBake::BrickSizeXY;
        constexpr uint32_t sizeZ = CascadeWorldBake::BrickSizeZ;
        AZ::RHI::ImageUpdateRequest request;
        request.m_image = image->GetRHIImage();
        request.m_sourceSubresourceLayout.Init(
            image->GetRHIImage()->GetDeviceMask(), AZ::RHI::GetImageSubresourceLayout(AZ::RHI::Size(sizeXY, sizeXY, 1), AZ::RHI::Format::R32_UINT));

        // One slice at a time. The DX12 backend only reserves staging memory for a single slice.
        for (uint32_t z = 0; z < sizeZ; ++z)
        {
            request.m_imageSubresourcePixelOffset = AZ::RHI::Origin(
                Wrap(brick.m_x, m_worldBricksXY) * sizeXY, Wrap(brick.m_y, m_worldBricksXY) * sizeXY, Wrap(brick.m_z, WorldLayers) * sizeZ + z);
            request.m_sourceData = voxels.data() + size_t(z) * sizeXY * sizeXY;
            image->UpdateImageContents(request);
        }
    }

    bool CascadeFeatureProcessor::IsWorking(Work work, uint32_t level) const
    {
        if (!m_isTracing) return false;
        if (m_bakeTour) return work == Work::Voxels;

        // Keeps the cost of the 4 frames about even. Merging starts at the coarsest cascade.
        uint32_t stage = 0;
        switch (work)
        {
        case Work::Voxels: stage = 0; break;
        case Work::RayMarch: stage = level >= 2 ? 0 : 1; break;
        case Work::Merge: stage = level >= 2 ? 1 : 3 - level; break;
        case Work::Cook: stage = 3; break;
        case Work::DebugCopy:
            if (!m_wasCameraTraced) return false;
            stage = 3;
            break;
        }
        return m_stageCount == 1 || stage == m_stage;
    }

    void CascadeFeatureProcessor::Trace(const AZStd::array<int32_t, 3>& firstProbe, bool isCamera)
    {
        m_volumeProbe = firstProbe;
        m_isTracing = true;
        m_wasCameraTraced = isCamera;
        m_stage = 0;
        m_stageCount = r_rc_spreadUpdates && !m_isFilling ? 4 : 1;
        ++m_frameIndex;
        if (isCamera) m_cameraVolumeProbe = firstProbe;
    }

    // Goes through every brick in the window. The ones near the camera take turns with the rest, so that both keep moving.
    bool CascadeFeatureProcessor::PickBrick(const AZ::Vector3& position, double now)
    {
        const AZ::Vector3 size = GetBrickSize();
        const float radius = GetRefreshRadius();
        uint32_t oldest[2] = { UINT32_MAX, UINT32_MAX }; // Near, far
        float oldestDistance[2] = {};
        bool isAnyNew = false;
        for (uint32_t i = 0; i < m_worldSlots.size(); ++i)
        {
            const Brick& brick = m_worldSlots[i];
            const AZ::Vector3 first = AZ::Vector3(float(brick.m_x), float(brick.m_y), float(brick.m_z)) * size;
            const float distance = position.GetDistance(position.GetClamp(first, first + size));
            const double time = m_updateTimes[i];
            const int32_t group = distance <= radius ? 0 : 1;
            isAnyNew |= time < 0.0;
            if (time >= 0.0 && now - time < r_rc_refreshInterval) continue;

            const uint32_t best = oldest[group];
            if (best == UINT32_MAX || time < m_updateTimes[best] || (time == m_updateTimes[best] && distance < oldestDistance[group]))
            {
                oldest[group] = i;
                oldestDistance[group] = distance;
            }
        }
        if (!isAnyNew) m_isFilling = false;

        m_isFarTurn = !m_isFarTurn;
        uint32_t picked = oldest[m_isFarTurn && !m_isFilling ? 1 : 0];
        if (picked == UINT32_MAX) picked = oldest[0] != UINT32_MAX ? oldest[0] : oldest[1];
        if (picked == UINT32_MAX) return false;

        m_updateTimes[picked] = now;
        const Brick& brick = m_worldSlots[picked];

        // Every other time, half a brick aside, so that no place is always at the side of a volume
        m_isShifted[picked] = !m_isShifted[picked];
        const int32_t shiftXY = m_isShifted[picked] ? int32_t(VolumeProbesXY / 2) : 0;
        const int32_t shiftZ = m_isShifted[picked] ? int32_t(VolumeProbesZ / 2) : 0;
        Trace({ brick.m_x * int32_t(VolumeProbesXY) + shiftXY, brick.m_y * int32_t(VolumeProbesXY) + shiftXY,
                brick.m_z * int32_t(VolumeProbesZ) + shiftZ }, false);
        return true;
    }

    // Light is only right if the empty space around it is known, so this runs ahead of the updates: everything at once
    // when starting over, then one row of bricks per frame.
    void CascadeFeatureProcessor::ScheduleSweep(bool isWholeWindow)
    {
        const int32_t half = m_worldBricksXY / 2;
        m_sweep.m_firstBrick = { m_cameraBrick.m_x - half, m_cameraBrick.m_y - half, m_cameraBrick.m_z - WorldLayers / 2 };
        m_sweep.m_bricks = { uint32_t(m_worldBricksXY), uint32_t(m_worldBricksXY), uint32_t(WorldLayers) };
        if (isWholeWindow) return;

        m_sweepRow = (m_sweepRow + 1) % (m_worldBricksXY * WorldLayers);
        m_sweep.m_firstBrick[1] += int32_t(m_sweepRow) % m_worldBricksXY;
        m_sweep.m_firstBrick[2] += int32_t(m_sweepRow) / m_worldBricksXY;
        m_sweep.m_bricks[1] = 1;
        m_sweep.m_bricks[2] = 1;
    }

    AZ::Vector3 CascadeFeatureProcessor::GetSweepOrigin() const
    {
        return AZ::Vector3(float(m_sweep.m_firstBrick[0]), float(m_sweep.m_firstBrick[1]), float(m_sweep.m_firstBrick[2])) * GetBrickSize();
    }

    AZStd::array<uint32_t, 3> CascadeFeatureProcessor::GetSweepSize() const
    {
        return { m_sweep.m_bricks[0] * VolumeProbesXY * VoxelsPerProbe, m_sweep.m_bricks[1] * VolumeProbesXY * VoxelsPerProbe,
                 m_sweep.m_bricks[2] * VolumeProbesZ * VoxelsPerProbe };
    }

    void CascadeFeatureProcessor::ScheduleUpdates()
    {
        m_sweep = {};
        if (m_wasCleared)
        {
            m_clearMask = {};
            m_isClearing = false;
            m_wasCleared = false;
        }

        auto* scene = GetParentScene();
        auto pipeline = scene ? scene->GetDefaultRenderPipeline() : nullptr;
        auto view = pipeline ? pipeline->GetDefaultView() : nullptr;
        if (!m_isSwitchedOn || !view || m_worldSlots.empty())
        {
            m_isTracing = false;
            return;
        }

        const AZ::Transform camera = view->GetCameraTransform();
        const AZ::Vector3 position = camera.GetTranslation();
        const AZ::Vector3 forward = camera.GetBasisY();
        const double now = AZStd::chrono::duration<double>(AZStd::chrono::steady_clock::now() - m_startTime).count();

        // Long frames, such as while a level loads, must not skip the fade
        const float elapsed = AZStd::min(static_cast<float>(now - m_lastTime), 0.05f);
        m_lastTime = now;
        m_shownAmount = m_isFilling ? 0.0f : AZStd::min(m_shownAmount + elapsed / FadeInSeconds, 1.0f);

        // Hand slots that fell out of the window to the bricks that came into it. A bake keeps the window in place.
        m_cameraBrick = BrickAt(m_bakeTour ? m_bakeTour->GetStart() : position);
        const int32_t half = m_worldBricksXY / 2;
        for (int32_t z = -(WorldLayers / 2); z <= WorldLayers / 2; ++z)
        {
            for (int32_t y = -half; y <= half; ++y)
            {
                for (int32_t x = -half; x <= half; ++x)
                {
                    const Brick brick{ m_cameraBrick.m_x + x, m_cameraBrick.m_y + y, m_cameraBrick.m_z + z };
                    const uint32_t index = SlotIndex(brick);
                    if (m_worldSlots[index] == brick) continue;
                    m_worldSlots[index] = brick;
                    m_updateTimes[index] = -1.0;
                    m_isShifted[index] = 1;
                    m_clearMask[index / 32] |= 1u << (index % 32);
                    m_isClearing = true;
                    if (!m_bakeTour && m_bake && m_bake->HasBrick(brick.m_x, brick.m_y, brick.m_z)) m_pendingUploads.push_back(brick);
                }
            }
        }

        // Bring in the baked surfaces once the slots are empty. All at once for a new level, and one per frame while moving.
        if (!m_isClearing && !m_pendingUploads.empty())
        {
            const size_t count = m_isFilling ? m_pendingUploads.size() : 1;
            for (size_t i = 0; i < count; ++i)
            {
                const Brick brick = m_pendingUploads.back();
                m_pendingUploads.pop_back();
                if (m_worldSlots[SlotIndex(brick)] == brick) UploadBrick(brick);
            }
        }
        if (m_isFilling && (m_isClearing || !m_pendingUploads.empty()))
        {
            m_isTracing = false;
            return;
        }

        // Nothing was traced since starting over
        const bool isFirst = m_isFilling && AZStd::all_of(m_updateTimes.begin(), m_updateTimes.end(), [](double time) { return time < 0.0; });

        // A bake knows the empty space already. While a level is still loading, the camera could see through walls that
        // are not there yet, and that would erase the baked surfaces behind them.
        const bool isBakeEnough = m_isFilling && m_bake && m_bake->GetBrickCount() > 0;
        if (!m_bakeTour && !isBakeEnough) ScheduleSweep(isFirst);

        // The camera's volume moves in steps of 4 probes, so that most cascades keep their probes in place
        const float spacing = GetProbeSpacing();
        auto centerProbe = [&](float coordinate) { return static_cast<int32_t>(AZStd::round(coordinate / (spacing * 4.0f))) * 4; };
        const AZStd::array<int32_t, 3> cameraProbe = {
            centerProbe(position.GetX()) - int32_t(VolumeProbesXY / 2),
            centerProbe(position.GetY()) - int32_t(VolumeProbesXY / 2),
            centerProbe(position.GetZ()) - int32_t(VolumeProbesZ / 2) };

        if (m_bakeTour)
        {
            ScheduleSweep(m_bakeTour->IsLookingAround());
            Trace(cameraProbe, true);

            return;
        }

        // Finish the current volume first
        if (m_isTracing && m_stage + 1 < m_stageCount)
        {
            ++m_stage;
            return;
        }
        m_isTracing = false;

        // The ray and grid views show the camera's volume, so keep that one up to date
        const int32_t debugView = r_rc_debugView;
        const bool isShown = (debugView >= 1 && debugView <= static_cast<int32_t>(MaxCascadeLevels)) || debugView == 10;

        // The camera's volume goes first when the camera moves or turns, but at most every other time
        const bool hasMoved = !position.IsClose(m_lastCamera.GetTranslation(), 0.25f) || forward.Dot(m_lastCamera.GetBasisY()) < 0.99f;
        if ((isShown || hasMoved) && !m_wasCameraTraced && !m_isFilling)
        {
            m_lastCamera = camera;
            Trace(cameraProbe, true);
            return;
        }

        m_wasCameraTraced = false;
        PickBrick(position, now);
    }

    AZ::Vector3 CascadeFeatureProcessor::GetVolumeOrigin() const
    {
        return AZ::Vector3(float(m_volumeProbe[0]), float(m_volumeProbe[1]), float(m_volumeProbe[2])) * GetProbeSpacing();
    }

    AZ::Vector3 CascadeFeatureProcessor::GetCameraVolumeOrigin() const
    {
        return AZ::Vector3(float(m_cameraVolumeProbe[0]), float(m_cameraVolumeProbe[1]), float(m_cameraVolumeProbe[2])) * GetProbeSpacing();
    }

    AZStd::array<uint32_t, 3> CascadeFeatureProcessor::GetVolumeTexel() const
    {
        const int32_t sizeXY = m_worldBricksXY * int32_t(VolumeProbesXY);
        return { uint32_t(Wrap(m_volumeProbe[0], sizeXY)), uint32_t(Wrap(m_volumeProbe[1], sizeXY)),
                 uint32_t(Wrap(m_volumeProbe[2], WorldLayers * int32_t(VolumeProbesZ))) };
    }

    AZ::Vector3 CascadeFeatureProcessor::GetWorldExtent() const
    {
        return GetBrickSize() * AZ::Vector3(float(m_worldBricksXY), float(m_worldBricksXY), float(WorldLayers));
    }

    AZ::Vector3 CascadeFeatureProcessor::GetWindowMin() const
    {
        const int32_t half = m_worldBricksXY / 2;
        return AZ::Vector3(float(m_cameraBrick.m_x - half), float(m_cameraBrick.m_y - half), float(m_cameraBrick.m_z - WorldLayers / 2)) * GetBrickSize();
    }

    AZ::Vector3 CascadeFeatureProcessor::GetWindowMax() const { return GetWindowMin() + GetWorldExtent(); }

    float CascadeFeatureProcessor::GetShownRadius() const
    {
        // The camera can be anywhere in the middle brick
        return GetBrickSize().GetX() * float(AZStd::max(m_worldBricksXY / 2, 1));
    }

    float CascadeFeatureProcessor::GetRefreshRadius() const
    {
        const float largest = GetBrickSize().GetX() * float(MaxWorldBricksXY / 2);
        if (m_isBaking) return largest;
        return AZStd::clamp(static_cast<float>(r_rc_refreshRadius), 1.0f, largest);
    }

    float CascadeFeatureProcessor::GetProbeSpacing() const
    {
        return AZStd::max(static_cast<float>(r_rc_probeSpacing), 0.01f);
    }

    const CascadeLevel& CascadeFeatureProcessor::GetLevel(uint32_t i) const { return m_levels[i]; }
    AZ::Data::Instance<AZ::RPI::AttachmentImage> CascadeFeatureProcessor::GetRadianceImage(uint32_t i) const { return m_radianceImages[i]; }
}
