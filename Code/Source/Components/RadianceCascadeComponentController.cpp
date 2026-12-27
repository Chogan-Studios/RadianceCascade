#include "RadianceCascadeComponentController.h"
#include <RadianceCascade/RadianceCascadeFeatureProcessorInterface.h>
#include <Atom/RPI.Public/Scene.h>
#include <AzCore/Serialization/SerializeContext.h>

namespace RadianceCascade
{
    void RadianceCascadeComponentController::Reflect(AZ::ReflectContext* context)
    {
        if (auto* serialize = azrtti_cast<AZ::SerializeContext*>(context))
        {
            // Register the controller with the serialization context
            serialize->Class<RadianceCascadeComponentController>()
                ->Version(1);
        }
    }

    void RadianceCascadeComponentController::Activate(AZ::EntityId entityId)
    {
        m_entityId = entityId;
        auto* scene = AZ::RPI::Scene::GetSceneForEntityId(m_entityId);
        if (scene)
        {
            if (auto* fp = scene->GetFeatureProcessor<RadianceCascadeFeatureProcessorInterface>())
            {
                AZ_Printf("RadianceCascade", "Component Activate: Enabling Feature Processor.");
                fp->Enable();
            }
            else
            {
                AZ_Error("RadianceCascade", false, "Component Activate: Failed to find RadianceCascadeFeatureProcessor in the scene!");
            }
        }
        else
        {
            AZ_Error("RadianceCascade", false, "Component Activate: Failed to get RPI Scene!");
        }
    }

    void RadianceCascadeComponentController::Deactivate()
    {
        auto* scene = AZ::RPI::Scene::GetSceneForEntityId(m_entityId);
        if (scene)
        {
            if (auto* fp = scene->GetFeatureProcessor<RadianceCascadeFeatureProcessorInterface>())
            {
                AZ_Printf("RadianceCascade", "Component Deactivate: Disabling Feature Processor.");
                fp->Disable();
            }
        }
    }
}
