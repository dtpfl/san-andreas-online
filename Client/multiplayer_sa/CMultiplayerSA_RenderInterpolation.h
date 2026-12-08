/*****************************************************************************
 *
 *  PROJECT:     Multi Theft Auto
 *  LICENSE:     See LICENSE in the top level directory
 *  FILE:        multiplayer_sa/CMultiplayerSA_RenderInterpolation.h
 *
 *  Multi Theft Auto is available from https://www.multitheftauto.com/
 *
 *****************************************************************************/

#pragma once

// Smooth drawing while the fixed physics step is on: vehicles, peds, objects
// and the camera are drawn between their last two game steps.
namespace RenderInterpolation
{
    // Before each game step: remember where everything is.
    void BeforeStep();

    // After this frame's game steps: remember where the steps left everything.
    void AfterSteps();

    // Before the scene is drawn: move everything that moved in the last step
    // to the point between its last two steps given by alpha (0..1).
    void Apply(float alpha);

    // Put entities back where the physics left them, so that code running
    // after the scene is drawn (MTA's pulses, scripts) sees the real state.
    void RestoreEntities();

    // Put the camera back where the physics left it, before the next step.
    void RestoreCamera();

    // Forget everything (fixed step turned off).
    void Reset();
}
