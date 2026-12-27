#include <RadianceCascade/Render/CascadeFeatureProcessor.h>
#include <Atom/RPI.Public/PipelinePassChanges.h>
#include <Atom/RPI.Public/RenderPipeline.h>
#include <Atom/RPI.Public/Scene.h>
#include <Atom/RPI.Public/Image/ImageSystemInterface.h>
#include <Atom/RPI.Public/Pass/PassSystemInterface.h>
#include <Atom/RPI.Public/Pass/PassFilter.h>
#include <Atom/RPI.Reflect/Pass/PassRequest.h>
#include <AzCore/Serialization/SerializeContext.h>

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
        float baseSpacing = r_rc_probeSpacing;
        for (uint32_t i = 0; i < MaxCascadeLevels; ++i)
        {
            m_levels[i].m_spacing = baseSpacing * (1 << i);
            m_levels[i].m_intervalStart = m_levels[i].m_spacing;
            m_levels[i].m_intervalEnd = m_levels[i].m_spacing * 2.0f;
            m_levels[i].m_probeGridSize = 32;
        }
    }

    void CascadeFeatureProcessor::Deactivate() 
    { 
        ReleaseResources(); 
    }

    void CascadeFeatureProcessor::Enable()
    {
        if (m_isEnabled) return;
        m_isEnabled = true;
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
            AZ::RHI::ImageDescriptor desc;
            desc.m_bindFlags = AZ::RHI::ImageBindFlags::ShaderReadWrite;
            desc.m_dimension = AZ::RHI::ImageDimension::Image2D;
            desc.m_size = AZ::RHI::Size(m_levels[i].m_probeGridSize * OctaTexW, m_levels[i].m_probeGridSize * OctaTexH, 1);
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
    }

    void CascadeFeatureProcessor::ReleaseResources() { m_radianceImages.fill({}); }

    void CascadeFeatureProcessor::Simulate([[maybe_unused]] const FeatureProcessor::SimulatePacket& packet)
    {
        if (!m_isEnabled || !m_probeGrid) return;
        m_probeGrid->Update(AZ::Matrix4x4::CreateIdentity());
    }

    void CascadeFeatureProcessor::Render([[maybe_unused]] const FeatureProcessor::RenderPacket& packet) {}

    void CascadeFeatureProcessor::AddRenderPasses(AZ::RPI::RenderPipeline* renderPipeline)
    {
        if (!m_isEnabled) return;
        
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
            const char* m_sourcePass;
            const char* m_sourceSlot;
        };

        auto insertPass = [&](const char* templateName, const char* passName, const char* afterPass,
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
                AZ_Error("RadianceCascade", false, "Failed to create pass: %s (Template: %s)", passName, templateName);
                return;
            }

            if (renderPipeline->AddPassAfter(pass, AZ::Name(afterPass)))
            {
                AZ_Printf("RadianceCascade", "Successfully inserted pass: %s after %s", passName, afterPass);
            }
            else
            {
                AZ_Error("RadianceCascade", false, "Failed to insert pass %s after %s", passName, afterPass);
            }
        };

        // These are siblings of OpaquePass rather than children, which lets them connect to DepthPrePass.
        // Clear, RayMarch and Merge passes attach the radiance images themselves in BuildInternal().
        const Connection depth{ "DepthInput", "DepthPrePass", "Depth" };

        insertPass("ClearProbesPassTemplate_C0", "CascadeClear_C0", "OpaquePass", {});
        insertPass("ClearProbesPassTemplate_C1", "CascadeClear_C1", "CascadeClear_C0", {});
        insertPass("ClearProbesPassTemplate_C2", "CascadeClear_C2", "CascadeClear_C1", {});

        insertPass("CascadeRayMarchPassTemplate_C0", "CascadeRayMarch_C0", "CascadeClear_C2", { depth });
        insertPass("CascadeRayMarchPassTemplate_C1", "CascadeRayMarch_C1", "CascadeRayMarch_C0", { depth });
        insertPass("CascadeRayMarchPassTemplate_C2", "CascadeRayMarch_C2", "CascadeRayMarch_C1", { depth });

        insertPass("CascadeMergePassTemplate_8_4", "CascadeMerge_8to4", "CascadeRayMarch_C2", {});
        insertPass("CascadeMergePassTemplate_16_8", "CascadeMerge_16to8", "CascadeMerge_8to4", {});

        insertPass("CascadeResolvePassTemplate", "CascadeResolve", "CascadeMerge_16to8", {
            { "Cascade0", "CascadeMerge_16to8", "FineRadiance" },
            { "Cascade1", "CascadeMerge_8to4", "FineRadiance" },
            depth });

        insertPass("CascadeDebugPassTemplate", "CascadeDebug", "PostProcessPass", {
            { "Cascade0", "CascadeMerge_16to8", "FineRadiance" },
            { "Cascade1", "CascadeMerge_8to4", "FineRadiance" },
            { "Cascade2", "CascadeRayMarch_C2", "Output" },
            { "ResolvedGI", "CascadeResolve", "Output" },
            depth,
            { "ColorInputOutput", "PostProcessPass", "Output" } });
    }

    AZ::Vector3 CascadeFeatureProcessor::GetGridOrigin(const AZ::Vector3& cameraPosition) const
    {
        const float spacing = GetProbeSpacing();
        const float halfExtent = 0.5f * m_levels[0].m_probeGridSize * spacing;
        return AZ::Vector3(
            AZStd::floor(cameraPosition.GetX() / spacing) * spacing - halfExtent,
            AZStd::floor(cameraPosition.GetY() / spacing) * spacing - halfExtent,
            r_rc_gridHeight);
    }

    float CascadeFeatureProcessor::GetProbeSpacing() const
    {
        return AZStd::max(static_cast<float>(r_rc_probeSpacing), 0.01f);
    }

    const CascadeLevel& CascadeFeatureProcessor::GetLevel(uint32_t i) const { return m_levels[i]; }
    AZ::Data::Instance<AZ::RPI::AttachmentImage> CascadeFeatureProcessor::GetRadianceImage(uint32_t i) const { return m_radianceImages[i]; }
}