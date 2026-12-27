#pragma once
#include <Atom/RPI.Public/Pass/ComputePass.h>

namespace RadianceCascade
{
    //! Writes to the volumes that remember the world: CascadeVoxelEmpty and CascadeVoxelWrite keep track of the surfaces
    //! that the camera has seen, CascadeCook stores a brick's light in it, and
    //! CascadeWorldClear empties bricks that moved to another place in the world.
    //! CascadeDebugCopy keeps a copy of the camera's cascade for the debug views.
    class CascadeWorldPass final : public AZ::RPI::ComputePass
    {
    public:
        AZ_RTTI(CascadeWorldPass, "{6B0F5A52-7D0C-4F43-9F0A-0C5B7E2D91A4}", AZ::RPI::ComputePass);
        AZ_CLASS_ALLOCATOR(CascadeWorldPass, AZ::SystemAllocator);
        static AZ::RPI::Ptr<CascadeWorldPass> Create(const AZ::RPI::PassDescriptor& descriptor);

        //! Only runs in frames that have something to write
        bool IsEnabled() const override;

    protected:
        CascadeWorldPass(const AZ::RPI::PassDescriptor& descriptor);
        ~CascadeWorldPass() = default;

        void BuildInternal() override;
        void CompileResources(const AZ::RHI::FrameGraphCompileContext& context) override;

    private:
        bool m_isClearPass = false;
        bool m_isCopyPass = false;
        bool m_isSweepPass = false;
    };
}
