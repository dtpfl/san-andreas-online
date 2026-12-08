/*****************************************************************************
 *
 *  PROJECT:     Multi Theft Auto
 *  LICENSE:     See LICENSE in the top level directory
 *  FILE:        multiplayer_sa/CMultiplayerSA_RenderInterpolation.cpp
 *
 *  Multi Theft Auto is available from https://www.multitheftauto.com/
 *
 *****************************************************************************/

#include "StdInc.h"
#include "CMultiplayerSA_RenderInterpolation.h"

// Render interpolation for the fixed physics step.
//
// With the game step at a fixed rate and the screen drawn faster, most drawn
// frames run no step at all, and things would only move on the frames that do.
// So before the scene is drawn, everything that moved in the last step is put
// between where it was before that step and where the step left it, by how far
// real time has got towards the next step. Drawing then moves every frame.
//
// The real placement goes back before anything else reads it: entities right
// after the scene is drawn (before MTA's pulses and scripts), the camera before
// the next step. Physics, sync and scripts never see the drawn placement.
//
// Anything else that moves an entity between steps (MTA's remote player
// smoothing, attached elements, moveObject, scripts) is kept: the remembered
// placements are moved along with it, so it shows at once and nothing jumps.

namespace
{
    // Pools (GTA:SA 1.0 US). Slot sizes as PoolAllocStride in game_sa/CPoolSAInterface.h.
    constexpr std::uintptr_t kVehiclePoolAddress = 0xB74494;
    constexpr std::uintptr_t kPedPoolAddress = 0xB74490;
    constexpr std::uintptr_t kObjectPoolAddress = 0xB7449C;
    constexpr std::uint32_t  kVehicleSlotSize = 2584;
    constexpr std::uint32_t  kPedSlotSize = 1988;
    constexpr std::uint32_t  kObjectSlotSize = 412;

    constexpr std::uintptr_t kTheCameraAddress = 0xB6F028;

    // A step that moves something further than this is a teleport: draw it where it is.
    constexpr float kTeleportDistance = 20.0f;

    struct PoolHeader
    {
        std::uint8_t* objects;
        std::uint8_t* flags;  // per slot: bit 7 empty, bits 0-6 id
        int           size;
    };

    struct Placement
    {
        CVector right;
        CVector front;
        CVector up;
        CVector pos;
    };
    static_assert(sizeof(Placement) == 48, "Placement must be four packed vectors");

    struct Slot
    {
        CMatrix_Padded* matrix = nullptr;
        std::uint8_t    id = 0;
        bool            hasPrev = false;  // prev: placement before the last step
        bool            hasPost = false;  // post: placement after the last step
        bool            drawn = false;    // the matrix holds `shown`, not `post`
        Placement       prev{};
        Placement       post{};
        Placement       shown{};
    };

    Placement Read(const CMatrix_Padded& matrix)
    {
        return {matrix.vRight, matrix.vFront, matrix.vUp, matrix.vPos};
    }

    // Only the four vectors: the padding words hold GTA's matrix flags.
    void Write(CMatrix_Padded& matrix, const Placement& placement)
    {
        matrix.vRight = placement.right;
        matrix.vFront = placement.front;
        matrix.vUp = placement.up;
        matrix.vPos = placement.pos;
    }

    bool Same(const Placement& a, const Placement& b)
    {
        return std::memcmp(&a, &b, sizeof(Placement)) == 0;
    }

    float Dot(const CVector& a, const CVector& b)
    {
        return a.fX * b.fX + a.fY * b.fY + a.fZ * b.fZ;
    }

    CVector Lerp(const CVector& a, const CVector& b, float t)
    {
        return a + (b - a) * t;
    }

    CVector Normalized(CVector v)
    {
        v.Normalize();
        return v;
    }

    bool IsUnit(const CVector& v)
    {
        return std::fabs(v.LengthSquared() - 1.0f) < 0.02f;
    }

    // Rotation matrices only: a scaled or broken matrix is drawn as it is.
    bool IsRotation(const Placement& p)
    {
        return IsUnit(p.right) && IsUnit(p.front) && IsUnit(p.up);
    }

    // `from` turned into `to` by something outside the step; turn and move
    // `placement` the same way.
    Placement MoveAlong(const Placement& placement, const Placement& from, const Placement& to)
    {
        const auto turn = [&](const CVector& v) { return to.right * Dot(from.right, v) + to.front * Dot(from.front, v) + to.up * Dot(from.up, v); };
        return {turn(placement.right), turn(placement.front), turn(placement.up), to.pos + turn(placement.pos - from.pos)};
    }

    Placement Blend(const Placement& a, const Placement& b, float t)
    {
        Placement result;
        result.pos = Lerp(a.pos, b.pos, t);
        result.front = Normalized(Lerp(a.front, b.front, t));
        CVector up = Lerp(a.up, b.up, t);
        result.up = Normalized(up - result.front * Dot(up, result.front));
        CVector right = Lerp(a.right, b.right, t);
        right = right - result.front * Dot(right, result.front) - result.up * Dot(right, result.up);
        result.right = Normalized(right);
        return result;
    }

    // Start tracking a slot if it holds something new.
    void Claim(Slot& slot, CMatrix_Padded* matrix, std::uint8_t id)
    {
        if (slot.matrix != matrix || slot.id != id)
        {
            slot = Slot{};
            slot.matrix = matrix;
            slot.id = id;
        }
    }

    bool Holds(const Slot& slot, const CMatrix_Padded* matrix, std::uint8_t id)
    {
        return matrix && slot.matrix == matrix && slot.id == id;
    }

    // Puts the slot's matrix between its last two steps. Returns whether the matrix changed.
    bool ApplySlot(Slot& slot, float alpha)
    {
        if (!slot.hasPrev || !slot.hasPost)
            return false;

        const Placement current = Read(*slot.matrix);
        if (!Same(current, slot.post))
        {
            // Moved since the step by something else: keep that.
            if (IsRotation(current) && IsRotation(slot.post) && IsRotation(slot.prev))
                slot.prev = MoveAlong(slot.prev, slot.post, current);
            else
                slot.prev = current;
            slot.post = current;
        }

        if (Same(slot.prev, slot.post))
            return false;

        if ((slot.post.pos - slot.prev.pos).LengthSquared() > kTeleportDistance * kTeleportDistance || !IsRotation(slot.prev) || !IsRotation(slot.post) ||
            Dot(slot.prev.front, slot.post.front) < 0.0f || Dot(slot.prev.up, slot.post.up) < 0.0f)
        {
            slot.prev = slot.post;
            return false;
        }

        slot.shown = Blend(slot.prev, slot.post, alpha);
        Write(*slot.matrix, slot.shown);
        slot.drawn = true;
        return true;
    }

    // Puts the slot's matrix back to the step's result, unless something else
    // has changed it since. Returns whether the matrix changed.
    bool RestoreSlot(Slot& slot)
    {
        if (!slot.drawn)
            return false;
        slot.drawn = false;

        if (!Same(Read(*slot.matrix), slot.shown))
            return false;

        Write(*slot.matrix, slot.post);
        return true;
    }

    void UpdateEntityFrame(void* entity)
    {
        using UpdateRwMatrix_t = void(__thiscall*)(void*);
        using UpdateRwFrame_t = void(__thiscall*)(void*);
        reinterpret_cast<UpdateRwMatrix_t>(0x446F90)(entity);  // CEntity::UpdateRwMatrix
        reinterpret_cast<UpdateRwFrame_t>(0x532B00)(entity);   // CEntity::UpdateRwFrame
    }

    void UpdateCameraFrame(void* camera)
    {
        using CopyCameraMatrixToRWCam_t = void(__thiscall*)(void*, bool);
        using CalculateDerivedValues_t = void(__thiscall*)(void*, bool, bool);
        reinterpret_cast<CopyCameraMatrixToRWCam_t>(0x50AFA0)(camera, true);         // true: leave the old matrix
        reinterpret_cast<CalculateDerivedValues_t>(0x5150E0)(camera, false, false);  // inverse and frustum
    }

    class PoolTracker
    {
    public:
        PoolTracker(std::uintptr_t poolAddress, std::uint32_t slotSize) : m_poolAddress(poolAddress), m_slotSize(slotSize) {}

        // Calls f(entity, matrix, id, slot) for every used slot; forgets empty ones.
        template <class F>
        void ForEach(F&& f)
        {
            const PoolHeader* pool = *reinterpret_cast<PoolHeader**>(m_poolAddress);
            if (!pool || !pool->objects || !pool->flags || pool->size <= 0)
            {
                m_slots.clear();
                return;
            }

            const auto size = static_cast<std::size_t>(pool->size);
            if (m_slots.size() != size)
                m_slots.assign(size, Slot{});

            for (std::size_t i = 0; i < size; ++i)
            {
                const std::uint8_t flags = pool->flags[i];
                if (flags & 0x80)
                {
                    if (m_slots[i].matrix)
                        m_slots[i] = Slot{};
                    continue;
                }

                void* entity = pool->objects + i * m_slotSize;
                f(entity, reinterpret_cast<CPlaceableSAInterface*>(entity)->matrix, static_cast<std::uint8_t>(flags & 0x7F), m_slots[i]);
            }
        }

        void Clear() { m_slots.clear(); }

    private:
        std::uintptr_t    m_poolAddress;
        std::uint32_t     m_slotSize;
        std::vector<Slot> m_slots;
    };

    PoolTracker g_pools[] = {
        {kVehiclePoolAddress, kVehicleSlotSize},
        {kPedPoolAddress, kPedSlotSize},
        {kObjectPoolAddress, kObjectSlotSize},
    };

    Slot g_camera;
    bool g_entitiesDrawn = false;

    CPlaceableSAInterface* Camera()
    {
        return reinterpret_cast<CPlaceableSAInterface*>(kTheCameraAddress);
    }
}

namespace RenderInterpolation
{
    void BeforeStep()
    {
        for (PoolTracker& pool : g_pools)
        {
            pool.ForEach(
                [](void*, CMatrix_Padded* matrix, std::uint8_t id, Slot& slot)
                {
                    if (!matrix)
                    {
                        slot = Slot{};
                        return;
                    }
                    Claim(slot, matrix, id);
                    slot.prev = Read(*matrix);
                    slot.hasPrev = true;
                    slot.hasPost = false;
                });
        }

        if (CMatrix_Padded* matrix = Camera()->matrix)
        {
            Claim(g_camera, matrix, 0);
            g_camera.prev = Read(*matrix);
            g_camera.hasPrev = true;
            g_camera.hasPost = false;
        }
    }

    void AfterSteps()
    {
        for (PoolTracker& pool : g_pools)
        {
            pool.ForEach(
                [](void*, CMatrix_Padded* matrix, std::uint8_t id, Slot& slot)
                {
                    if (Holds(slot, matrix, id) && slot.hasPrev)
                    {
                        slot.post = Read(*matrix);
                        slot.hasPost = true;
                    }
                });
        }

        if (Holds(g_camera, Camera()->matrix, 0) && g_camera.hasPrev)
        {
            g_camera.post = Read(*g_camera.matrix);
            g_camera.hasPost = true;
        }
    }

    void Apply(float alpha)
    {
        alpha = std::clamp(alpha, 0.0f, 1.0f);

        for (PoolTracker& pool : g_pools)
        {
            pool.ForEach(
                [alpha](void* entity, CMatrix_Padded* matrix, std::uint8_t id, Slot& slot)
                {
                    if (Holds(slot, matrix, id) && ApplySlot(slot, alpha))
                    {
                        UpdateEntityFrame(entity);
                        g_entitiesDrawn = true;
                    }
                });
        }

        if (Holds(g_camera, Camera()->matrix, 0) && ApplySlot(g_camera, alpha))
            UpdateCameraFrame(Camera());
    }

    void RestoreEntities()
    {
        if (!g_entitiesDrawn)
            return;
        g_entitiesDrawn = false;

        for (PoolTracker& pool : g_pools)
        {
            pool.ForEach(
                [](void* entity, CMatrix_Padded* matrix, std::uint8_t id, Slot& slot)
                {
                    if (Holds(slot, matrix, id) && RestoreSlot(slot))
                        UpdateEntityFrame(entity);
                });
        }
    }

    void RestoreCamera()
    {
        if (Holds(g_camera, Camera()->matrix, 0) && RestoreSlot(g_camera))
            UpdateCameraFrame(Camera());
    }

    void Reset()
    {
        RestoreEntities();
        RestoreCamera();
        for (PoolTracker& pool : g_pools)
            pool.Clear();
        g_camera = Slot{};
    }
}
