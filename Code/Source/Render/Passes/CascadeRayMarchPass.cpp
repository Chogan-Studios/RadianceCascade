#include <RadianceCascade/Render/Passes/CascadeRayMarchPass.h>
#include <RadianceCascade/Render/Passes/CascadePassUtils.h>

namespace RadianceCascade
{
    AZ::RPI::Ptr<CascadeRayMarchPass> CascadeRayMarchPass::Create(const AZ::RPI::PassDescriptor& descriptor)
    {
        return aznew CascadeRayMarchPass(descriptor);
    }

    CascadeRayMarchPass::CascadeRayMarchPass(const AZ::RPI::PassDescriptor& descriptor)
        : ComputePass(descriptor)
    {}

    void CascadeRayMarchPass::BuildInternal()
    {
        ComputePass::BuildInternal();
        AttachRadianceImage(*this, "Output", GetCascadeLevelFromPassName(*this));
        ConnectToForwardPass(*this, "SceneDiffuse", "DiffuseOutput");
    }

    bool CascadeRayMarchPass::IsEnabled() const
    {
        return ComputePass::IsEnabled() && IsTracing(*this);
    }

    void CascadeRayMarchPass::CompileResources(const AZ::RHI::FrameGraphCompileContext& context)
    {
        if (m_shaderResourceGroup) SetCascadeConstants(*this, *m_shaderResourceGroup);
        ComputePass::CompileResources(context);
    }
}
