#pragma once
#include <Atom/RPI.Public/Pass/ComputePass.h>

namespace RadianceCascade
{
    class CascadeClearPass final : public AZ::RPI::ComputePass
    {
    public:
        AZ_RTTI(CascadeClearPass, "{C9024283-3380-463A-8414-F3A285285F9F}", AZ::RPI::ComputePass);
        AZ_CLASS_ALLOCATOR(CascadeClearPass, AZ::SystemAllocator);
        static AZ::RPI::Ptr<CascadeClearPass> Create(const AZ::RPI::PassDescriptor& descriptor);

    protected:
        CascadeClearPass(const AZ::RPI::PassDescriptor& descriptor);
        ~CascadeClearPass() = default;

        void BuildInternal() override;
    };
}
