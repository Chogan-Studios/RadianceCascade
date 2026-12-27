#include <RadianceCascade/Render/Passes/CascadeDebugPass.h>
#include <RadianceCascade/Render/Passes/CascadePassUtils.h>
#include <RadianceCascade/Render/CascadeCommon.h>

namespace RadianceCascade
{
    AZ::RPI::Ptr<CascadeDebugPass> CascadeDebugPass::Create(const AZ::RPI::PassDescriptor& descriptor)
    {
        return aznew CascadeDebugPass(descriptor);
    }

    CascadeDebugPass::CascadeDebugPass(const AZ::RPI::PassDescriptor& descriptor)
        : FullscreenTrianglePass(descriptor)
    {}

    bool CascadeDebugPass::IsEnabled() const
    {
        return FullscreenTrianglePass::IsEnabled() && (r_rc_debugView > 0 || IsScreenCovered(*this));
    }

    void CascadeDebugPass::BuildInternal()
    {
        FullscreenTrianglePass::BuildInternal();
        AttachDebugImage(*this, "Cascade");
    }

    void CascadeDebugPass::CompileResources(const AZ::RHI::FrameGraphCompileContext& context)
    {
        if (m_shaderResourceGroup) SetCascadeConstants(*this, *m_shaderResourceGroup);
        FullscreenTrianglePass::CompileResources(context);
        if (m_shaderResourceGroup) OnScreenCovered(*this);
    }
}
