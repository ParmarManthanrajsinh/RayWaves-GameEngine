# Editor

ImGui-based editor built as the `main` target and output as `RayWaves` (`RayWaves.exe` on Windows).

Key files:

- `GameEditor.cpp` — main loop and orchestration. Keep it thin.
- `Panels/` — self-registering panels implementing `IEditorPanel`.
  - `FileSystemPanel` — Levels / Assets / Code browser.
  - `SceneHierarchyPanel` — scene tree, selection, map switcher.
  - `InspectorPanel` — selected object properties.
  - `SceneWindow` — viewport, entity picking, Move/Rotate/Scale tools (`W`/`E`/`R`),
    snapping (`Shift+G`), MMB pan, wheel zoom, `F` frame.
- `GizmoMath` — pure snapping, rotation, anchored scaling, and oriented-box picking math.
- `EditorAssets` — flat asset listing, import, and relative-path helpers.
- `ExportService` — game export pipeline (UI-free, testable).
- `GameLogicLoader` — module shadow loading, ABI checks, hot reload.
- `platform/Win32/`, `platform/Posix/` — shell open, file association, PTY backend.
- `ProcessRunner` moved to `Runtime/`; link `RuntimeSupport` instead.
- `imgui/`, `rlImGui/`, `tinyfiledialogs/` — vendored dependencies.

Adding a panel: create a `.h/.cpp` pair in `Panels/`, implement `IEditorPanel`,
and self-register with `b_RegisterPanel<T>()` in the panel's `.cpp`.
