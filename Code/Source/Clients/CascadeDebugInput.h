#pragma once

#include <AzCore/std/string/string.h>
#include <AzFramework/Input/Events/InputChannelEventListener.h>

namespace RadianceCascade
{
    //! The ` key: moves to the next map in r_rc_testMaps, then back to the level it started from. Game launcher only.
    //! Listens ahead of the debug console, which can use the same key. Shift+` still reaches the console.
    class CascadeMapKey final
        : public AzFramework::InputChannelEventListener
    {
    public:
        CascadeMapKey();

    protected:
        bool OnInputChannelEventFiltered(const AzFramework::InputChannel& inputChannel) override;

    private:
        void LoadNextMap();

        AZStd::string m_startMap;
    };

    //! The number keys. They come after the debug console and text fields, so typing there doesn't change the view.
    //!   1 to 8  show the rays of cascade C0 to C7. Press the same key again to go back to the normal image
    //!   9       show the bounce light. Press again to go back
    //!   0       turn radiance cascades off and on
    //!   P       show or hide the ray data panel of views 1 to 8. Opens view 1 if none of them is shown
    //!   B       bake the level: capture its surfaces, so that the light is there from the start
    //!   Esc     quit (game launcher only)
    class CascadeViewKeys final
        : public AzFramework::InputChannelEventListener
    {
    public:
        CascadeViewKeys();

    protected:
        bool OnInputChannelEventFiltered(const AzFramework::InputChannel& inputChannel) override;
    };

    //! Keyboard shortcuts for inspecting the cascades. Turn off with r_rc_debugKeys. Not used in release builds.
    class CascadeDebugInput final
    {
    public:
        void Connect();
        void Disconnect();

    private:
        CascadeMapKey m_mapKey;
        CascadeViewKeys m_viewKeys;
    };
}
