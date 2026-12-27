#include <RadianceCascade/Render/Passes/CascadePassUtils.h>
#include <RadianceCascade/Render/CascadeFeatureProcessor.h>
#include <Atom/RPI.Public/RenderPipeline.h>
#include <Atom/RPI.Public/Scene.h>
#include <Atom/RPI.Public/View.h>

namespace RadianceCascade
{
    namespace
    {
        CascadeFeatureProcessor* GetCascadeFeatureProcessor(const AZ::RPI::Pass& pass)
        {
            auto* scene = pass.GetScene();
            return scene ? scene->GetFeatureProcessor<CascadeFeatureProcessor>() : nullptr;
        }

        template<typename T>
        void SetIfDeclared(AZ::RPI::ShaderResourceGroup& srg, const char* name, const T& value)
        {
            const auto index = srg.FindShaderInputConstantIndex(AZ::Name(name));
            if (index.IsValid())
            {
                srg.SetConstant(index, value);
            }
        }
    }

    uint32_t GetCascadeLevelFromPassName(const AZ::RPI::Pass& pass)
    {
        const auto name = pass.GetName().GetStringView();
        if (name.ends_with("_C1")) return 1;
        if (name.ends_with("_C2")) return 2;
        return 0;
    }

    void AttachRadianceImage(AZ::RPI::Pass& pass, const char* slotName, uint32_t level)
    {
        if (auto* fp = GetCascadeFeatureProcessor(pass))
        {
            if (auto image = fp->GetRadianceImage(level))
            {
                pass.AttachImageToSlot(AZ::Name(slotName), image);
            }
        }
    }

    void SetCascadeConstants(const AZ::RPI::RenderPass& pass, AZ::RPI::ShaderResourceGroup& srg)
    {
        auto* fp = GetCascadeFeatureProcessor(pass);
        auto* pipeline = pass.GetRenderPipeline();
        auto view = pipeline ? pipeline->GetDefaultView() : nullptr;
        if (!fp || !view) return;

        const AZ::Vector3 cameraPosition = view->GetCameraTransform().GetTranslation();
        SetIfDeclared(srg, "m_viewProj", view->GetWorldToClipMatrix());
        SetIfDeclared(srg, "m_invViewProj", view->GetClipToWorldMatrix());
        SetIfDeclared(srg, "m_cameraPosition", cameraPosition);
        SetIfDeclared(srg, "m_gridOrigin", fp->GetGridOrigin(cameraPosition));
        SetIfDeclared(srg, "m_probeSpacing", fp->GetProbeSpacing());
        SetIfDeclared(srg, "m_probeGridSize", fp->GetLevel(0).m_probeGridSize);
        SetIfDeclared(srg, "m_debugView", aznumeric_cast<uint32_t>(AZStd::max<int32_t>(r_rc_debugView, 0)));
    }
}
