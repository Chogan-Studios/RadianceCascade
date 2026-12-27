#include <RadianceCascade/Render/Passes/CascadeResolvePass.h>
#include <RadianceCascade/Render/Passes/CascadePassUtils.h>

namespace RadianceCascade
{
    AZ::RPI::Ptr<CascadeResolvePass> CascadeResolvePass::Create(const AZ::RPI::PassDescriptor& descriptor)
    {
        return aznew CascadeResolvePass(descriptor);
    }

    CascadeResolvePass::CascadeResolvePass(const AZ::RPI::PassDescriptor& descriptor)
        : ComputePass(descriptor)
    {}

    void CascadeResolvePass::BuildInternal()
    {
        ComputePass::BuildInternal();
        AttachWorldImages(*this);
        ConnectToForwardPass(*this, "Albedo", "AlbedoOutput");
        ConnectToForwardPass(*this, "Normal", "NormalOutput");
    }

    void CascadeResolvePass::CompileResources(const AZ::RHI::FrameGraphCompileContext& context)
    {
        if (m_shaderResourceGroup) SetCascadeConstants(*this, *m_shaderResourceGroup);
        ComputePass::CompileResources(context);
    }
}
