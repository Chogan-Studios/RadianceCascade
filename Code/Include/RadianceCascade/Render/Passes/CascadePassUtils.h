#pragma once
#include <Atom/RPI.Public/Pass/RenderPass.h>
#include <Atom/RPI.Public/Shader/ShaderResourceGroup.h>

namespace RadianceCascade
{
    //! Cascade passes are named with a _C<level> suffix in CascadeFeatureProcessor::AddRenderPasses()
    uint32_t GetCascadeLevelFromPassName(const AZ::RPI::Pass& pass);

    //! Attaches the feature processor's radiance image for a cascade level to one of the pass's slots
    void AttachRadianceImage(AZ::RPI::Pass& pass, const char* slotName, uint32_t level);

    //! Sets the camera and probe grid constants that the pass's shader declares. Call before the SRG is compiled.
    void SetCascadeConstants(const AZ::RPI::RenderPass& pass, AZ::RPI::ShaderResourceGroup& srg);
}
