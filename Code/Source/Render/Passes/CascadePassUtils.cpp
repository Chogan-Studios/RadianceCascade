#include <RadianceCascade/Render/Passes/CascadePassUtils.h>
#include <RadianceCascade/Render/Passes/CascadeDebugPass.h>
#include <RadianceCascade/Render/CascadeFeatureProcessor.h>
#include <Atom/RPI.Public/Pass/PassFilter.h>
#include <Atom/RPI.Public/Pass/PassSystemInterface.h>
#include <Atom/RPI.Public/RenderPipeline.h>
#include <Atom/RPI.Public/Scene.h>
#include <Atom/RPI.Public/View.h>

namespace RadianceCascade
{
    namespace
    {
        CascadeFeatureProcessor* GetCascadeFeatureProcessor(const AZ::RPI::Pass& pass)
        {
            auto* scene = pass.GetScene();
            return scene ? scene->GetFeatureProcessor<CascadeFeatureProcessor>() : nullptr;
        }

        template<typename T>
        void SetIfDeclared(AZ::RPI::ShaderResourceGroup& srg, const char* name, const T& value)
        {
            const auto index = srg.FindShaderInputConstantIndex(AZ::Name(name));
            if (index.IsValid())
            {
                srg.SetConstant(index, value);
            }
        }

        // uint vectors and arrays of them
        template<size_t N>
        void SetIfDeclared(AZ::RPI::ShaderResourceGroup& srg, const char* name, const AZStd::array<uint32_t, N>& value)
        {
            const auto index = srg.FindShaderInputConstantIndex(AZ::Name(name));
            if (index.IsValid())
            {
                srg.SetConstantRaw(index, value.data(), static_cast<uint32_t>(sizeof(uint32_t) * N));
            }
        }
    }

    uint32_t GetCascadeLevelFromPassName(const AZ::RPI::Pass& pass)
    {
        const auto name = pass.GetName().GetStringView();
        if (name.size() < 3 || name.substr(name.size() - 3, 2) != "_C") return 0;
        const uint32_t level = static_cast<uint32_t>(name.back() - '0');
        return level < MaxCascadeLevels ? level : 0;
    }

    void AttachRadianceImage(AZ::RPI::Pass& pass, const char* slotName, uint32_t level)
    {
        if (auto* fp = GetCascadeFeatureProcessor(pass))
        {
            if (auto image = fp->GetRadianceImage(level))
            {
                pass.AttachImageToSlot(AZ::Name(slotName), image);
            }
        }
    }

    void AttachWorldImages(AZ::RPI::Pass& pass)
    {
        auto* fp = GetCascadeFeatureProcessor(pass);
        if (!fp) return;

        const char* slots[WorldImageCount] = { "WorldPosX", "WorldNegX", "WorldPosY", "WorldNegY", "WorldPosZ", "WorldNegZ", "WorldVoxels" };
        for (uint32_t i = 0; i < WorldImageCount; ++i)
        {
            if (!pass.FindAttachmentBinding(AZ::Name(slots[i]))) continue;
            if (auto image = fp->GetWorldImage(i))
            {
                pass.AttachImageToSlot(AZ::Name(slots[i]), image);
            }
        }
    }

    void ConnectToForwardPass(AZ::RPI::Pass& pass, const char* slotName, const char* forwardSlotName)
    {
        auto* pipeline = pass.GetRenderPipeline();
        auto* binding = pass.FindAttachmentBinding(AZ::Name(slotName));
        if (!pipeline || !binding) return;

        auto* forward = AZ::RPI::PassSystemInterface::Get()->FindFirstPass(
            AZ::RPI::PassFilter::CreateWithPassName(AZ::Name("Forward"), pipeline));
        auto* source = forward ? forward->FindAttachmentBinding(AZ::Name(forwardSlotName)) : nullptr;
        if (!source)
        {
            AZ_Error("RadianceCascade", false, "%s: the pipeline has no Forward.%s", pass.GetName().GetCStr(), forwardSlotName);
            return;
        }
        binding->m_connectedBinding = source;
        binding->UpdateConnection(false);
    }

    void AttachDebugImage(AZ::RPI::Pass& pass, const char* slotName)
    {
        auto* fp = GetCascadeFeatureProcessor(pass);
        if (auto image = fp ? fp->GetDebugImage() : nullptr)
        {
            pass.AttachImageToSlot(AZ::Name(slotName), image);
        }
    }

    bool IsCopyingForDebug(const AZ::RPI::Pass& pass)
    {
        auto* fp = GetCascadeFeatureProcessor(pass);
        return fp && r_rc_debugView > 0 && fp->IsWorking(CascadeFeatureProcessor::Work::DebugCopy, 0);
    }

    bool IsTracing(const AZ::RPI::Pass& pass)
    {
        auto* fp = GetCascadeFeatureProcessor(pass);
        if (!fp) return false;

        using Work = CascadeFeatureProcessor::Work;
        const auto name = pass.GetName().GetStringView();
        const Work work = name.starts_with("CascadeVoxel") ? Work::Voxels
            : name.starts_with("CascadeRayMarch") ? Work::RayMarch
            : name.starts_with("CascadeMerge") ? Work::Merge
            : Work::Cook;
        return fp->IsWorking(work, GetCascadeLevelFromPassName(pass));
    }

    AZStd::array<uint32_t, 3> GetSweepSize(const AZ::RPI::Pass& pass)
    {
        auto* fp = GetCascadeFeatureProcessor(pass);
        return fp ? fp->GetSweepSize() : AZStd::array<uint32_t, 3>{};
    }

    bool IsScreenCovered(const AZ::RPI::Pass& pass)
    {
        auto* fp = GetCascadeFeatureProcessor(pass);
        return fp && fp->IsScreenCovered();
    }

    void OnScreenCovered(const AZ::RPI::Pass& pass)
    {
        auto* fp = GetCascadeFeatureProcessor(pass);
        if (fp && fp->IsScreenCovered()) fp->OnScreenCovered();
    }

    bool IsClearingWorld(const AZ::RPI::Pass& pass)
    {
        auto* fp = GetCascadeFeatureProcessor(pass);
        return fp && fp->IsClearing();
    }

    void OnWorldCleared(const AZ::RPI::Pass& pass)
    {
        if (auto* fp = GetCascadeFeatureProcessor(pass)) fp->OnWorldCleared();
    }

    uint32_t GetDebugCascade(const AZ::RPI::Pass& pass)
    {
        auto* fp = GetCascadeFeatureProcessor(pass);
        return fp ? fp->GetDebugCascade() : 0;
    }

    void SetCascadeConstants(const AZ::RPI::RenderPass& pass, AZ::RPI::ShaderResourceGroup& srg)
    {
        auto* fp = GetCascadeFeatureProcessor(pass);
        auto* pipeline = pass.GetRenderPipeline();
        auto view = pipeline ? pipeline->GetDefaultView() : nullptr;
        if (!fp || !view) return;

        const AZ::Vector3 cameraPosition = view->GetCameraTransform().GetTranslation();
        SetIfDeclared(srg, "m_viewProj", view->GetWorldToClipMatrix());
        SetIfDeclared(srg, "m_invViewProj", view->GetClipToWorldMatrix());
        SetIfDeclared(srg, "m_cameraPosition", cameraPosition);
        SetIfDeclared(srg, "m_probeSpacing", fp->GetProbeSpacing());

        // View depth = y / (depth + x)
        const AZ::Matrix4x4& viewToClip = view->GetViewToClipMatrix();
        SetIfDeclared(srg, "m_depthToView", AZ::Vector2(viewToClip.GetElement(2, 2), viewToClip.GetElement(2, 3)));

        SetIfDeclared(srg, "m_volumeOrigin", azrtti_istypeof<CascadeDebugPass>(&pass) ? fp->GetCameraVolumeOrigin() : fp->GetVolumeOrigin());
        SetIfDeclared(srg, "m_volumeTexel", fp->GetVolumeTexel());
        const uint32_t worldBricks = static_cast<uint32_t>(fp->GetWorldBricksXY());
        SetIfDeclared(srg, "m_worldBricks", AZStd::array<uint32_t, 3>{ worldBricks, worldBricks, static_cast<uint32_t>(WorldLayers) });
        SetIfDeclared(srg, "m_worldSize", AZStd::array<uint32_t, 3>{ worldBricks * VolumeProbesXY, worldBricks * VolumeProbesXY, WorldLayers * VolumeProbesZ });
        SetIfDeclared(srg, "m_sweepOrigin", fp->GetSweepOrigin());
        SetIfDeclared(srg, "m_sweepSize", fp->GetSweepSize());
        SetIfDeclared(srg, "m_frameIndex", fp->GetFrameIndex());
        SetIfDeclared(srg, "m_clearMask", fp->GetClearMask());
        SetIfDeclared(srg, "m_worldExtent", fp->GetWorldExtent());
        SetIfDeclared(srg, "m_windowMin", fp->GetWindowMin());
        SetIfDeclared(srg, "m_windowMax", fp->GetWindowMax());
        SetIfDeclared(srg, "m_radius", fp->GetShownRadius());
        SetIfDeclared(srg, "m_intensity", AZStd::max(static_cast<float>(r_rc_bounceIntensity), 0.0f) * fp->GetShownAmount());

        const uint32_t levelIndex = azrtti_istypeof<CascadeDebugPass>(&pass) ? fp->GetDebugCascade() : GetCascadeLevelFromPassName(pass);
        const CascadeLevel& level = fp->GetLevel(levelIndex);
        SetIfDeclared(srg, "m_cascadeLevel", levelIndex);
        SetIfDeclared(srg, "m_intervalStart", level.m_intervalStart);
        SetIfDeclared(srg, "m_intervalEnd", level.m_intervalEnd);
        SetIfDeclared(srg, "m_cascadeCount", fp->GetCascadeCount());
        SetIfDeclared(srg, "m_showPanel", static_cast<uint32_t>(r_rc_debugPanel ? 1 : 0));
        SetIfDeclared(srg, "m_isCovered", static_cast<uint32_t>(fp->IsScreenCovered() ? 1 : 0));
        SetIfDeclared(srg, "m_debugView", aznumeric_cast<uint32_t>(AZStd::max<int32_t>(r_rc_debugView, 0)));
    }
}
