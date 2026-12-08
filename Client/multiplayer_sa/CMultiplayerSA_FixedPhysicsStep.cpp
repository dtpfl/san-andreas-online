/*****************************************************************************
 *
 *  PROJECT:     Multi Theft Auto
 *  LICENSE:     See LICENSE in the top level directory
 *  FILE:        multiplayer_sa/CMultiplayerSA_FixedPhysicsStep.cpp
 *
 *  Multi Theft Auto is available from https://www.multitheftauto.com/
 *
 *****************************************************************************/

#include "StdInc.h"
#include "CMultiplayerSA_FixedPhysicsStep.h"
#include "CMultiplayerSA_RenderInterpolation.h"

// Fixed physics step.
//
// GTA runs CGame::Process once per drawn frame and derives CTimer::ms_fTimeStep
// from that frame's length, so everything (vehicle handling above all) behaves
// differently at different frame rates. With a fixed physics FPS set, the game
// step runs at exactly that rate instead: each drawn frame adds its real length
// to an accumulator and runs CGame::Process zero, one or more times, each time
// with the time step a frame at that FPS would get. Physics at 51 then behaves
// like today's 51 fps limit, whatever rate the screen is drawn at.

namespace
{
    // CTimer (addresses for GTA:SA 1.0 US)
    float&    ms_fTimeStep = *reinterpret_cast<float*>(0xB7CB5C);
    float&    ms_fOldTimeStep = *reinterpret_cast<float*>(0xB7CB54);
    float&    ms_fTimeStepNonClipped = *reinterpret_cast<float*>(0xB7CB58);
    float&    ms_fTimeScale = *reinterpret_cast<float*>(0xB7CB64);
    bool&     m_CodePause = *reinterpret_cast<bool*>(0xB7CB48);
    bool&     m_UserPause = *reinterpret_cast<bool*>(0xB7CB49);
    uint32_t& m_snTimeInMilliseconds = *reinterpret_cast<uint32_t*>(0xB7CB84);
    uint32_t& m_snPreviousTimeInMilliseconds = *reinterpret_cast<uint32_t*>(0xB7CB78);
    uint32_t& m_snPPreviousTimeInMilliseconds = *reinterpret_cast<uint32_t*>(0xB7CB74);
    uint32_t& m_snPPPreviousTimeInMilliseconds = *reinterpret_cast<uint32_t*>(0xB7CB70);
    uint32_t& m_snPPPPreviousTimeInMilliseconds = *reinterpret_cast<uint32_t*>(0xB7CB6C);

    // GTA measures time steps in 1/50 s.
    constexpr double kTimeStepUnitsPerSecond = 50.0;
    constexpr double kMillisecondsPerTimeStepUnit = 20.0;

    // GTA clamps a single frame's step to 3.0 (60 ms). After a long hitch, run
    // at most this many fixed steps and drop the rest, so the game never tries
    // to catch up for seconds.
    constexpr int kMaxStepsPerFrame = 4;

    std::uint32_t g_physicsFps = 0;
    bool          g_active = false;
    double        g_accumulator = 0.0;  // real time not yet simulated, in 1/50 s
    double        g_gameClockMs = 0.0;  // GTA's game clock while the fixed step is on
    std::uint32_t g_stepsLastFrame = 0;
    bool          g_smooth = true;
    bool          g_interpolateThisFrame = false;
}

namespace FixedPhysicsStep
{
    void SetFPS(std::uint32_t fps)
    {
        if (fps != 0 && (fps < MIN_FPS || fps > MAX_FPS))
            return;
        g_physicsFps = fps;
    }

    std::uint32_t GetFPS() noexcept
    {
        return g_physicsFps;
    }

    void SetSmooth(bool smooth)
    {
        g_smooth = smooth;
    }

    bool GetSmooth() noexcept
    {
        return g_smooth;
    }

    std::uint32_t GetStepsLastFrame() noexcept
    {
        return g_stepsLastFrame;
    }

    void RunGameProcess(void (*gameProcess)())
    {
        // The game step must start from where the last step left everything.
        RenderInterpolation::RestoreEntities();
        RenderInterpolation::RestoreCamera();
        g_interpolateThisFrame = false;

        if (g_physicsFps == 0)
        {
            if (g_active)
            {
                // Hand the clock back to CTimer as it is now.
                g_active = false;
                g_accumulator = 0.0;
                RenderInterpolation::Reset();
            }
            g_stepsLastFrame = 1;
            gameProcess();
            return;
        }

        // While paused the game must keep processing (menus, fades) without
        // time passing; leave that to GTA as it is.
        if (m_CodePause || m_UserPause)
        {
            g_stepsLastFrame = 1;
            gameProcess();
            return;
        }

        // CTimer::Update has just advanced the clock by this frame's length.
        // Take that length as real time and keep GTA's clock on our own.
        const float frameTimeStep = ms_fTimeStep;
        const float frameOldTimeStep = ms_fOldTimeStep;
        const float frameTimeStepNonClipped = ms_fTimeStepNonClipped;

        if (!g_active)
        {
            g_active = true;
            g_accumulator = 0.0;
            g_gameClockMs = static_cast<double>(m_snPreviousTimeInMilliseconds);
        }

        // ms_fTimeStepNonClipped already includes the game speed. Steps happen
        // in real time, the game speed scales each step, as it scales a frame
        // at a fixed frame rate.
        const double timeScale = ms_fTimeScale > 0.0f ? ms_fTimeScale : 1.0f;
        g_accumulator += static_cast<double>(frameTimeStepNonClipped) / timeScale;

        const double realStep = kTimeStepUnitsPerSecond / static_cast<double>(g_physicsFps);
        const float  gameStep = static_cast<float>(realStep * timeScale);

        int steps = static_cast<int>(g_accumulator / realStep);
        g_accumulator -= steps * realStep;
        if (steps > kMaxStepsPerFrame)
        {
            steps = kMaxStepsPerFrame;
            g_accumulator = 0.0;
        }

        // Restore GTA's clock to where the last step left it.
        m_snTimeInMilliseconds = static_cast<uint32_t>(g_gameClockMs);

        float previousStep = frameOldTimeStep;
        for (int i = 0; i < steps; ++i)
        {
            g_gameClockMs += gameStep * kMillisecondsPerTimeStepUnit;

            m_snPPPPreviousTimeInMilliseconds = m_snPPPreviousTimeInMilliseconds;
            m_snPPPreviousTimeInMilliseconds = m_snPPreviousTimeInMilliseconds;
            m_snPPreviousTimeInMilliseconds = m_snPreviousTimeInMilliseconds;
            m_snPreviousTimeInMilliseconds = m_snTimeInMilliseconds;
            m_snTimeInMilliseconds = static_cast<uint32_t>(g_gameClockMs);

            ms_fOldTimeStep = previousStep;
            ms_fTimeStep = gameStep;
            ms_fTimeStepNonClipped = gameStep;
            previousStep = gameStep;

            RenderInterpolation::BeforeStep();
            gameProcess();
        }
        if (steps > 0)
            RenderInterpolation::AfterSteps();

        // Drawing and effects after the game step use this frame's real length,
        // as they do without the fixed step.
        ms_fTimeStep = frameTimeStep;
        ms_fOldTimeStep = frameOldTimeStep;
        ms_fTimeStepNonClipped = frameTimeStepNonClipped;

        g_stepsLastFrame = static_cast<std::uint32_t>(steps);
        g_interpolateThisFrame = g_smooth;
        if (!g_smooth)
            RenderInterpolation::Reset();
    }

    void ApplyInterpolation()
    {
        if (!g_interpolateThisFrame || g_physicsFps == 0)
            return;

        // How far real time has got from the last step towards the next one.
        const double realStep = kTimeStepUnitsPerSecond / static_cast<double>(g_physicsFps);
        RenderInterpolation::Apply(static_cast<float>(g_accumulator / realStep));
    }

    void RestoreInterpolation()
    {
        RenderInterpolation::RestoreEntities();
    }
}

void CMultiplayerSA::SetPhysicsFPS(std::uint32_t fps)
{
    FixedPhysicsStep::SetFPS(fps);
}

std::uint32_t CMultiplayerSA::GetPhysicsFPS() const noexcept
{
    return FixedPhysicsStep::GetFPS();
}

void CMultiplayerSA::SetPhysicsSmooth(bool smooth)
{
    FixedPhysicsStep::SetSmooth(smooth);
}

bool CMultiplayerSA::GetPhysicsSmooth() const noexcept
{
    return FixedPhysicsStep::GetSmooth();
}

void CMultiplayerSA::RestoreRenderInterpolation()
{
    FixedPhysicsStep::RestoreInterpolation();
}
