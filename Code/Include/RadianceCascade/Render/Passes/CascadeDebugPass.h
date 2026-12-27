#pragma once
#include <Atom/RPI.Public/Pass/FullscreenTrianglePass.h>

namespace RadianceCascade
{
    class CascadeDebugPass final : public AZ::RPI::FullscreenTrianglePass
    {
    public:
        AZ_RTTI(CascadeDebugPass, "{5CD96EF8-F6A3-464C-902A-A6BD52E2993C}", AZ::RPI::FullscreenTrianglePass);
        AZ_CLASS_ALLOCATOR(CascadeDebugPass, AZ::SystemAllocator);
        static AZ::RPI::Ptr<CascadeDebugPass> Create(const AZ::RPI::PassDescriptor& descriptor);

        //! Only runs while r_rc_debugView is set, or while a bake hides the scene
        bool IsEnabled() const override;

    protected:
        CascadeDebugPass(const AZ::RPI::PassDescriptor& descriptor);
        ~CascadeDebugPass() = default;

        void BuildInternal() override;
        void CompileResources(const AZ::RHI::FrameGraphCompileContext& context) override;
    };
}
