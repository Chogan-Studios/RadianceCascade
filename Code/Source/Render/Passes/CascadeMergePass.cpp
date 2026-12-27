#include <RadianceCascade/Render/Passes/CascadeMergePass.h>
#include <RadianceCascade/Render/Passes/CascadePassUtils.h>

namespace RadianceCascade
{
    AZ::RPI::Ptr<CascadeMergePass> CascadeMergePass::Create(const AZ::RPI::PassDescriptor& descriptor)
    {
        return aznew CascadeMergePass(descriptor);
    }

    CascadeMergePass::CascadeMergePass(const AZ::RPI::PassDescriptor& descriptor)
        : ComputePass(descriptor)
    {}

    void CascadeMergePass::BuildInternal()
    {
        ComputePass::BuildInternal();

        // Pass names are set in CascadeFeatureProcessor::AddRenderPasses()
        const uint32_t fineLevel = GetCascadeLevelFromPassName(*this);
        AttachRadianceImage(*this, "FineRadiance", fineLevel);
        AttachRadianceImage(*this, "CoarseRadiance", fineLevel + 1);
    }

    bool CascadeMergePass::IsEnabled() const
    {
        return ComputePass::IsEnabled() && IsTracing(*this);
    }

    void CascadeMergePass::CompileResources(const AZ::RHI::FrameGraphCompileContext& context)
    {
        if (m_shaderResourceGroup) SetCascadeConstants(*this, *m_shaderResourceGroup);
        ComputePass::CompileResources(context);
    }
}
