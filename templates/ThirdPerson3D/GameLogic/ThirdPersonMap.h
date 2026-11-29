#pragma once
#include "Engine/GameMap.h"
#include "Player.h"
#include "SceneTarget.h"
#include "ThirdPersonCamera.h"
#include <raylib.h>
#include <vector>

class ThirdPersonMap : public GameMap
{
public:
    ThirdPersonMap();
    ~ThirdPersonMap() override;

    void SetStandaloneMode(bool b_Standalone) override;
    bool b_Uses3DView() const override { return true; }
    Camera3D GetViewCamera3D() const override { return m_Camera.GetRaylibCamera(); }
    void Initialize() override;
    void Update(float delta_time) override;
    void Draw() override;

    void SaveState(StateBag& out) const override;
    void LoadState(const StateBag& in) override;

private:
    void BuildArena();
    void AddBox(Vector3 center, Vector3 size);
    void DrawArena() const;
    void DrawHud(int width, int height) const;
    Vector3 GetMoveInput() const;

    Player m_Player;
    ThirdPersonCamera m_Camera;
    SceneTarget m_SceneTarget;
    Vector3 m_PlayerEditorSize{ 0.8f, 1.8f, 0.8f };
    // Static prop that exposes every 3D editor transform, so the rotate and
    // scale gizmos can be tried without writing game code.
    Vector3 m_DemoPosition{ -4.0f, 0.5f, 4.0f };
    Vector3 m_DemoSize{ 1.0f, 1.0f, 1.0f };
    Vector3 m_DemoRotation{ 0.0f, 0.0f, 0.0f };
    std::vector<BoundingBox> m_Colliders;

    static constexpr float ARENA_HALF_SIZE = 20.0f;
};
