#include "CascadeDebugInput.h"
#include <RadianceCascade/Render/CascadeCommon.h>
#include <AzCore/Component/ComponentApplicationBus.h>
#include <AzCore/Component/TickBus.h>
#include <AzCore/Interface/Interface.h>
#include <AzCore/IO/Path/Path.h>
#include <AzCore/StringFunc/StringFunc.h>
#include <AzCore/std/containers/vector.h>
#include <AzFramework/API/ApplicationAPI.h>
#include <AzFramework/Input/Channels/InputChannelDigitalWithSharedModifierKeyStates.h>
#include <AzFramework/Input/Devices/Keyboard/InputDeviceKeyboard.h>

namespace RadianceCascade
{
    AZ_CVAR(bool, r_rc_debugKeys, true, nullptr, AZ::ConsoleFunctorFlags::Null, "Enables the debug keys: 1-8=C0-C7 rays, 9=Bounce light, 0=Cascades off/on, P=Ray data panel, B=Bake the level, `=Next map in r_rc_testMaps, Esc=Quit the game launcher");
    AZ_CVAR(AZ::CVarFixedString, r_rc_testMaps, "RadianceCascadeIndoor,RadianceCascadeTest", nullptr, AZ::ConsoleFunctorFlags::Null, "Comma separated levels that the ` debug key steps through");

    void CascadeDebugInput::Connect()
    {
        m_mapKey.Connect();
        m_viewKeys.Connect();
    }

    void CascadeDebugInput::Disconnect()
    {
        m_mapKey.Disconnect();
        m_viewKeys.Disconnect();
    }

    CascadeViewKeys::CascadeViewKeys()
        : InputChannelEventListener(GetPriorityDefault(), false)
    {
    }

    bool CascadeViewKeys::OnInputChannelEventFiltered(const AzFramework::InputChannel& inputChannel)
    {
        using Key = AzFramework::InputDeviceKeyboard::Key;
        if (!r_rc_debugKeys || !inputChannel.IsStateBegan()) return false;

        const AzFramework::InputChannelId* viewKeys[] = {
            &Key::Alphanumeric1, &Key::Alphanumeric2, &Key::Alphanumeric3, &Key::Alphanumeric4,
            &Key::Alphanumeric5, &Key::Alphanumeric6, &Key::Alphanumeric7, &Key::Alphanumeric8, &Key::Alphanumeric9 };

        const AzFramework::InputChannelId& pressed = inputChannel.GetInputChannelId();
        for (int32_t i = 0; i < static_cast<int32_t>(AZStd::size(viewKeys)); ++i)
        {
            if (pressed != *viewKeys[i]) continue;

            const int32_t view = i + 1;
            const bool isShown = r_rc_mode != 0 && r_rc_debugView == view;
            r_rc_debugView = isShown ? 0 : view;
            if (r_rc_mode == 0) r_rc_mode = 1; // There is nothing to show while the cascades are off
            AZ_Printf("RadianceCascade", "Debug view %d", static_cast<int32_t>(r_rc_debugView));
            return false;
        }

        if (pressed == Key::Alphanumeric0)
        {
            r_rc_mode = r_rc_mode == 0 ? 1 : 0;
            AZ_Printf("RadianceCascade", "Radiance cascades %s", r_rc_mode == 0 ? "off" : "on");
            return false;
        }

        if (pressed == Key::AlphanumericP)
        {
            r_rc_debugPanel = !r_rc_debugPanel;
            if (r_rc_debugPanel && (r_rc_mode == 0 || r_rc_debugView < 1 || r_rc_debugView > static_cast<int32_t>(MaxCascadeLevels)))
            {
                // The panel belongs to the ray views
                r_rc_debugView = 1;
                if (r_rc_mode == 0) r_rc_mode = 1;
            }
            return false;
        }

        if (pressed == Key::AlphanumericB)
        {
            if (auto* console = AZ::Interface<AZ::IConsole>::Get()) console->PerformCommand("r_rc_bake");
            return false;
        }

        if (pressed == Key::Escape)
        {
            // In the editor, Esc already leaves game mode
            AZ::ApplicationTypeQuery appType;
            AZ::ComponentApplicationBus::Broadcast(&AZ::ComponentApplicationBus::Events::QueryApplicationType, appType);
            if (appType.IsGame())
            {
                AzFramework::ApplicationRequests::Bus::Broadcast(&AzFramework::ApplicationRequests::ExitMainLoop);
            }
        }
        return false;
    }

    CascadeMapKey::CascadeMapKey()
        : InputChannelEventListener(GetPriorityDebug(), false)
    {
    }

    bool CascadeMapKey::OnInputChannelEventFiltered(const AzFramework::InputChannel& inputChannel)
    {
        if (!r_rc_debugKeys || inputChannel.GetInputChannelId() != AzFramework::InputDeviceKeyboard::Key::PunctuationTilde) return false;

        const auto* modifiers = inputChannel.GetCustomData<AzFramework::ModifierKeyStates>();
        if (modifiers && modifiers->IsActive(AzFramework::ModifierKeyMask::ShiftAny)) return false;

        if (inputChannel.IsStateBegan())
        {
            // Loading a level destroys entities, so don't do it while input is being dispatched to them
            AZ::SystemTickBus::QueueFunction([this]() { LoadNextMap(); });
        }
        return true;
    }

    void CascadeMapKey::LoadNextMap()
    {
        auto* levelSystem = AzFramework::LevelSystemLifecycleInterface::Get();
        auto* console = AZ::Interface<AZ::IConsole>::Get();
        if (!levelSystem || !console) return;

        AZStd::vector<AZStd::string> testMaps;
        const AZ::CVarFixedString testMapList = static_cast<AZ::CVarFixedString>(r_rc_testMaps);
        AZ::StringFunc::Tokenize(testMapList.c_str(), testMaps, ", ");
        if (testMaps.empty()) return;

        const AZStd::string currentMap = levelSystem->GetCurrentLevelName();
        const AZStd::string currentName(AZ::IO::PathView(currentMap).Stem().Native());
        size_t current = 0;
        while (current < testMaps.size() && !AZ::StringFunc::Equal(currentName, testMaps[current])) ++current;

        AZStd::string nextMap;
        if (current == testMaps.size())
        {
            m_startMap = currentMap;
            nextMap = testMaps.front();
        }
        else if (current + 1 < testMaps.size())
        {
            nextMap = testMaps[current + 1];
        }
        else
        {
            nextMap = m_startMap.empty() ? testMaps.front() : m_startMap;
        }

        AZ_Printf("RadianceCascade", "Switching map from '%s' to '%s'", currentMap.c_str(), nextMap.c_str());
        console->PerformCommand("LoadLevel", { AZStd::string_view(nextMap) });
    }
}
