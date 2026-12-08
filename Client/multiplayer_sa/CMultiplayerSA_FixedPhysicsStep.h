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

    // How many game steps the last drawn frame ran.
    std::uint32_t GetStepsLastFrame() noexcept;

    // Runs CGame::Process for this drawn frame: once without a fixed FPS,
    // otherwise as many fixed steps as the elapsed real time asks for.
    void RunGameProcess(void (*gameProcess)());
}
