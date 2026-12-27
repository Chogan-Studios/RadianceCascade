#include <RadianceCascade/Render/Passes/CascadeClearPass.h>
#include <RadianceCascade/Render/Passes/CascadePassUtils.h>

namespace RadianceCascade
{
    AZ::RPI::Ptr<CascadeClearPass> CascadeClearPass::Create(const AZ::RPI::PassDescriptor& descriptor)
    {
        return aznew CascadeClearPass(descriptor);
    }

    CascadeClearPass::CascadeClearPass(const AZ::RPI::PassDescriptor& descriptor)
        : ComputePass(descriptor)
    {}

    void CascadeClearPass::BuildInternal()
    {
        ComputePass::BuildInternal();
        AttachRadianceImage(*this, "Output", GetCascadeLevelFromPassName(*this));
    }
}
