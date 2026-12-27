#include "RadianceCascadeComponent.h"
#include <AzCore/Serialization/SerializeContext.h>

namespace RadianceCascade
{
    void RadianceCascadeComponent::Reflect(AZ::ReflectContext* context)
    {
        if (auto* serialize = azrtti_cast<AZ::SerializeContext*>(context))
        {
            // No edit context: users add EditorRadianceCascadeComponent, which builds this one for game mode
            serialize->Class<RadianceCascadeComponent, AZ::Component>()->Version(2);
        }
    }

    void RadianceCascadeComponent::Activate()
    {
        m_controller.Activate(GetEntityId());
    }

    void RadianceCascadeComponent::Deactivate()
    {
        m_controller.Deactivate();
    }
}
