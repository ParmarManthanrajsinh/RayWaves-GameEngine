# RayWaves Engine - API Reference

*Where code changes flow like waves 🌊*

This reference guide covers the essential classes and methods you'll use to build games with RayWaves.

---

## ⚡ rw — the simple API

`Engine/rw.h` is the recommended starting point. It is an umbrella header for
flat subsystem headers (`rw_input.h`, `rw_core.h`, `rw_audio.h`,
`rw_collision.h`, `rw_animation.h`, `rw_timer.h`, `rw_ui.h`), so existing
`#include "rw.h"` code keeps working. Everything is header-only and sits on top
of `GameMap`, so the lower-level API still applies when you need it.

```cpp
#include "rw.h"

class MyLevel : public rw::Level
{
public:
    MyLevel() : rw::Level("MyLevel") {}

protected:
    void OnStart() override;
    void OnUpdate(float dt) override;
    void OnDraw() override;   // world space
    void OnDrawUI() override; // screen space

private:
    rw::Texture m_Tex;
    rw::Entity* m_Player = nullptr;
};

RW_GAME(MyLevel) // exports the DLL entry points
```

### rw::Level

| Member | Description |
|--------|-------------|
| `Spawn(name, position, size, origin)` | Creates an entity, registers it with the editor, returns `Entity*`. A fifth `type` argument sets `Entity::type`. |
| `Destroy(entity)` / `ClearEntities()` | Removes entities and their editor registrations. |
| `Entities()` | `const std::vector<std::unique_ptr<Entity>>&` in spawn (= draw) order. |
| `Cam()` | `rw::Camera` for this level. |
| `SetBackground(color)` | Color passed to `ClearBackground` before `OnDraw`. |
| `OnStart()` | Rebuild the level here. Runs on load, restart, and hot reload. |
| `OnUpdate(dt)` | Per-frame logic. |
| `OnDraw()` | Per-frame world-space drawing, with `Cam()` already begin'd. |
| `OnDrawUI()` | Per-frame screen-space drawing (HUD). |
| `OnSave(out)` / `OnLoad(in)` | Extra `StateBag` state for hot reload; entity transforms are save/restored automatically. |

`rw::Level` implements `GetViewCamera`, `GetMutableViewCamera`, `Initialize`,
`Update`, `Draw`, `SaveState`, and `LoadState` as `final`.

### rw::Entity

| Field | Description |
|-------|-------------|
| `id` | Editor id (`0` when not registered). |
| `name`, `type` | Shown in the Scene hierarchy and Inspector. |
| `position` | World position of the anchor point. |
| `size` | Draw/selection size. |
| `origin` | Offset from `position` to the draw rect's top-left; `rw::Origin::Center` sets `-size/2`. |
| `rotation` | Degrees. |
| `visible` | Toggled by the hierarchy eye icon; respected by `rw::DrawSprite`. |

### rw::Texture / rw::Camera / helpers

| API | Description |
|-----|-------------|
| `rw::Texture::Load(path)` | Loads through `AssetResolver`; unloads the previous handle first. |
| `rw::Texture::Unload()` | Explicit unload; the destructor calls it too. |
| `rw::Camera::Follow(target, dt, speed)` | Smooth follow. |
| `rw::Camera::Snap(target)` | Instant move. |
| `rw::Camera::SetBounds(l, r, t, b)` | Clamp the camera to a level rect. |
| `rw::Camera::SetZoom` / `SetMinZoom` | Zoom control. |
| `rw::Camera::ScreenToWorld` / `WorldToScreen` | Coordinate conversion. |
| `rw::Camera::Begin()` / `rw::Camera::End()` | `BeginMode2D` / `EndMode2D` wrappers. |
| `rw::DrawSprite(texture, entity, tint)` | `DrawTexturePro` using the entity rect/rotation. |
| `rw::DrawEntityBox(entity, color)` | Outline the entity rect. |

### Input actions

```cpp
rw::ActionMap actions;
actions.Bind("left", { KEY_LEFT, KEY_A });
actions.Bind("right", { KEY_RIGHT, KEY_D });
actions.Bind("jump", KEY_SPACE);

if (actions.b_Pressed("jump")) { /* ... */ }
```

`ActionMap` groups keys behind named actions. `b_Down`, `b_Pressed`, and
`b_Released` route through the replay-aware `rw::IsKey*` functions, so
`rwcli run --input` drives actions exactly like real input. `Unbind`, `Clear`,
`b_IsBound`, and `BindingCount` are available for rebinding screens and tests.

### Audio and fonts

| API | Description |
|-----|-------------|
| `rw::Sound(path)` / `Load(path)` | RAII sound effect; resolves through `AssetResolver` and unloads on destruction/reload. |
| `rw::Music(path)` / `Load(path)` | RAII music stream. Call `Update()` once per frame and `Play`/`Pause`/`Resume`/`Stop`. |
| `rw::Font(path, size)` / `Load(path, size)` | RAII font handle; `Measure(text)` uses the loaded size. |
| `rw::Sound::Play` / `Stop` / `SetVolume` | Safe no-ops when the device is closed or the handle is invalid. |

All three are move-only and reload-safe: `Load` releases the previous handle
first. They stay inert when the audio device is not ready, so hot reload and
headless `rwcli` runs cannot touch a stale raylib handle.

### Collision

```cpp
rw::MoveResult hit = rw::MoveAndCollide(body, velocity, dt, solids);
if (hit.b_Grounded) { velocity.y = 0.0f; }
```

`rw::MoveAndCollide` resolves an X/Y axis-separated AABB sweep against a vector
of solid rectangles. It clamps `body` to the nearest platform edge, reports
`b_HitX`/`b_HitY`/`b_Grounded`, and skips solids that the body already overlaps
so it can escape instead of snapping backwards. `rw::b_Overlaps` is a quick
any-solid query.

### Sprite animation

```cpp
rw::SpriteSheet sheet;
sheet.Load("player.png", { 32.0f, 32.0f });

rw::Animator animator;
animator.AddClip("idle", 0, 4, 8.0f);
animator.AddClip("run", 4, 6, 12.0f);
animator.Play("run");
```

`Animator` is a GPU-free frame clock: call `Update(dt)` and use `FrameRect(sheet)`
with `DrawTexturePro`. Clips can loop or hold their last frame; `FrameIndex()`
returns an absolute sheet frame, so multiple clips can share one sheet.

### Timers and tweens

| API | Description |
|-----|-------------|
| `rw::Timer(duration, repeat)` | Countdown timer; `Update(dt)`, `b_IsDone`, `Remaining`, `Progress`, `Restart`, `Stop`. |
| `rw::Tween(&value, from, to, duration, easing, loop)` | Drives one float through an easing curve; `Update(dt)` writes the target. |
| `rw::Tween::Ease(easing, t)` | Shared easing functions: `Linear`, `EaseIn`, `EaseOut`, `EaseInOut`, `SmoothStep`. |

A one-shot timer stays done until restarted. A repeating timer wraps and keeps
running. The tween target must outlive the tween; use one tween per float and
keep the pointer stable.

### Replayable UI

```cpp
rw::UI ui;
if (ui.Button("Play", { 40.0f, 40.0f, 160.0f, 44.0f })) { StartGame(); }
ui.Checkbox("Mute", { 40.0f, 100.0f }, m_bMuted);
```

`rw::UI` is a small immediate-mode overlay helper. Button and checkbox input go
through the replay-aware `rw::GetMousePosition` and `rw::IsMouseButton*`
functions, so the same widgets work under `rwcli run --input`. A click requires
press and release on the same widget; releasing elsewhere cancels it. The only
retained state is the active press id. `b_HitTest` and `b_CompletedClick` are
pure helpers for custom widgets.

### rw::Game (multiple levels)

```cpp
class MyGame : public rw::Game
{
public:
    MyGame()
    {
        AddLevel<MenuLevel>("menu");
        AddLevel<PlayLevel>("play");
        Start("menu");
    }
};
RW_GAME(MyGame)
```

| Method | Description |
|--------|-------------|
| `AddLevel<T>(id, description)` | Registers a level (`GameMap` subclass). Chainable. |
| `Start(id)` | Initial level loaded on first `Initialize`. |
| `GoTo(id, force)` | Requests a transition; returns true when it happened or was queued. |

---

## 🗺️ GameMap

The `GameMap` class is the foundation of every level, scene, or screen in your game. Inherit from this class to create your logic.

### Core Methods

| Method | Description |
|--------|-------------|
| `void Initialize()` | Called once when the map is loaded. Setup variables and assets here. |
| `void Update(float delta_time)` | Called every frame (logic). `delta_time` is seconds since last frame. |
| `void Draw()` | Called every frame (rendering). Use Raylib draw functions here. |
| `void Cleanup()` | Called when the map is unloaded or game closes. |

### Transitions & properties

| Method | Description |
|--------|-------------|
| `RequestGotoMap("MapID")` | Request a switch to another registered map. |
| `GetMapName()` | Returns the ID string of the current map. |
| `GetViewCamera()` | Camera used to render the map; the editor uses it for selection and dragging. Default is identity. |
| `GetMutableViewCamera()` | Optional mutable camera pointer. Enables viewport pan, zoom, and frame in the editor. |
| `b_Uses3DView()` | True for 3D maps. The editor switches to world-space gizmos, 3D unprojection, and an editor-owned orbit camera. |
| `GetViewCamera3D()` | Gameplay Camera3D. Used in play mode, in the standalone runtime, and as the starting view for the editor camera. |
| `BeginView3D()` / `EndView3D()` | Begin/end 3D drawing. Uses the editor camera while stopped and `GetViewCamera3D()` otherwise. |
| `GetRenderCamera3D()` | Camera that will actually be used by `BeginView3D()` (editor override or gameplay camera). |
| `SetEditorViewCamera3D(camera)` | Host-only override applied by the editor. Do not call from gameplay code. |
| `SetTargetFPS(int fps)` | Set the target frame rate for this map. |
| `b_IsStandalone()` | True in the exported game runtime, false in the editor. Useful for cursor capture and runtime-only systems. |

### Example Implementation

```cpp
#include "../Engine/GameMap.h"

class Level1 : public GameMap 
{
public:
    void Initialize() override 
    {
        // Load textures, sounds, etc.
    }

    void Update(float delta_time) override 
    {
        // Move player
        if (IsKeyDown(KEY_RIGHT)) playerPos.x += 100 * delta_time;
        
        // Go to next level
        if (playerPos.x > 1000) RequestGotoMap("Level2");
    }

    void Draw() override 
    {
        ClearBackground(RAYWHITE);
        DrawCircleV(playerPos, 20, RED);
    }
    
private:
    Vector2 playerPos = {0, 0};
};
```

---

## 💾 State Preservation (Hot-Reloading)

To preserve data when the engine reloads your C++ code, you must opt-in by overriding the `SaveState` and `LoadState` virtual methods. The engine passes a `StateBag` object to safely store and retrieve primitive types. These functions are called automatically during a hot-reload transition: `SaveState` right before the old map instance is destroyed, and `LoadState` right after the new instance is constructed.

| Method | Description |
|--------|-------------|
| `void SaveState(StateBag& out) const` | Store your variables into the `out` bag here. |
| `void LoadState(const StateBag& in)` | Retrieve your variables from the `in` bag here. |

### StateBag Methods

The `StateBag` class provides safe getters and setters. Getters include a default value parameter which is returned if the key does not exist.

| Method | Description |
|--------|-------------|
| `SetFloat(key, val)` / `GetFloat(key, def)` | Store or retrieve a `float`. |
| `SetInt(key, val)` / `GetInt(key, def)` | Store or retrieve an `int`. |
| `SetBool(key, val)` / `GetBool(key, def)` | Store or retrieve a `bool`. |
| `SetString(key, val)` / `GetString(key, def)` | Store or retrieve a `std::string`. |
| `SetVector2(key, val)` / `GetVector2(key, def)` | Store or retrieve a Raylib `Vector2`. |

---

## 📦 MapManager

The `MapManager` handles registration and switching of maps. Most projects use
`rw::Game` (a thin `MapManager` subclass) from `RootManager.cpp`; the raw
`MapManager` API remains available for custom managers.

### Key Methods

| Method | Description |
|--------|-------------|
| `AddLevel<T>("ID", "description")` | `rw::Game` sugar for `RegisterMap<T>`. |
| `RegisterMap<T>("ID")` | Registers a map class `T` with a unique string ID. Returns the manager, so calls chain. |
| `Start("ID")` | `rw::Game` sugar for `SetInitialMap`: loads `ID` on `Initialize()`. |
| `b_GotoMap("ID")` | Switches to the specified map immediately. |
| `GetCurrentMapId()` | Returns the ID of the active map. |
| `GetAvailableMaps()` | Returns a list of all registered map IDs. |

### Registration Example

```cpp
// GameLogic/RootManager.cpp — RW_GAME provides the three exports
#include "Level1.h"
#include "Level2.h"
#include "rw.h"

class MyGame : public rw::Game
{
public:
    MyGame()
    {
        AddLevel<Level1>("Level1"); // "Level1" is the ID
        AddLevel<Level2>("Level2");
        Start("Level1");
    }
};

RW_GAME(MyGame)
```

Levels that request transitions from inside a callback call
`RequestGotoMap("Level2")`; the manager defers the swap until the current frame
returns.

> **ABI check:** The editor and runtime verify `GetGameLogicAbiVersion()` before loading a GameLogic DLL. A missing or mismatched version means the DLL was built against a different engine build — the load is rejected with a clear error instead of risking heap corruption across the DLL boundary. Additionally, `LoadDll` compares CRT imports of the host EXE and the DLL and refuses static-vs-dynamic CRT mixes for the same reason.

---

## 🎬 Scene Objects and Exposed Properties

The editor-authored `.scene` layer is readable from gameplay. The engine still
draws every scene sprite; game code treats the data as markers.

```cpp
protected:
    void OnSceneLoaded() override
    {
        for (const t_SceneObjectInfo* marker : SceneObjectsOfType("spawn"))
        {
            Spawn(marker->m_Name, marker->m_Position);
        }
    }
```

| API | Purpose |
|---|---|
| `SceneObjects()` | Every scene object in the active map (copied map-side). |
| `SceneObjectsOfType(type)` | Pointers whose `type` tag matches. |
| `FindSceneObject(name)` | One object by name, or `nullptr`. |
| `OnSceneLoaded()` | `rw::Level` hook: the scene snapshot arrived or changed. |

With a raw `MapManager`, read from `GetCurrentMap()->GetSceneObjects()`. The
manager itself does not store a snapshot.

`type` is free-form (`spawn`, `enemy`, `decor`, ...), set in the Inspector under
**Type / Tag** or with `rwcli scene --type`.

Gameplay values can also be exposed to the Inspector:

```cpp
m_Slime = Spawn("Slime", { 400, 300 }, { 64, 64 });
m_Slime->Expose("Speed", &m_Speed, 0.0f, 500.0f);
m_Slime->Expose("Health", &m_Health, 0, 100);
m_Slime->Expose("Flying", &m_bFlying);
m_Slime->Expose("Patrol", &m_PatrolRange);
```

Supported types: `float`, `int`, `bool`, `Vector2`. `rw::Level` carries the
values across hot reloads through `StateBag`; a full app restart resets them.

---

## ⚙️ GameConfig

Access and modify global engine settings like window resolution and VSync.

### t_WindowConfig Structure

```cpp
struct t_WindowConfig {
    int width = 1280;
    int height = 720;
    bool b_Fullscreen = false;
    bool b_Resizable = true;
    bool b_Vsync = true;
    int target_fps = 60;
    std::string title = "RayWaves Game";
};
```

### Accessing Config

```cpp
// Get the singleton instance
GameConfig& config = GameConfig::GetInstance();

// Load from file (config.ini)
config.m_bLoadFromFile();

// Access settings
t_WindowConfig& settings = config.GetWindowConfig();
settings.width = 1920;
settings.height = 1080;

// Save back to file
config.m_bSaveToFile();
```

---

## 🎮 GameEngine

The core engine class that manages the window and main loop. Usually, you won't need to touch this unless you are modifying the engine core.

| Method | Description |
|--------|-------------|
| `LaunchWindow(w, h, title)` | Opens the main game window. |
| `SetMap(map)` | Sets the active game map manually. |
| `ToggleFullscreen()` | Toggles between windowed and fullscreen. |
| `GetScene()` | Editor-authored sprite layer, saved as `Assets/<MapId>.scene`. |
| `b_SaveActiveScene()` | Writes the current scene file. |
| `b_LoadActiveScene()` | Reloads the current map's scene file. |

## 🧩 Scene

`Scene` is a flat list of `t_SceneObject` sprites. `GameEngine` draws it after
`GameMap::Draw()`, so gameplay code does not need to change. Objects use plain
raylib values:

```cpp
Scene& scene = engine.GetScene();
t_SceneObject& object = scene.AddObject("Crate");
object.m_TexturePath = "crate.png";
object.m_Position = { 400.0f, 300.0f };
object.m_Scale = { 2.0f, 2.0f };
```

Scene files live directly in `Assets/` as `<MapId>.scene` and are hand-editable.

## 🎮 Editor Entities

Gameplay objects can be edited in place without an ECS. The map registers a
pointer to the object's position:

```cpp
void MyMap::Initialize()
{
    AddEntity("Player", &m_PlayerPosition);
}
```

Optional fields (origin, type, rotation, visibility) use a designated
initializer:

```cpp
AddEntity("Player", &m_Position, &m_Size, { .Origin = { -32.0f, -32.0f }, .Type = "Player" });
```

3D entities can also expose Euler rotation for the viewport rotate gizmo:

```cpp
Vector3 m_Position3D{}, m_Size3D{ 1.0f, 1.0f, 1.0f }, m_Rotation3D{};
AddEntity("Prop", &m_Position3D, &m_Size3D, { .Rotation3D = &m_Rotation3D, .Type = "Prop" });
```

`m_Rotation3D` is in degrees and uses raylib's `MatrixRotateXYZ` order. `m_Size3D`
is edited by the 3D Scale gizmo. Both must point at stable storage.

| Method | Description |
|---|---|
| `AddEntity(name, position, size, options)` | One-line registration for 2D or 3D (`Vector3*`) positions. |
| `RegisterEditorEntity(name, position, size, id)` | Legacy short form. |
| `RegisterEditorEntity(t_EditorEntity)` | Full descriptor, including `m_Position3D` and `m_Rotation3D`. |
| `UnregisterEditorEntity(id)` | Removes one entity. |
| `ClearEditorEntities()` | Clears the registry; the engine does this before every `Initialize()`. |
| `GetEditorEntities()` | Returns the current registry (`std::list<t_EditorEntity>`); entity pointers remain stable. |

The editor caches IDs and rebuilds pointers every frame. Live edits are not
saved into the scene file. Use stable storage for dynamic entities and
re-register after spawn, despawn, or reset.

If the map renders through a `Camera2D`, expose it so the editor's selection
rectangle and dragging match the rendered world:

```cpp
Camera2D GetViewCamera() const override
{
    return m_Camera.GetRaylibCamera();
}
```

Maps without a camera can ignore this; identity is used by default.

To enable editor viewport navigation, also expose a mutable pointer:

```cpp
Camera2D* GetMutableViewCamera() override
{
    return m_Camera.GetRaylibCameraPtr();
}
```

When stopped, the viewport supports middle-mouse pan, mouse-wheel zoom at the
cursor, and `F` to frame the selection. The camera is saved on play and restored
on stop.

## 🖼️ UI with RayGUI

RayWaves now includes native support for the `raygui` library to easily create in-game user interfaces like menus, HUDs, and buttons.

### Using RayGUI

1. Include the header in your map file:
   ```cpp
   #include <raygui.h>
   ```
2. Call `raygui` functions directly in your `Draw()` method.

> [!WARNING]
> The engine already compiles the `raygui` implementation for you in the core static library. **Do NOT** use `#define RAYGUI_IMPLEMENTATION` in your game logic code, as this will cause linker errors.

### Example UI

```cpp
#include "../Engine/GameMap.h"
#include <raygui.h>

class UIMap : public GameMap 
{
    void Draw() override 
    {
        ClearBackground(RAYWHITE);
        
        // Draw a styled button
        if (GuiButton({ 100, 100, 200, 50 }, "Click Me!"))
        {
            // Handle button click
            RequestGotoMap("NextLevel");
        }
    }
};
```

---

## 📚 Raylib Cheat Sheet

Since RayWaves is built on Raylib, you have access to all standard Raylib functions. Here are the most common ones:

### Input

Prefer the replay-aware `rw` wrappers for gameplay; raw raylib input still works
but is not scriptable by `rwcli run --input`.

- `rw::IsKeyDown(KEY_SPACE)` - True if key is held
- `rw::IsKeyPressed(KEY_SPACE)` - True once when pressed
- `rw::GetMousePosition()` - Returns Vector2 mouse coordinates
- `rw::IsMouseButtonPressed(MOUSE_BUTTON_LEFT)` - True on click down
- `rw::ActionMap` - Groups keys behind named actions
- `rw::UI` - Replayable buttons and checkboxes

### Drawing
- `DrawTexture(tex, x, y, WHITE)` - Draw a loaded texture
- `DrawText("Hello", x, y, size, COLOR)` - Draw simple text
- `DrawRectangle(x, y, w, h, RED)` - Draw a filled rectangle
- `DrawCircle(x, y, r, BLUE)` - Draw a circle

### Audio

Prefer `rw::Sound`, `rw::Music`, and `rw::Font`; they resolve asset paths and
unload on hot reload. Raw raylib audio remains available.

- `rw::Sound::Play()` - Play a sound effect
- `rw::Music::Play()` / `Update()` - Start music and pump it every frame
- `rw::Music::SetVolume()` - Adjust music volume

---

*For full Raylib documentation, visit the [Raylib Cheatsheet](https://www.raylib.com/cheatsheet/cheatsheet.html).*