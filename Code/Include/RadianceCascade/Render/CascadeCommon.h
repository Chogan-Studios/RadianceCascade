#pragma once
#include <cstdint>
#include <AzCore/Console/Console.h>

namespace RadianceCascade
{
    // Cascade 0 covers distances [0, S] and cascade i covers [S * 2^(i-1), S * 2^i], where S is the probe spacing.
    // Each added cascade doubles the reach.
    constexpr uint32_t MaxCascadeLevels = 8;

    // Each update traces a volume of this many cascade 0 probes. Keep these in sync with CascadeLayout.azsli.
    constexpr uint32_t VolumeProbesXY = 64;
    constexpr uint32_t VolumeProbesZ = 16;
    constexpr uint32_t AtlasSlicesPerRow = 4;
    constexpr uint32_t BaseRayTile = 8; // 8x8 rays per cascade 0 probe, 4 times as many for each level up
    constexpr uint32_t MaxRayTile = 64;

    // The cooked light is kept in bricks the size of the volume: those around the camera, in 3 layers
    constexpr int32_t WorldLayers = 3;
    constexpr int32_t MaxWorldBricksXY = 7;
    constexpr uint32_t WorldImageCount = 7; // Light for each axis direction, and the voxels that remember seen surfaces
    constexpr uint32_t VoxelsPerProbe = 2; // Keep in sync with WorldVoxels.azsli

    struct CascadeLevel
    {
        uint32_t m_probeGridSize;
        float    m_spacing;
        float    m_intervalStart;
        float    m_intervalEnd;
    };

    // Global CVars
    AZ_CVAR(int32_t, r_rc_mode, 1, nullptr, AZ::ConsoleFunctorFlags::Null, "0=Off (no cascade passes run), 1=ScreenSpace, 2=WorldSpace. Can be changed while running");
    AZ_CVAR(float, r_rc_probeSpacing, 0.25f, nullptr, AZ::ConsoleFunctorFlags::Null, "Distance between cascade 0 probes, in metres. Changing it discards the cooked light");
    AZ_CVAR(uint32_t, r_rc_cascadeCount, MaxCascadeLevels, nullptr, AZ::ConsoleFunctorFlags::Null, "Number of active cascades, 1 to 8. Can be changed while running");
    AZ_CVAR(float, r_rc_refreshRadius, 25.0f, nullptr, AZ::ConsoleFunctorFlags::Null, "Radius around the camera, in metres, in which bounce light is kept and refreshed. At most 192 probes");
    AZ_CVAR(float, r_rc_refreshInterval, 1.0f, nullptr, AZ::ConsoleFunctorFlags::Null, "Seconds between refreshes of the bounce light within r_rc_refreshRadius. The work is spread over the interval");
    AZ_CVAR(float, r_rc_bounceIntensity, 1.0f, nullptr, AZ::ConsoleFunctorFlags::Null, "Brightness of the bounce light. 1 is physically based");
    AZ_CVAR(int32_t, r_rc_debugView, 0, nullptr, AZ::ConsoleFunctorFlags::Null, "0=Off, 1-8=C0-C7 rays and atlas, 9=Bounce light, 10=World grid and probe positions");
    AZ_CVAR(bool, r_rc_debugPanel, false, nullptr, AZ::ConsoleFunctorFlags::Null, "Shows the raw ray data of the cascade in the top left corner of debug views 1-8");
}
