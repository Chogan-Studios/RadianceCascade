#pragma once
#include <Atom/RPI.Public/Pass/ComputePass.h>

namespace RadianceCascade
{
    class CascadeResolvePass final : public AZ::RPI::ComputePass
    {
    public:
        AZ_RTTI(CascadeResolvePass, "{9904E3FE-6819-467F-B2C3-F2222654D06B}", AZ::RPI::ComputePass);
        AZ_CLASS_ALLOCATOR(CascadeResolvePass, AZ::SystemAllocator);
        static AZ::RPI::Ptr<CascadeResolvePass> Create(const AZ::RPI::PassDescriptor& descriptor);

    protected:
        CascadeResolvePass(const AZ::RPI::PassDescriptor& descriptor);
        ~CascadeResolvePass() = default;

        void BuildInternal() override;
        void CompileResources(const AZ::RHI::FrameGraphCompileContext& context) override;
    };
}
