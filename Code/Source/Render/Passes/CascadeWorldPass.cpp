#include <RadianceCascade/Render/Passes/CascadeWorldPass.h>
#include <RadianceCascade/Render/Passes/CascadePassUtils.h>

namespace RadianceCascade
{
    AZ::RPI::Ptr<CascadeWorldPass> CascadeWorldPass::Create(const AZ::RPI::PassDescriptor& descriptor)
    {
        return aznew CascadeWorldPass(descriptor);
    }

    CascadeWorldPass::CascadeWorldPass(const AZ::RPI::PassDescriptor& descriptor)
        : ComputePass(descriptor)
        , m_isClearPass(descriptor.m_passName == AZ::Name("CascadeWorldClear"))
        , m_isCopyPass(descriptor.m_passName == AZ::Name("CascadeDebugCopy"))
        , m_isSweepPass(descriptor.m_passName == AZ::Name("CascadeVoxelEmpty"))
    {}

    bool CascadeWorldPass::IsEnabled() const
    {
        if (m_isCopyPass) return ComputePass::IsEnabled() && IsCopyingForDebug(*this);
        if (m_isSweepPass) return ComputePass::IsEnabled() && GetSweepSize(*this)[0] > 0;
        return ComputePass::IsEnabled() && (m_isClearPass ? IsClearingWorld(*this) : IsTracing(*this));
    }

    void CascadeWorldPass::BuildInternal()
    {
        if (m_isCopyPass)
        {
            AttachDebugImage(*this, "Target");
            AttachRadianceImage(*this, "Source", GetDebugCascade(*this));
        }
        else
        {
            AttachWorldImages(*this);
            if (FindAttachmentBinding(AZ::Name("Cascade0"))) AttachRadianceImage(*this, "Cascade0", 0);
            if (FindAttachmentBinding(AZ::Name("SceneDiffuse")))
            {
                ConnectToForwardPass(*this, "SceneDiffuse", "DiffuseOutput");
                ConnectToForwardPass(*this, "Normal", "NormalOutput");
            }
        }
        ComputePass::BuildInternal();
    }

    void CascadeWorldPass::CompileResources(const AZ::RHI::FrameGraphCompileContext& context)
    {
        if (m_shaderResourceGroup) SetCascadeConstants(*this, *m_shaderResourceGroup);
        if (m_isSweepPass)
        {
            const auto size = GetSweepSize(*this);
            SetTargetThreadCounts(size[0], size[1], size[2]);
        }
        ComputePass::CompileResources(context);
        if (m_isClearPass) OnWorldCleared(*this);
    }
}
