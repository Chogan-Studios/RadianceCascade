#pragma once
#include <Atom/RPI.Public/Pass/RenderPass.h>
#include <Atom/RPI.Public/Shader/ShaderResourceGroup.h>

namespace RadianceCascade
{
    //! Cascade passes are named with a _C<level> suffix in CascadeFeatureProcessor::AddRenderPasses()
    uint32_t GetCascadeLevelFromPassName(const AZ::RPI::Pass& pass);

    //! Attaches the feature processor's radiance image for a cascade level to one of the pass's slots
    void AttachRadianceImage(AZ::RPI::Pass& pass, const char* slotName, uint32_t level);

    //! Attaches the cooked light volume to the pass's World slots
    void AttachWorldImages(AZ::RPI::Pass& pass);

    //! Connects a slot to an output of the forward pass. That pass is inside OpaquePass, out of reach of normal
    //! pass connections. Call from BuildInternal().
    void ConnectToForwardPass(AZ::RPI::Pass& pass, const char* slotName, const char* forwardSlotName);

    //! Attaches the copy of the shown cascade that the debug views read
    void AttachDebugImage(AZ::RPI::Pass& pass, const char* slotName);
    bool IsCopyingForDebug(const AZ::RPI::Pass& pass);

    //! Whether the feature processor has work for the pass this frame
    bool IsTracing(const AZ::RPI::Pass& pass);
    //! Voxels to search for empty space this frame. 0 = none
    AZStd::array<uint32_t, 3> GetSweepSize(const AZ::RPI::Pass& pass);
    //! Whether the scene has to be hidden, because a bake is moving the camera
    bool IsScreenCovered(const AZ::RPI::Pass& pass);
    void OnScreenCovered(const AZ::RPI::Pass& pass);
    bool IsClearingWorld(const AZ::RPI::Pass& pass);
    void OnWorldCleared(const AZ::RPI::Pass& pass);
    uint32_t GetDebugCascade(const AZ::RPI::Pass& pass);

    //! Sets the camera and probe grid constants that the pass's shader declares. Call before the SRG is compiled.
    void SetCascadeConstants(const AZ::RPI::RenderPass& pass, AZ::RPI::ShaderResourceGroup& srg);
}
