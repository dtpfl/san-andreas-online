/*****************************************************************************
 *
 *  PROJECT:     Multi Theft Auto
 *  LICENSE:     See LICENSE in the top level directory
 *  FILE:        multiplayer_sa/CMultiplayerSA_FixedPhysicsStep.h
 *
 *  Multi Theft Auto is available from https://www.multitheftauto.com/
 *
 *****************************************************************************/

#pragma once

#include <cstdint>

namespace FixedPhysicsStep
{
    constexpr std::uint32_t MIN_FPS = 25;
    constexpr std::uint32_t MAX_FPS = 300;

    // 0 turns the fixed step off (one game step per drawn frame, as GTA does).
    void          SetFPS(std::uint32_t fps);
    std::uint32_t GetFPS() noexcept;

    // Whether frames drawn between steps show everything between its last two
    // steps (on by default).
    void SetSmooth(bool smooth);
    bool GetSmooth() noexcept;

    // How many game steps the last drawn frame ran.
    std::uint32_t GetStepsLastFrame() noexcept;

    // Runs CGame::Process for this drawn frame: once without a fixed FPS,
    // otherwise as many fixed steps as the elapsed real time asks for.
    void RunGameProcess(void (*gameProcess)());

    // After this frame's game steps and MTA's idle pulse, before the scene is
    // drawn: draw everything between its last two steps.
    void ApplyInterpolation();

    // After the scene is drawn: put entities back where the physics left them.
    void RestoreInterpolation();
}
