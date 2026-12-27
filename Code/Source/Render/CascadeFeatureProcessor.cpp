#include <RadianceCascade/Render/CascadeFeatureProcessor.h>
#include <Atom/RPI.Public/PipelinePassChanges.h>
#include <Atom/RPI.Public/RenderPipeline.h>
#include <Atom/RPI.Public/Scene.h>
#include <Atom/RPI.Public/View.h>
#include <Atom/RPI.Public/Image/ImageSystemInterface.h>
#include <Atom/RPI.Public/Pass/PassSystemInterface.h>
#include <Atom/RPI.Public/Pass/PassFilter.h>
#include <Atom/RPI.Reflect/Pass/PassRequest.h>
#include <AzCore/Serialization/SerializeContext.h>
#include <AzCore/std/sort.h>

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
        const int32_t view = r_rc_debugView;
        const uint32_t debugCascade = view >= 1 && view <= static_cast<int32_t>(MaxCascadeLevels)
            ? AZStd::min(static_cast<uint32_t>(view - 1), cascadeCount - 1)
            : 0;

        const bool isSwitchedOn = r_rc_mode != 0;
        const bool changed = worldChanged || isSwitchedOn != m_isSwitchedOn || cascadeCount != m_cascadeCount || debugCascade != m_debugCascade;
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

        ScheduleUpdates();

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

    namespace
    {
        int32_t Wrap(int32_t value, int32_t size) { return ((value % size) + size) % size; }
    }

    uint32_t CascadeFeatureProcessor::SlotIndex(const Brick& brick) const
    {
        return Wrap(brick.m_x, m_worldBricksXY) + m_worldBricksXY * (Wrap(brick.m_y, m_worldBricksXY) + m_worldBricksXY * Wrap(brick.m_z, WorldLayers));
    }

    void CascadeFeatureProcessor::ResetWorld()
    {
        m_worldSlots.clear();
        m_worldSlots.resize(m_worldBricksXY * m_worldBricksXY * WorldLayers);
        m_refreshTiles.clear();
        m_tileRadius = 0.0f;
        m_clearMask = {};
        m_isTracing = false;
        m_isClearing = false;
        m_wasCleared = false;
    }

    void CascadeFeatureProcessor::ScheduleUpdates()
    {
        m_isTracing = false;
        if (m_wasCleared)
        {
            m_clearMask = {};
            m_isClearing = false;
            m_wasCleared = false;
        }

        auto* scene = GetParentScene();
        auto pipeline = scene ? scene->GetDefaultRenderPipeline() : nullptr;
        auto view = pipeline ? pipeline->GetDefaultView() : nullptr;
        if (!m_isSwitchedOn || !view || m_worldSlots.empty()) return;

        const AZ::Transform camera = view->GetCameraTransform();
        const AZ::Vector3 position = camera.GetTranslation();
        const AZ::Vector3 forward = camera.GetBasisY();
        const double now = AZStd::chrono::duration<double>(AZStd::chrono::steady_clock::now() - m_startTime).count();

        // Hand slots that fell out of the window to the bricks that came into it
        m_cameraBrick = BrickAt(position);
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
                    m_clearMask[index / 32] |= 1u << (index % 32);
                    m_isClearing = true;
                }
            }
        }

        // The volumes overlap by a quarter and fade out at the sides, see CascadeCook.azsl
        const float spacing = GetProbeSpacing();
        const float radius = GetRefreshRadius();
        if (m_refreshTiles.empty() || radius != m_tileRadius)
        {
            constexpr int32_t stepXY = VolumeProbesXY * 3 / 4;
            constexpr int32_t stepZ = VolumeProbesZ * 3 / 4;
            const int32_t reach = static_cast<int32_t>(AZStd::ceil(radius / (stepXY * spacing)));
            m_tileRadius = radius;
            m_refreshTiles.clear();
            m_refreshTiles.push_back({ { 0, 0, 0 } });
            for (int32_t z = -1; z <= 1; ++z)
            {
                for (int32_t y = -reach; y <= reach; ++y)
                {
                    for (int32_t x = -reach; x <= reach; ++x)
                    {
                        const float nearestX = AZStd::max(AZStd::abs(x) * stepXY - int32_t(VolumeProbesXY / 2), 0) * spacing;
                        const float nearestY = AZStd::max(AZStd::abs(y) * stepXY - int32_t(VolumeProbesXY / 2), 0) * spacing;
                        const bool isCamera = x == 0 && y == 0 && z == 0;
                        if (isCamera || nearestX * nearestX + nearestY * nearestY > radius * radius) continue;
                        m_refreshTiles.push_back({ { x * stepXY, y * stepXY, z * stepZ } });
                    }
                }
            }

            // Start with the closest ones
            auto distance = [](const RefreshTile& tile)
            {
                return tile.m_offset[0] * tile.m_offset[0] + tile.m_offset[1] * tile.m_offset[1] + tile.m_offset[2] * tile.m_offset[2];
            };
            AZStd::sort(m_refreshTiles.begin(), m_refreshTiles.end(),
                [&](const RefreshTile& a, const RefreshTile& b) { return distance(a) < distance(b); });
        }

        // The camera's volume moves in steps of 4 probes, so that most cascades keep their probes in place
        auto centerProbe = [&](float coordinate) { return static_cast<int32_t>(AZStd::round(coordinate / (spacing * 4.0f))) * 4; };
        const AZStd::array<int32_t, 3> cameraProbe = {
            centerProbe(position.GetX()) - int32_t(VolumeProbesXY / 2),
            centerProbe(position.GetY()) - int32_t(VolumeProbesXY / 2),
            centerProbe(position.GetZ()) - int32_t(VolumeProbesZ / 2) };
        auto trace = [&](RefreshTile& tile)
        {
            for (size_t i = 0; i < 3; ++i) m_volumeProbe[i] = cameraProbe[i] + tile.m_offset[i];
            tile.m_updateTime = now;
            m_isTracing = true;
            ++m_frameIndex;
            m_wasCameraTraced = &tile == &m_refreshTiles.front();
            if (m_wasCameraTraced)
            {
                m_lastCamera = camera;
                m_cameraVolumeProbe = m_volumeProbe;
            }
        };

        // The ray and grid views show the camera's volume, so keep that one up to date
        const int32_t debugView = r_rc_debugView;
        const bool isShown = (debugView >= 1 && debugView <= static_cast<int32_t>(MaxCascadeLevels)) || debugView == 10;

        // The camera's volume goes first when the camera moves or turns, but at most every other frame
        const bool hasMoved = !position.IsClose(m_lastCamera.GetTranslation(), 0.25f) || forward.Dot(m_lastCamera.GetBasisY()) < 0.99f;
        if ((isShown || hasMoved) && !m_wasCameraTraced)
        {
            trace(m_refreshTiles.front());
            return;
        }

        // Then refresh everything in the radius, one volume per frame, starting with the oldest
        m_wasCameraTraced = false;
        RefreshTile* oldest = nullptr;
        for (RefreshTile& tile : m_refreshTiles)
        {
            if (tile.m_updateTime >= 0.0 && now - tile.m_updateTime < r_rc_refreshInterval) continue;
            if (!oldest || tile.m_updateTime < oldest->m_updateTime) oldest = &tile;
        }
        if (oldest) trace(*oldest);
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

    float CascadeFeatureProcessor::GetRefreshRadius() const
    {
        const float largest = GetBrickSize().GetX() * float(MaxWorldBricksXY / 2);
        return AZStd::clamp(static_cast<float>(r_rc_refreshRadius), 1.0f, largest);
    }

    float CascadeFeatureProcessor::GetProbeSpacing() const
    {
        return AZStd::max(static_cast<float>(r_rc_probeSpacing), 0.01f);
    }

    const CascadeLevel& CascadeFeatureProcessor::GetLevel(uint32_t i) const { return m_levels[i]; }
    AZ::Data::Instance<AZ::RPI::AttachmentImage> CascadeFeatureProcessor::GetRadianceImage(uint32_t i) const { return m_radianceImages[i]; }
}
