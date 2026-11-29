#define IMGUI_DEFINE_MATH_OPERATORS
#include "SceneWindow.h"
#include "../../Engine/Camera2DMath.h"
#include "../../Engine/GameEngine.h"
#include "../../Engine/MapManager.h"
#include "../../Engine/ProjectManager.h"
#include "../EditorPreferences.h"
#include "../GameEditor.h"
#include "../GizmoMath.h"
#include "../SceneCommands.h"
#include "ProcessRunner.h"

#include "../../Engine/Profiler.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <imgui.h>
#include <imgui_internal.h>
#include <limits>
#include <memory>
#include <numbers>
#include <raymath.h>
#include <rlImGui.h>
#include <tinyfiledialogs.h>
#include <vector>

namespace
{
Vector2 RotatePoint(Vector2 point, float degrees)
{
    const float radians = degrees * DEG2RAD;
    const float cosine = std::cos(radians);
    const float sine = std::sin(radians);
    return { (point.x * cosine) - (point.y * sine), (point.x * sine) + (point.y * cosine) };
}

float DistanceToSegment(ImVec2 point, ImVec2 start, ImVec2 end)
{
    const ImVec2 segment{ end.x - start.x, end.y - start.y };
    const float length_squared = (segment.x * segment.x) + (segment.y * segment.y);
    if (length_squared <= 0.0f)
    {
        return std::sqrt(((point.x - start.x) * (point.x - start.x)) + ((point.y - start.y) * (point.y - start.y)));
    }

    const float t = std::clamp(
        (((point.x - start.x) * segment.x) + ((point.y - start.y) * segment.y)) / length_squared, 0.0f, 1.0f);
    const ImVec2 closest{ start.x + segment.x * t, start.y + segment.y * t };
    return std::sqrt(((point.x - closest.x) * (point.x - closest.x)) + ((point.y - closest.y) * (point.y - closest.y)));
}

struct FGizmoBoxScreen
{
    ImVec2 m_Center{};
    ImVec2 m_Corners[4]{}; // top-left, top-right, bottom-right, bottom-left
    ImVec2 m_Edges[4]{}; // top, right, bottom, left
    ImVec2 m_RotateHandle{};
    float m_RotateRadius = 0.0f;
    bool m_bValid = false;
};

template <typename FWorldToScreen>
FGizmoBoxScreen BuildGizmoBoxScreen(
    Vector2 center_world, Vector2 size_world, float rotation, FWorldToScreen world_to_screen)
{
    FGizmoBoxScreen box;
    if (!std::isfinite(center_world.x) || !std::isfinite(center_world.y) || size_world.x <= 0.0f ||
        size_world.y <= 0.0f)
    {
        return box;
    }

    const Vector2 half{ size_world.x * 0.5f, size_world.y * 0.5f };
    const Vector2 local_corners[4] = { { -half.x, -half.y }, { half.x, -half.y }, { half.x, half.y },
        { -half.x, half.y } };

    const ImVec2 center = world_to_screen(center_world);
    box.m_Center = center;
    for (int index = 0; index < 4; ++index)
    {
        const Vector2 rotated = GizmoMath::Rotate(local_corners[index], rotation);
        box.m_Corners[index] = world_to_screen({ center_world.x + rotated.x, center_world.y + rotated.y });
    }

    const auto midpoint = [](ImVec2 left, ImVec2 right) -> ImVec2
    { return { (left.x + right.x) * 0.5f, (left.y + right.y) * 0.5f }; };
    box.m_Edges[0] = midpoint(box.m_Corners[0], box.m_Corners[1]); // top
    box.m_Edges[1] = midpoint(box.m_Corners[1], box.m_Corners[2]); // right
    box.m_Edges[2] = midpoint(box.m_Corners[2], box.m_Corners[3]); // bottom
    box.m_Edges[3] = midpoint(box.m_Corners[3], box.m_Corners[0]); // left

    const float dx = box.m_Edges[0].x - center.x;
    const float dy = box.m_Edges[0].y - center.y;
    const float length = std::sqrt((dx * dx) + (dy * dy));
    const ImVec2 direction = (length > 0.001f) ? ImVec2{ dx / length, dy / length } : ImVec2{ 0.0f, -1.0f };
    box.m_RotateRadius = GizmoMath::RotationRingRadiusPx(length);
    box.m_RotateHandle = { center.x + (direction.x * box.m_RotateRadius),
        center.y + (direction.y * box.m_RotateRadius) };
    box.m_bValid = true;
    return box;
}

Matrix CameraProjectionMatrix(const Camera3D& camera, float aspect)
{
    if (camera.projection == CAMERA_ORTHOGRAPHIC)
    {
        const float top = camera.fovy * 0.5f;
        const float right = top * aspect;
        return MatrixOrtho(-right, right, -top, top, 0.05f, 1000.0f);
    }
    return MatrixPerspective(camera.fovy * DEG2RAD, aspect, 0.05f, 1000.0f);
}

bool ProjectWorldToScene(
    Vector3 world, const Camera3D& camera, float scene_width, float scene_height, ImVec2& out_screen)
{
    const Matrix view = GetCameraMatrix(camera);
    const Matrix projection = CameraProjectionMatrix(camera, scene_width / std::max(scene_height, 1.0f));
    const Matrix view_projection = MatrixMultiply(view, projection);

    const float x = (view_projection.m0 * world.x) + (view_projection.m4 * world.y) + (view_projection.m8 * world.z) +
        view_projection.m12;
    const float y = (view_projection.m1 * world.x) + (view_projection.m5 * world.y) + (view_projection.m9 * world.z) +
        view_projection.m13;
    const float w = (view_projection.m3 * world.x) + (view_projection.m7 * world.y) + (view_projection.m11 * world.z) +
        view_projection.m15;

    if (w <= 0.0001f)
    {
        return false;
    }

    const float ndc_x = x / w;
    const float ndc_y = y / w;
    out_screen = { (ndc_x + 1.0f) * 0.5f * scene_width, (1.0f - ndc_y) * 0.5f * scene_height };
    return true;
}

bool UnprojectSceneToPlane(
    ImVec2 scene_point, const Camera3D& camera, float scene_width, float scene_height, float plane_y, Vector3& out)
{
    const Matrix view = GetCameraMatrix(camera);
    const Matrix projection = CameraProjectionMatrix(camera, scene_width / std::max(scene_height, 1.0f));

    const float ndc_x = ((scene_point.x / std::max(scene_width, 1.0f)) * 2.0f) - 1.0f;
    const float ndc_y = 1.0f - ((scene_point.y / std::max(scene_height, 1.0f)) * 2.0f);
    const Vector3 near_point = Vector3Unproject({ ndc_x, ndc_y, -1.0f }, projection, view);
    const Vector3 far_point = Vector3Unproject({ ndc_x, ndc_y, 1.0f }, projection, view);
    const Vector3 direction = Vector3Normalize(Vector3Subtract(far_point, near_point));

    if (std::fabs(direction.y) <= 0.0001f)
    {
        return false;
    }

    const float distance = (plane_y - near_point.y) / direction.y;
    if (distance <= 0.0f)
    {
        return false;
    }

    out = Vector3Add(near_point, Vector3Scale(direction, distance));
    return true;
}

// World-space reference grid for the stopped 2D viewport. Two line levels:
// minor lines every `grid_size`, brighter lines every fourth step. The stride
// is promoted when zoomed far out so a dense grid never floods the draw list.
template <typename FWorldToScreen>
void DrawWorldGrid(ImDrawList* draw_list, ImVec2 clip_min, ImVec2 clip_max, Vector2 world_min, Vector2 world_max,
    float grid_size, FWorldToScreen world_to_screen)
{
    if (grid_size < 1.0f)
    {
        return;
    }

    constexpr float c_MAX_LINES = 256.0f;

    float step = grid_size;
    if (((world_max.x - world_min.x) / step) > c_MAX_LINES || ((world_max.y - world_min.y) / step) > c_MAX_LINES)
    {
        step *= 4.0f;
    }
    if (((world_max.x - world_min.x) / step) > c_MAX_LINES || ((world_max.y - world_min.y) / step) > c_MAX_LINES)
    {
        return;
    }

    // Bounds the float->int grid indices: scenes live near the origin, and a
    // runaway pan should drop the grid rather than overflow the index.
    constexpr float c_MAX_ABS_COORD = 1.0e7f;
    if (std::fabs(world_min.x) > c_MAX_ABS_COORD || std::fabs(world_max.x) > c_MAX_ABS_COORD ||
        std::fabs(world_min.y) > c_MAX_ABS_COORD || std::fabs(world_max.y) > c_MAX_ABS_COORD)
    {
        return;
    }

    const int first_x = static_cast<int>(std::floor(world_min.x / step));
    const int last_x = static_cast<int>(std::ceil(world_max.x / step));
    const int first_y = static_cast<int>(std::floor(world_min.y / step));
    const int last_y = static_cast<int>(std::ceil(world_max.y / step));

    const ImU32 minor_color = IM_COL32(255, 255, 255, 18);
    const ImU32 major_color = IM_COL32(255, 255, 255, 46);

    draw_list->PushClipRect(clip_min, clip_max, true);

    for (int index = first_x; index <= last_x; ++index)
    {
        const float world_x = static_cast<float>(index) * step;
        const bool b_major = (index % 4) == 0;
        draw_list->AddLine(world_to_screen({ world_x, world_min.y }), world_to_screen({ world_x, world_max.y }),
            b_major ? major_color : minor_color, 1.0f);
    }
    for (int index = first_y; index <= last_y; ++index)
    {
        const float world_y = static_cast<float>(index) * step;
        const bool b_major = (index % 4) == 0;
        draw_list->AddLine(world_to_screen({ world_min.x, world_y }), world_to_screen({ world_max.x, world_y }),
            b_major ? major_color : minor_color, 1.0f);
    }

    draw_list->PopClipRect();
}
} // namespace

void SceneWindow::DrawToolbarBackground()
{
    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    ImVec2 toolbar_pos = ImGui::GetCursorScreenPos();
    ImVec2 toolbar_size = ImVec2(ImGui::GetContentRegionAvail().x, 40.0f);

    ImU32 toolbar_color_top = ImGui::GetColorU32(ImGuiCol_MenuBarBg);
    ImU32 toolbar_color_bottom = ImGui::GetColorU32(ImGuiCol_WindowBg);

    draw_list->AddRectFilledMultiColor(toolbar_pos,
        ImVec2(toolbar_pos.x + toolbar_size.x, toolbar_pos.y + toolbar_size.y), toolbar_color_top, toolbar_color_top,
        toolbar_color_bottom, toolbar_color_bottom);
}

void SceneWindow::s_fDrawSpinner(float radius, float thickness, const unsigned int& color)
{
    alignas(16) struct
    {
        float time;
        float start;
        float a_min;
        float a_max;
        float centre_x;
        float centre_y;
        float time_x8;
        float inv_num_segments;
        float angle_range;
    } vars{};

    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(radius * 2, radius * 2));
    ImDrawList* DrawList = ImGui::GetWindowDrawList();
    DrawList->PathClear();

    vars.time = static_cast<float>(ImGui::GetTime());
    constexpr int c_NUM_SEGMENTS = 30;
    vars.start = fabsf(sinf(vars.time * 1.8f) * (c_NUM_SEGMENTS - 5));

    vars.inv_num_segments = 1.0f / static_cast<float>(c_NUM_SEGMENTS);
    vars.time_x8 = vars.time * 8.0f;

    vars.a_min = std::numbers::pi_v<float> * 2.0f * vars.start * vars.inv_num_segments;
    vars.a_max = std::numbers::pi_v<float> * 2.0f * static_cast<float>(c_NUM_SEGMENTS - 3) * vars.inv_num_segments;
    vars.angle_range = vars.a_max - vars.a_min;

    const ImVec2 CENTER = ImVec2(pos.x + radius, pos.y + radius);
    vars.centre_x = CENTER.x;
    vars.centre_y = CENTER.y;

    for (int i = 0; i < c_NUM_SEGMENTS; ++i)
    {
        const float A = vars.a_min + ((static_cast<float>(i) * vars.inv_num_segments) * vars.angle_range);
        const float ANGLE = A + vars.time_x8;
        DrawList->PathLineTo(ImVec2(vars.centre_x + (cosf(ANGLE) * radius), vars.centre_y + (sinf(ANGLE) * radius)));
    }
    DrawList->PathStroke(color, 0, thickness);
}

bool SceneWindow::s_bIconButton(
    std::string_view label, std::string_view icon, const ImVec2& size, std::string_view tooltip)
{
    ImGui::PushID(label.data());
    bool b_Clicked = ImGui::Button(icon.data(), size);

    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("%.*s", static_cast<int>(tooltip.size()), tooltip.data());
    }
    ImGui::PopID();
    return b_Clicked;
}

void SceneWindow::Draw(GameEditor* editor)
{
    SCOPED_TIMER("panel_scene_window");
    t_EditorPreferences& prefs = EditorPreferences::GetInstance().GetPreferences();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowMenuButtonPosition = ImGuiDir_Left;

    ImGui::Begin(ICON_FA_IMAGE " Viewport", nullptr, ImGuiWindowFlags_NoTitleBar);

    ImGuiDockNode* node = ImGui::DockBuilderGetNode(0x00000001);
    if (node != nullptr)
    {
        node->LocalFlags |= ImGuiDockNodeFlags_HiddenTabBar;
    }

    DrawToolbarBackground();

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4, 4));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4, 2));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.0f);

    float toolbar_height = 40.0f;
    float button_height = 32.0f;
    float vertical_offset = (toolbar_height - button_height) / 2.0f;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + vertical_offset);
    const float toolbar_button_y = ImGui::GetCursorPosY();

    const GameEditor::EPlayState play_state = editor->GetPlayState();

    std::string_view primary_icon = ICON_FA_PLAY;
    std::string_view primary_tooltip = "Play";
    std::string_view status_icon = ICON_FA_STOP;
    std::string_view status_label = " STOPPED";
    ImVec4 status_color(0.7f, 0.15f, 0.15f, 1.0f);
    if (play_state == GameEditor::EPlayState::Playing)
    {
        primary_icon = ICON_FA_PAUSE;
        primary_tooltip = "Pause";
        status_icon = ICON_FA_PLAY;
        status_label = " PLAYING";
        status_color = ImVec4(0.15f, 0.6f, 0.15f, 1.0f);
    }
    else if (play_state == GameEditor::EPlayState::Paused)
    {
        primary_icon = ICON_FA_PLAY;
        primary_tooltip = "Resume";
        status_icon = ICON_FA_PAUSE;
        status_label = " PAUSED";
        status_color = ImVec4(0.65f, 0.45f, 0.1f, 1.0f);
    }

    const std::string status_full = std::string(status_icon) + std::string(status_label);
    const float status_w = ImGui::CalcTextSize(status_full.c_str()).x + 32.0f;
    const float spacing_x = ImGui::GetStyle().ItemSpacing.x;
    const float total_center_w = (32.0f * 11.0f) + status_w + (11.0f * spacing_x) + 24.0f;

    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - total_center_w) * 0.5f);

    // Play / Pause / Resume
    if (s_bIconButton("play_pause_btn", primary_icon, ImVec2(32, 32), primary_tooltip))
    {
        switch (play_state)
        {
            case GameEditor::EPlayState::Stopped:
                editor->SetPlayState(GameEditor::EPlayState::Playing);
                break;
            case GameEditor::EPlayState::Playing:
                editor->SetPlayState(GameEditor::EPlayState::Paused);
                break;
            case GameEditor::EPlayState::Paused:
                editor->SetPlayState(GameEditor::EPlayState::Playing);
                break;
        }
    }

    ImGui::SameLine();

    // Stop returns to the editor camera. Disabled while already stopped.
    {
        const bool b_can_stop = play_state != GameEditor::EPlayState::Stopped;
        if (!b_can_stop)
        {
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.5f);
        }
        if (s_bIconButton("stop_btn", ICON_FA_STOP, ImVec2(32, 32), "Stop") && b_can_stop)
        {
            editor->SetPlayState(GameEditor::EPlayState::Stopped);
        }
        if (!b_can_stop)
        {
            ImGui::PopStyleVar();
        }
    }

    ImGui::SameLine();

    // Step advances exactly one fixed 1/60s frame; only meaningful while paused.
    {
        const bool b_can_step = play_state == GameEditor::EPlayState::Paused;
        if (!b_can_step)
        {
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.5f);
        }
        if (s_bIconButton("step_btn", ICON_FA_FORWARD_STEP, ImVec2(32, 32), "Step (paused only)") && b_can_step)
        {
            editor->StepOnce();
        }
        if (!b_can_step)
        {
            ImGui::PopStyleVar();
        }
    }

    ImGui::SameLine();

    // Restart reloads through MapManager. Plain GameMap projects have none,
    // so the button is disabled there rather than doing nothing on click.
    MapManager* restart_map_manager = editor->GetMapManager();
    const bool b_CanRestart = restart_map_manager != nullptr;
    if (!b_CanRestart)
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.5f);
    if (s_bIconButton("restart_btn", ICON_FA_ARROW_ROTATE_RIGHT, ImVec2(32, 32),
            b_CanRestart ? "Restart" : "Restart unavailable: project has no MapManager") &&
        b_CanRestart)
    {
        editor->SetPlayState(GameEditor::EPlayState::Stopped);
        editor->InvalidateEditorEntities();
        restart_map_manager->b_ReloadCurrentMap();
    }
    if (!b_CanRestart)
        ImGui::PopStyleVar();

    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 8.0f);

    const auto draw_tool_button = [&](ETransformTool tool, const char* id, const char* icon, const char* tooltip)
    {
        const bool b_active = prefs.SceneTransformTool == static_cast<int>(tool);
        const ImVec4 text_color = b_active ? ImGui::GetStyle().Colors[ImGuiCol_HeaderActive]
                                           : ImGui::GetStyle().Colors[ImGuiCol_TextDisabled];
        if (b_active)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyle().Colors[ImGuiCol_Header]);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::GetStyle().Colors[ImGuiCol_HeaderHovered]);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::GetStyle().Colors[ImGuiCol_HeaderActive]);
        }
        ImGui::PushStyleColor(ImGuiCol_Text, text_color);
        const bool b_clicked = s_bIconButton(id, icon, ImVec2(32, 32), tooltip);
        ImGui::PopStyleColor();
        if (b_active)
        {
            ImGui::PopStyleColor(3);
        }
        if (b_clicked)
        {
            prefs.SceneTransformTool = static_cast<int>(tool);
            EditorPreferences::GetInstance().m_bSaveToFile();
            m_GizmoMode = EGizmoMode::None;
            m_GizmoHandle = -1;
            m_GizmoStarts.clear();
            m_bGizmoEntity = false;
            m_bGizmo3D = false;
            m_bDragging = false;
            m_bDraggingEntity = false;
            m_DragStarts.clear();
        }
    };

    draw_tool_button(ETransformTool::Move, "tool_move", ICON_FA_ARROWS_UP_DOWN_LEFT_RIGHT, "Move (W)");
    ImGui::SameLine();
    draw_tool_button(ETransformTool::Rotate, "tool_rotate", ICON_FA_ROTATE, "Rotate (E)");
    ImGui::SameLine();
    draw_tool_button(ETransformTool::Scale, "tool_scale", ICON_FA_UP_RIGHT_AND_DOWN_LEFT_FROM_CENTER, "Scale (R)");

    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 12);

    // Status pill
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(16.0f, 4.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 12.0f);

    ImGui::PushStyleColor(ImGuiCol_Button, status_color);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, status_color);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, status_color);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));

    ImGui::Button(status_full.c_str(), ImVec2(0, 32.0f));

    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(4);

    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 12.0f);

    // Restore
    if (s_bIconButton("restore_btn", ICON_FA_ARROW_ROTATE_LEFT, ImVec2(32, 32), "Reset Game"))
    {
        editor->SetPlayState(GameEditor::EPlayState::Stopped);
        if (!editor->b_ReloadGameLogic())
            editor->GetGameEngine().ResetMap();
    }

    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 5);

    // Clean
    if (s_bIconButton("clean_btn", ICON_FA_TRASH_CAN, ImVec2(32, 32), "Delete Build Folder"))
    {
        if (ProjectManager::b_HasOpenProject())
        {
            auto raywaves_build =
                std::filesystem::path(ProjectManager::GetCurrent().m_RootPath) / ".raywaves" / "build";
            if (std::filesystem::exists(raywaves_build))
                std::filesystem::remove_all(raywaves_build);
        }
    }

    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 5);

    // Performance Toggle
    const ImVec4 STATS_COLOR = editor->m_bShowPerformanceStats ? ImGui::GetStyle().Colors[ImGuiCol_Text]
                                                               : ImGui::GetStyle().Colors[ImGuiCol_TextDisabled];
    ImGui::PushStyleColor(ImGuiCol_Text, STATS_COLOR);

    if (s_bIconButton("perf_btn", ICON_FA_CHART_LINE, ImVec2(32, 32), "Performance Overlay"))
        editor->m_bShowPerformanceStats = !editor->m_bShowPerformanceStats;
    ImGui::PopStyleColor();
    ImGui::SameLine();

    // Terminal Toggle
    const ImVec4 TERM_COLOR = editor->m_bShowTerminal ? ImGui::GetStyle().Colors[ImGuiCol_Text]
                                                      : ImGui::GetStyle().Colors[ImGuiCol_TextDisabled];
    ImGui::PushStyleColor(ImGuiCol_Text, TERM_COLOR);
    if (s_bIconButton("term_btn", ICON_FA_TERMINAL, ImVec2(32, 32), "Terminal"))
        editor->m_bShowTerminal = !editor->m_bShowTerminal;
    ImGui::PopStyleColor();
    ImGui::SameLine();

    // Compile
    const float button_sz = 32.0f + (ImGui::GetStyle().FramePadding.x * 2.0f);
    float status_sz = 0.0f;
    std::string compile_label;
    if (editor->b_IsCompiling)
    {
        compile_label = "Compiling " + prefs.BuildConfig + "...";
        status_sz = 20.0f + (3.0f * spacing_x) + ImGui::CalcTextSize(compile_label.c_str()).x + 32.0f;
    }

    const float avail = ImGui::GetContentRegionAvail().x;
    const float pos_x = ImGui::GetCursorPosX() + avail - button_sz - status_sz;

    if (pos_x > ImGui::GetCursorPosX())
        ImGui::SetCursorPosX(pos_x);

    if (editor->b_IsCompiling)
    {
        ImGui::SetCursorPosY(toolbar_button_y + ((button_height - 20.0f) * 0.5f));
        s_fDrawSpinner(10.0f, 2.0f, ImGui::GetColorU32(ImVec4(0.2f, 0.8f, 0.2f, 1.0f)));

        ImGui::SameLine();
        ImGui::SetCursorPosY(toolbar_button_y + ((button_height - ImGui::GetTextLineHeight()) * 0.5f));
        ImGui::TextColored(ImVec4(0.2f, 0.8f, 0.2f, 1.0f), "%s", compile_label.c_str());

        ImGui::SameLine();
        ImGui::SetCursorPosY(toolbar_button_y);
        if (s_bIconButton("cancel_build_btn", ICON_FA_XMARK, ImVec2(32, 32), "Cancel Build"))
            editor->CancelBuild();

        ImGui::SameLine();
        ImGui::SetCursorPosY(toolbar_button_y);
    }

    const bool b_Disabled = editor->b_IsCompiling.load();
    if (b_Disabled)
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.5f);

    if (s_bIconButton("compile_btn", ICON_FA_HAMMER, ImVec2(32, 32), "Recompile"))
    {
        if (!b_Disabled)
        {
            editor->CompileGameLogic();
        }
    }

    if (b_Disabled)
        ImGui::PopStyleVar();
    ImGui::PopStyleVar(3);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild(
        "ViewportArea", ImVec2(0, 0), 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    RenderTexture2D* display = editor->m_bUseOpaquePass ? &editor->m_DisplayTexture : &editor->m_RaylibTexture;
    const Texture2D texture = display->texture;

    if (texture.id != 0)
    {
        const ImVec2 area = ImGui::GetContentRegionAvail();
        float image_scale =
            std::min(area.x / static_cast<float>(texture.width), area.y / static_cast<float>(texture.height));
        if (image_scale <= 0.0f)
        {
            image_scale = 1.0f;
        }

        const ImVec2 image_size{ static_cast<float>(texture.width) * image_scale,
            static_cast<float>(texture.height) * image_scale };
        ImVec2 image_min = ImGui::GetCursorScreenPos();
        image_min.x += (area.x - image_size.x) * 0.5f;
        image_min.y += (area.y - image_size.y) * 0.5f;
        const ImVec2 image_max{ image_min.x + image_size.x, image_min.y + image_size.y };

        ImGui::SetCursorScreenPos(image_min);
        ImGui::Image(static_cast<ImTextureID>(texture.id), image_size, ImVec2(0.0f, 0.0f), ImVec2(1.0f, -1.0f));

        const bool b_image_hovered = ImGui::IsItemHovered();
        Scene& scene = editor->GetScene();
        const float scene_scale = image_size.x / static_cast<float>(editor->m_SceneSettings.m_SceneWidth);

        GameMap* active_map = editor->GetActiveMap();
        const Camera2D view_camera = (active_map != nullptr) ? active_map->GetViewCamera()
                                                             : Camera2D{ { 0.0f, 0.0f }, { 0.0f, 0.0f }, 0.0f, 1.0f };
        Camera2D* mutable_camera = editor->GetMutableActiveViewCamera();

        auto screen_to_scene = [image_min, scene_scale](ImVec2 point) -> Vector2
        {
            if (scene_scale <= 0.0f)
            {
                return { 0.0f, 0.0f };
            }
            return { (point.x - image_min.x) / scene_scale, (point.y - image_min.y) / scene_scale };
        };

        auto scene_to_world = [view_camera](Vector2 scene_point) -> Vector2
        { return GetScreenToWorld2D(scene_point, view_camera); };

        auto world_to_scene = [view_camera](Vector2 world_point) -> Vector2
        { return GetWorldToScreen2D(world_point, view_camera); };

        auto object_rect = [](const t_SceneObject& object) -> Rectangle
        {
            float width = 32.0f;
            float height = 32.0f;
            if (IsTextureValid(object.m_Texture))
            {
                if (object.m_Source.width > 0.0f && object.m_Source.height > 0.0f)
                {
                    width = object.m_Source.width;
                    height = object.m_Source.height;
                }
                else
                {
                    width = static_cast<float>(object.m_Texture.width);
                    height = static_cast<float>(object.m_Texture.height);
                }
            }
            return { object.m_Position.x, object.m_Position.y, width * object.m_Scale.x, height * object.m_Scale.y };
        };

        auto entity_rect = [](const GameEditor::FEditorEntityRef& entity) -> Rectangle
        {
            const float width = (entity.m_Size != nullptr) ? entity.m_Size->x : 32.0f;
            const float height = (entity.m_Size != nullptr) ? entity.m_Size->y : 32.0f;
            return { entity.m_Position->x + entity.m_Origin.x, entity.m_Position->y + entity.m_Origin.y, width,
                height };
        };

        auto object_base_size = [](const t_SceneObject& object) -> Vector2
        {
            if (!IsTextureValid(object.m_Texture))
            {
                return { 32.0f, 32.0f };
            }
            if (object.m_Source.width > 0.0f && object.m_Source.height > 0.0f)
            {
                return { object.m_Source.width, object.m_Source.height };
            }
            return { static_cast<float>(object.m_Texture.width), static_cast<float>(object.m_Texture.height) };
        };

        auto scene_to_screen = [image_min, scene_scale](Vector2 scene_point) -> ImVec2
        { return { image_min.x + (scene_point.x * scene_scale), image_min.y + (scene_point.y * scene_scale) }; };

        auto world_to_screen = [&scene_to_screen, &world_to_scene](Vector2 world_point) -> ImVec2
        { return scene_to_screen(world_to_scene(world_point)); };

        // Reference grid sits on the world origin and is drawn after the scene
        // texture but before selection outlines and handles. 3D maps have no 2D
        // world plane, so the grid only applies to the 2D view.
        if (!editor->b_IsPlaying && prefs.SceneGridEnabled && !editor->b_ActiveMapUses3DView())
        {
            const Vector2 world_a = scene_to_world(screen_to_scene(image_min));
            const Vector2 world_b = scene_to_world(screen_to_scene(image_max));
            const Vector2 world_min{ std::min(world_a.x, world_b.x), std::min(world_a.y, world_b.y) };
            const Vector2 world_max{ std::max(world_a.x, world_b.x), std::max(world_a.y, world_b.y) };

            DrawWorldGrid(ImGui::GetWindowDrawList(), image_min, image_max, world_min, world_max, prefs.SceneGridSize,
                [&world_to_screen](Vector2 world_point) { return world_to_screen(world_point); });
        }

        // Selected outlines. Drawn even while playing so the selection stays
        // visible, but editing handles are stopped-only.
        Vector2 object_center_world{};
        Vector2 object_base{ 32.0f, 32.0f };
        bool b_has_object_selection = false;

        const auto draw_scene_object_outline = [&](const t_SceneObject& selected, bool b_primary)
        {
            const Vector2 base = object_base_size(selected);
            const Vector2 local_corners[4] = {
                { 0.0f, 0.0f },
                { base.x * selected.m_Scale.x, 0.0f },
                { base.x * selected.m_Scale.x, base.y * selected.m_Scale.y },
                { 0.0f, base.y * selected.m_Scale.y },
            };

            ImVec2 corners[4];
            for (int index = 0; index < 4; ++index)
            {
                const Vector2 rotated = RotatePoint(local_corners[index], selected.m_Rotation);
                corners[index] = world_to_screen({
                    selected.m_Position.x + rotated.x,
                    selected.m_Position.y + rotated.y,
                });
            }

            ImGui::GetWindowDrawList()->AddPolyline(
                corners, 4, IM_COL32(120, 200, 255, 235), ImDrawFlags_Closed, b_primary ? 2.0f : 1.0f);

            if (b_primary)
            {
                object_base = base;
                const Vector2 half = { base.x * selected.m_Scale.x * 0.5f, base.y * selected.m_Scale.y * 0.5f };
                const Vector2 rotated_center = RotatePoint(half, selected.m_Rotation);
                object_center_world = {
                    selected.m_Position.x + rotated_center.x,
                    selected.m_Position.y + rotated_center.y,
                };
            }
        };

        if (editor->m_SelectionKind == GameEditor::EEditorSelectionKind::GameplayEntity)
        {
            for (const uint64_t id : editor->GetSelectedEditorEntityIds())
            {
                for (const GameEditor::FEditorEntityRef& entity : editor->GetEditorEntities())
                {
                    if (entity.m_Id != id || entity.m_Position == nullptr)
                    {
                        continue;
                    }

                    const Rectangle rect = entity_rect(entity);
                    const Vector2 center{ rect.x + (rect.width * 0.5f), rect.y + (rect.height * 0.5f) };
                    const float rotation = (entity.m_Rotation != nullptr) ? *entity.m_Rotation : 0.0f;
                    const FGizmoBoxScreen box =
                        BuildGizmoBoxScreen(center, { rect.width, rect.height }, rotation, world_to_screen);
                    if (box.m_bValid)
                    {
                        ImGui::GetWindowDrawList()->AddPolyline(
                            box.m_Corners, 4, IM_COL32(120, 200, 255, 235), ImDrawFlags_Closed, 1.5f);
                    }
                    break;
                }
            }
        }
        else if (editor->m_SelectionKind == GameEditor::EEditorSelectionKind::SceneObject)
        {
            // Draw the primary last so its thicker outline stays on top.
            for (const uint32_t id : editor->GetSelectedSceneObjectIds())
            {
                const bool b_primary = id == editor->m_SelectedSceneObjectId;
                if (b_primary)
                {
                    continue;
                }
                if (const t_SceneObject* selected = scene.FindObject(id))
                {
                    draw_scene_object_outline(*selected, false);
                }
            }

            if (const t_SceneObject* primary = scene.FindObject(editor->m_SelectedSceneObjectId))
            {
                draw_scene_object_outline(*primary, true);
                b_has_object_selection = true;
            }
        }

        bool b_gizmo_consumed = false;
        bool b_camera_navigating = false;
        if (!editor->b_IsPlaying && b_has_object_selection)
        {
            t_SceneObject* selected = editor->GetSelectedSceneObject();
            if (selected != nullptr)
            {
                if ((m_GizmoMode != EGizmoMode::None) &&
                    (m_bGizmo3D || m_bGizmoEntity || (m_GizmoObjectId != selected->m_Id)))
                {
                    m_GizmoMode = EGizmoMode::None;
                    m_GizmoHandle = -1;
                }

                const ETransformTool tool = static_cast<ETransformTool>(std::clamp(prefs.SceneTransformTool, 0, 2));
                const Vector2 primary_size{ object_base.x * selected->m_Scale.x, object_base.y * selected->m_Scale.y };
                const FGizmoBoxScreen box =
                    BuildGizmoBoxScreen(object_center_world, primary_size, selected->m_Rotation, world_to_screen);

                const auto object_center = [&](const t_SceneObject& object) -> Vector2
                {
                    const Vector2 base = object_base_size(object);
                    const Vector2 half{ base.x * object.m_Scale.x * 0.5f, base.y * object.m_Scale.y * 0.5f };
                    const Vector2 rotated = RotatePoint(half, object.m_Rotation);
                    return { object.m_Position.x + rotated.x, object.m_Position.y + rotated.y };
                };

                Vector2 group_center = object_center_world;
                int selected_count = 0;
                Vector2 center_sum{};
                for (const uint32_t id : editor->GetSelectedSceneObjectIds())
                {
                    if (const t_SceneObject* object = scene.FindObject(id))
                    {
                        const Vector2 object_center_value = object_center(*object);
                        center_sum.x += object_center_value.x;
                        center_sum.y += object_center_value.y;
                        ++selected_count;
                    }
                }
                if (selected_count > 0)
                {
                    group_center = { center_sum.x / static_cast<float>(selected_count),
                        center_sum.y / static_cast<float>(selected_count) };
                }

                const ImVec2 center = box.m_Center;
                const ImVec2 axis_x_end{ center.x + 56.0f, center.y };
                const ImVec2 axis_y_end{ center.x, center.y - 56.0f };
                constexpr float c_HANDLE_RADIUS = 7.0f;
                const ImVec2 mouse = ImGui::GetIO().MousePos;

                const auto hover_circle = [&](ImVec2 point, float radius) -> bool
                {
                    return ((mouse.x - point.x) * (mouse.x - point.x)) + ((mouse.y - point.y) * (mouse.y - point.y)) <=
                        (radius * radius);
                };
                const auto hover_rect = [&](ImVec2 point, float radius) -> bool
                {
                    return (mouse.x >= point.x - radius) && (mouse.x <= point.x + radius) &&
                        (mouse.y >= point.y - radius) && (mouse.y <= point.y + radius);
                };

                int hovered_corner = -1;
                int hovered_edge = -1;
                bool b_hover_center = false;
                bool b_hover_x = false;
                bool b_hover_y = false;
                bool b_hover_rotate = false;

                if (box.m_bValid)
                {
                    if (tool == ETransformTool::Move)
                    {
                        b_hover_center = hover_circle(center, c_HANDLE_RADIUS);
                        b_hover_x = DistanceToSegment(mouse, center, axis_x_end) <= c_HANDLE_RADIUS;
                        b_hover_y = DistanceToSegment(mouse, center, axis_y_end) <= c_HANDLE_RADIUS;
                        if (b_hover_center || b_hover_x || b_hover_y)
                        {
                            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        }
                    }
                    else if (tool == ETransformTool::Rotate)
                    {
                        const float dx = mouse.x - center.x;
                        const float dy = mouse.y - center.y;
                        const float distance = std::sqrt((dx * dx) + (dy * dy));
                        b_hover_rotate = (std::fabs(distance - box.m_RotateRadius) <= c_HANDLE_RADIUS) ||
                            hover_circle(box.m_RotateHandle, c_HANDLE_RADIUS + 2.0f);
                        if (b_hover_rotate)
                        {
                            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
                        }
                    }
                    else
                    {
                        for (int index = 0; index < 4; ++index)
                        {
                            if (hover_rect(box.m_Corners[index], c_HANDLE_RADIUS))
                            {
                                hovered_corner = index;
                                break;
                            }
                        }
                        if (hovered_corner < 0)
                        {
                            for (int index = 0; index < 4; ++index)
                            {
                                if (hover_rect(box.m_Edges[index], c_HANDLE_RADIUS))
                                {
                                    hovered_edge = index;
                                    break;
                                }
                            }
                        }

                        if (hovered_corner >= 0)
                        {
                            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
                        }
                        else if (hovered_edge == 0 || hovered_edge == 2)
                        {
                            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
                        }
                        else if (hovered_edge == 1 || hovered_edge == 3)
                        {
                            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
                        }
                    }
                }

                if ((m_GizmoMode == EGizmoMode::None) && b_image_hovered &&
                    ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                {
                    m_GizmoHandle = -1;
                    if (tool == ETransformTool::Move)
                    {
                        if (b_hover_center)
                        {
                            m_GizmoMode = EGizmoMode::Move;
                        }
                        else if (b_hover_x)
                        {
                            m_GizmoMode = EGizmoMode::AxisX;
                        }
                        else if (b_hover_y)
                        {
                            m_GizmoMode = EGizmoMode::AxisY;
                        }
                    }
                    else if (tool == ETransformTool::Rotate)
                    {
                        if (b_hover_rotate)
                        {
                            m_GizmoMode = EGizmoMode::Rotate;
                        }
                    }
                    else
                    {
                        if (hovered_corner >= 0)
                        {
                            m_GizmoMode = EGizmoMode::Scale;
                            m_GizmoHandle = hovered_corner;
                        }
                        else if (hovered_edge >= 0)
                        {
                            m_GizmoMode =
                                (hovered_edge == 1 || hovered_edge == 3) ? EGizmoMode::ScaleX : EGizmoMode::ScaleY;
                            m_GizmoHandle = hovered_edge;
                        }
                    }

                    if (m_GizmoMode != EGizmoMode::None)
                    {
                        m_bGizmo3D = false;
                        m_bGizmoEntity = false;
                        m_GizmoObjectId = selected->m_Id;
                        m_GizmoStartPosition = selected->m_Position;
                        m_GizmoStartScale = selected->m_Scale;
                        m_GizmoStartSize = primary_size;
                        m_GizmoStartRotation = selected->m_Rotation;
                        m_GizmoStartCenter = (tool == ETransformTool::Rotate || m_GizmoMode == EGizmoMode::Scale)
                            ? group_center
                            : object_center_world;
                        m_GizmoBaseSize = object_base;
                        m_GizmoStartWorldMouse = scene_to_world(screen_to_scene(mouse));
                        m_GizmoStartAngle = std::atan2(mouse.y - center.y, mouse.x - center.x) * RAD2DEG;

                        m_GizmoStarts.clear();
                        const bool b_group_mode = (tool == ETransformTool::Move) || (tool == ETransformTool::Rotate) ||
                            (m_GizmoMode == EGizmoMode::Scale);
                        m_bGizmoGroupDrag = b_group_mode && (selected_count > 1);

                        const auto push_start = [&](const t_SceneObject& object)
                        {
                            FDragStart start;
                            start.m_SceneId = object.m_Id;
                            start.m_Position = object.m_Position;
                            start.m_Scale = object.m_Scale;
                            start.m_Rotation = object.m_Rotation;
                            m_GizmoStarts.push_back(start);
                        };

                        if (m_bGizmoGroupDrag)
                        {
                            for (const uint32_t id : editor->GetSelectedSceneObjectIds())
                            {
                                if (const t_SceneObject* object = scene.FindObject(id))
                                {
                                    push_start(*object);
                                }
                            }
                        }
                        if (m_GizmoStarts.empty())
                        {
                            push_start(*selected);
                        }
                        b_gizmo_consumed = true;
                    }
                }

                if ((m_GizmoMode != EGizmoMode::None) && !m_bGizmoEntity && (m_GizmoObjectId == selected->m_Id))
                {
                    if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
                    {
                        const Vector2 world_mouse = scene_to_world(screen_to_scene(ImGui::GetIO().MousePos));
                        const bool b_snap = prefs.SceneSnapEnabled;

                        if ((m_GizmoMode == EGizmoMode::Move) || (m_GizmoMode == EGizmoMode::AxisX) ||
                            (m_GizmoMode == EGizmoMode::AxisY))
                        {
                            Vector2 next = m_GizmoStartPosition;
                            if (m_GizmoMode == EGizmoMode::Move)
                            {
                                next = { m_GizmoStartPosition.x + (world_mouse.x - m_GizmoStartWorldMouse.x),
                                    m_GizmoStartPosition.y + (world_mouse.y - m_GizmoStartWorldMouse.y) };
                            }
                            else if (m_GizmoMode == EGizmoMode::AxisX)
                            {
                                next.x = m_GizmoStartPosition.x + (world_mouse.x - m_GizmoStartWorldMouse.x);
                            }
                            else
                            {
                                next.y = m_GizmoStartPosition.y + (world_mouse.y - m_GizmoStartWorldMouse.y);
                            }

                            if (b_snap)
                            {
                                next = GizmoMath::SnapVector2(next, prefs.SceneSnapStep);
                            }
                            if (m_GizmoMode == EGizmoMode::AxisX)
                            {
                                next.y = m_GizmoStartPosition.y;
                            }
                            else if (m_GizmoMode == EGizmoMode::AxisY)
                            {
                                next.x = m_GizmoStartPosition.x;
                            }

                            const Vector2 delta{ next.x - m_GizmoStartPosition.x, next.y - m_GizmoStartPosition.y };
                            for (const FDragStart& start : m_GizmoStarts)
                            {
                                if (t_SceneObject* object = scene.FindObject(start.m_SceneId))
                                {
                                    object->m_Position = { start.m_Position.x + delta.x, start.m_Position.y + delta.y };
                                }
                            }
                            scene.MarkDirty();
                            b_gizmo_consumed = true;
                        }
                        else if (m_GizmoMode == EGizmoMode::Rotate)
                        {
                            const ImVec2 center_screen = box.m_Center;
                            const float current_angle =
                                std::atan2(mouse.y - center_screen.y, mouse.x - center_screen.x) * RAD2DEG;
                            float delta_degrees = GizmoMath::WrapDegrees(current_angle - m_GizmoStartAngle);
                            if (b_snap)
                            {
                                const float snapped = GizmoMath::SnapAngleDegrees(
                                    m_GizmoStartRotation + delta_degrees, prefs.SceneAngleSnapDegrees);
                                delta_degrees = GizmoMath::WrapDegrees(snapped - m_GizmoStartRotation);
                            }

                            const Vector2 pivot = m_GizmoStartCenter;
                            for (const FDragStart& start : m_GizmoStarts)
                            {
                                t_SceneObject* object = scene.FindObject(start.m_SceneId);
                                if (object == nullptr)
                                {
                                    continue;
                                }

                                const Vector2 base = object_base_size(*object);
                                const Vector2 half{ base.x * start.m_Scale.x * 0.5f, base.y * start.m_Scale.y * 0.5f };
                                const Vector2 old_center{
                                    start.m_Position.x + RotatePoint(half, start.m_Rotation).x,
                                    start.m_Position.y + RotatePoint(half, start.m_Rotation).y,
                                };
                                Vector2 new_center = old_center;
                                if (m_bGizmoGroupDrag)
                                {
                                    const Vector2 offset{ old_center.x - pivot.x, old_center.y - pivot.y };
                                    const Vector2 rotated = RotatePoint(offset, delta_degrees);
                                    new_center = { pivot.x + rotated.x, pivot.y + rotated.y };
                                }

                                const float new_rotation = GizmoMath::WrapDegrees(start.m_Rotation + delta_degrees);
                                const Vector2 new_half = RotatePoint(half, new_rotation);
                                object->m_Rotation = new_rotation;
                                object->m_Scale = start.m_Scale;
                                object->m_Position = { new_center.x - new_half.x, new_center.y - new_half.y };
                            }
                            scene.MarkDirty();
                            b_gizmo_consumed = true;
                        }
                        else if ((m_GizmoMode == EGizmoMode::Scale) || (m_GizmoMode == EGizmoMode::ScaleX) ||
                            (m_GizmoMode == EGizmoMode::ScaleY))
                        {
                            Vector2 local_handle{ 0.0f, 0.0f };
                            const bool b_uniform = (m_GizmoMode == EGizmoMode::Scale);
                            if (b_uniform)
                            {
                                switch (m_GizmoHandle)
                                {
                                    case 0:
                                        local_handle = { -1.0f, -1.0f };
                                        break;
                                    case 1:
                                        local_handle = { 1.0f, -1.0f };
                                        break;
                                    case 2:
                                        local_handle = { 1.0f, 1.0f };
                                        break;
                                    case 3:
                                        local_handle = { -1.0f, 1.0f };
                                        break;
                                    default:
                                        break;
                                }
                            }
                            else
                            {
                                switch (m_GizmoHandle)
                                {
                                    case 0:
                                        local_handle = { 0.0f, -1.0f };
                                        break; // top
                                    case 1:
                                        local_handle = { 1.0f, 0.0f };
                                        break; // right
                                    case 2:
                                        local_handle = { 0.0f, 1.0f };
                                        break; // bottom
                                    case 3:
                                        local_handle = { -1.0f, 0.0f };
                                        break; // left
                                    default:
                                        break;
                                }
                            }

                            const Vector2 start_size{ m_GizmoBaseSize.x * m_GizmoStartScale.x,
                                m_GizmoBaseSize.y * m_GizmoStartScale.y };
                            const Vector2 start_half{ start_size.x * 0.5f, start_size.y * 0.5f };
                            const Vector2 rotated_half = RotatePoint(start_half, m_GizmoStartRotation);
                            const GizmoMath::FBox2D start_box{ { m_GizmoStartPosition.x + rotated_half.x,
                                                                   m_GizmoStartPosition.y + rotated_half.y },
                                start_size, m_GizmoStartRotation };

                            const Vector2 drag_point =
                                b_snap ? GizmoMath::SnapVector2(world_mouse, prefs.SceneSnapStep) : world_mouse;
                            const GizmoMath::FBox2D scaled =
                                GizmoMath::ScaleBox2D(start_box, local_handle, drag_point, b_uniform, 0.05f);

                            float factor = 1.0f;
                            Vector2 new_scale = m_GizmoStartScale;
                            if (b_uniform)
                            {
                                factor = (start_size.x > 0.0001f) ? (scaled.m_Size.x / start_size.x) : 1.0f;
                                if (b_snap)
                                {
                                    factor = GizmoMath::SnapValue(factor, prefs.SceneScaleSnapStep);
                                }
                                factor = std::clamp(factor, 0.01f, 100.0f);
                            }
                            else
                            {
                                if (local_handle.x != 0.0f)
                                {
                                    new_scale.x = scaled.m_Size.x / std::max(m_GizmoBaseSize.x, 0.0001f);
                                    if (b_snap)
                                    {
                                        new_scale.x = GizmoMath::SnapValue(new_scale.x, prefs.SceneScaleSnapStep);
                                    }
                                }
                                if (local_handle.y != 0.0f)
                                {
                                    new_scale.y = scaled.m_Size.y / std::max(m_GizmoBaseSize.y, 0.0001f);
                                    if (b_snap)
                                    {
                                        new_scale.y = GizmoMath::SnapValue(new_scale.y, prefs.SceneScaleSnapStep);
                                    }
                                }
                                new_scale.x = std::clamp(new_scale.x, 0.01f, 100.0f);
                                new_scale.y = std::clamp(new_scale.y, 0.01f, 100.0f);
                            }

                            if (b_uniform && m_bGizmoGroupDrag)
                            {
                                const Vector2 pivot = m_GizmoStartCenter;
                                for (const FDragStart& start : m_GizmoStarts)
                                {
                                    t_SceneObject* object = scene.FindObject(start.m_SceneId);
                                    if (object == nullptr)
                                    {
                                        continue;
                                    }

                                    const Vector2 base = object_base_size(*object);
                                    const Vector2 half{ base.x * start.m_Scale.x * 0.5f,
                                        base.y * start.m_Scale.y * 0.5f };
                                    const Vector2 old_center{ start.m_Position.x +
                                            RotatePoint(half, start.m_Rotation).x,
                                        start.m_Position.y + RotatePoint(half, start.m_Rotation).y };
                                    const Vector2 new_center{ pivot.x + ((old_center.x - pivot.x) * factor),
                                        pivot.y + ((old_center.y - pivot.y) * factor) };
                                    const Vector2 object_scale{ start.m_Scale.x * factor, start.m_Scale.y * factor };
                                    const Vector2 new_half{ base.x * object_scale.x * 0.5f,
                                        base.y * object_scale.y * 0.5f };
                                    const Vector2 new_rotated_half = RotatePoint(new_half, start.m_Rotation);
                                    object->m_Scale = object_scale;
                                    object->m_Rotation = start.m_Rotation;
                                    object->m_Position = { new_center.x - new_rotated_half.x,
                                        new_center.y - new_rotated_half.y };
                                }
                            }
                            else
                            {
                                const Vector2 new_size{ m_GizmoBaseSize.x * new_scale.x,
                                    m_GizmoBaseSize.y * new_scale.y };
                                const Vector2 anchor{ start_box.m_Center.x -
                                        RotatePoint({ local_handle.x * start_size.x * 0.5f,
                                                        local_handle.y * start_size.y * 0.5f },
                                            m_GizmoStartRotation)
                                            .x,
                                    start_box.m_Center.y -
                                        RotatePoint({ local_handle.x * start_size.x * 0.5f,
                                                        local_handle.y * start_size.y * 0.5f },
                                            m_GizmoStartRotation)
                                            .y };
                                const Vector2 rotated_center_offset = RotatePoint(
                                    { local_handle.x * new_size.x * 0.5f, local_handle.y * new_size.y * 0.5f },
                                    m_GizmoStartRotation);
                                const Vector2 new_center{ anchor.x + rotated_center_offset.x,
                                    anchor.y + rotated_center_offset.y };
                                const Vector2 new_half{ new_size.x * 0.5f, new_size.y * 0.5f };
                                const Vector2 rotated_new_half = RotatePoint(new_half, m_GizmoStartRotation);
                                selected->m_Scale = new_scale;
                                selected->m_Rotation = m_GizmoStartRotation;
                                selected->m_Position = { new_center.x - rotated_new_half.x,
                                    new_center.y - rotated_new_half.y };
                            }
                            scene.MarkDirty();
                            b_gizmo_consumed = true;
                        }
                    }
                    else
                    {
                        std::vector<SceneCommands::FSceneObjectTransformEntry> entries;
                        for (const FDragStart& start : m_GizmoStarts)
                        {
                            t_SceneObject* object = scene.FindObject(start.m_SceneId);
                            if (object == nullptr)
                            {
                                continue;
                            }

                            const SceneCommands::FSceneObjectTransform after = SceneCommands::ReadTransform(*object);
                            if (start.m_Position.x == after.m_Position.x && start.m_Position.y == after.m_Position.y &&
                                start.m_Rotation == after.m_Rotation && start.m_Scale.x == after.m_Scale.x &&
                                start.m_Scale.y == after.m_Scale.y)
                            {
                                continue;
                            }

                            SceneCommands::FSceneObjectTransformEntry entry;
                            entry.m_Id = start.m_SceneId;
                            entry.m_Before = { start.m_Position, start.m_Rotation, start.m_Scale };
                            entry.m_After = after;
                            entries.push_back(entry);
                        }
                        if (!entries.empty())
                        {
                            const char* command_name = (m_GizmoMode == EGizmoMode::Rotate)
                                ? "Rotate Objects"
                                : (((m_GizmoMode == EGizmoMode::Scale) || (m_GizmoMode == EGizmoMode::ScaleX) ||
                                       (m_GizmoMode == EGizmoMode::ScaleY))
                                          ? "Scale Objects"
                                          : "Move Objects");
                            editor->GetCommandStack().Record(
                                std::make_unique<SceneCommands::SceneObjectsTransformCommand>(
                                    scene, std::move(entries), command_name));
                        }
                        m_GizmoStarts.clear();
                        m_bGizmoGroupDrag = false;
                        m_GizmoHandle = -1;
                        m_GizmoMode = EGizmoMode::None;
                    }
                }

                // Draw handles after applying input so they track the object.
                ImDrawList* draw_list = ImGui::GetWindowDrawList();
                const ImU32 axis_x_color = IM_COL32(235, 90, 90, 220);
                const ImU32 axis_y_color = IM_COL32(100, 210, 130, 220);
                const ImU32 handle_fill = IM_COL32(245, 245, 245, 235);
                const ImU32 handle_edge = IM_COL32(20, 20, 20, 220);

                const ImU32 active_color = IM_COL32(255, 210, 80, 240);

                if (box.m_bValid && (tool == ETransformTool::Move))
                {
                    if (m_GizmoMode == EGizmoMode::AxisX)
                    {
                        draw_list->AddLine(center, axis_y_end, IM_COL32(100, 210, 130, 70), 1.5f);
                    }
                    if (m_GizmoMode == EGizmoMode::AxisY)
                    {
                        draw_list->AddLine(center, axis_x_end, IM_COL32(235, 90, 90, 70), 1.5f);
                    }

                    draw_list->AddLine(
                        center, axis_x_end, (m_GizmoMode == EGizmoMode::AxisX) ? active_color : axis_x_color, 2.0f);
                    draw_list->AddTriangleFilled(axis_x_end, ImVec2(axis_x_end.x - 9.0f, axis_x_end.y - 5.0f),
                        ImVec2(axis_x_end.x - 9.0f, axis_x_end.y + 5.0f),
                        (m_GizmoMode == EGizmoMode::AxisX) ? active_color : axis_x_color);
                    draw_list->AddLine(
                        center, axis_y_end, (m_GizmoMode == EGizmoMode::AxisY) ? active_color : axis_y_color, 2.0f);
                    draw_list->AddTriangleFilled(axis_y_end, ImVec2(axis_y_end.x - 5.0f, axis_y_end.y + 9.0f),
                        ImVec2(axis_y_end.x + 5.0f, axis_y_end.y + 9.0f),
                        (m_GizmoMode == EGizmoMode::AxisY) ? active_color : axis_y_color);

                    draw_list->AddRectFilled(ImVec2(center.x - 4.0f, center.y - 4.0f),
                        ImVec2(center.x + 4.0f, center.y + 4.0f), handle_fill);
                    draw_list->AddRect(ImVec2(center.x - 4.0f, center.y - 4.0f),
                        ImVec2(center.x + 4.0f, center.y + 4.0f), handle_edge);
                }
                else if (box.m_bValid && (tool == ETransformTool::Rotate))
                {
                    const ImU32 ring_color =
                        (m_GizmoMode == EGizmoMode::Rotate) ? active_color : IM_COL32(255, 210, 80, 200);
                    draw_list->AddCircle(center, box.m_RotateRadius, ring_color, 64, 2.0f);
                    draw_list->AddCircleFilled(box.m_RotateHandle, 6.0f, handle_fill);
                    draw_list->AddCircle(box.m_RotateHandle, 6.0f, ring_color, 24, 1.5f);

                    // Cardinal ticks make the ring readable against busy sprites.
                    for (int index = 0; index < 4; ++index)
                    {
                        const float angle = static_cast<float>(index) * (PI * 0.5f);
                        const ImVec2 outer{ center.x + std::cos(angle) * (box.m_RotateRadius + 5.0f),
                            center.y + std::sin(angle) * (box.m_RotateRadius + 5.0f) };
                        const ImVec2 inner{ center.x + std::cos(angle) * (box.m_RotateRadius - 5.0f),
                            center.y + std::sin(angle) * (box.m_RotateRadius - 5.0f) };
                        draw_list->AddLine(inner, outer, ring_color, 1.5f);
                    }
                }
                else if (box.m_bValid && (tool == ETransformTool::Scale))
                {
                    for (int index = 0; index < 4; ++index)
                    {
                        const ImVec2 corner = box.m_Corners[index];
                        const ImU32 color =
                            (m_GizmoMode == EGizmoMode::Scale && m_GizmoHandle == index) ? active_color : handle_fill;
                        draw_list->AddRectFilled(
                            ImVec2(corner.x - 4.0f, corner.y - 4.0f), ImVec2(corner.x + 4.0f, corner.y + 4.0f), color);
                        draw_list->AddRect(ImVec2(corner.x - 4.0f, corner.y - 4.0f),
                            ImVec2(corner.x + 4.0f, corner.y + 4.0f), handle_edge);
                    }

                    for (int index = 0; index < 4; ++index)
                    {
                        const ImVec2 edge = box.m_Edges[index];
                        const bool b_active = ((m_GizmoMode == EGizmoMode::ScaleX) && (index == 1 || index == 3) &&
                                                  m_GizmoHandle == index) ||
                            ((m_GizmoMode == EGizmoMode::ScaleY) && (index == 0 || index == 2) &&
                                m_GizmoHandle == index);
                        draw_list->AddRectFilled(ImVec2(edge.x - 3.0f, edge.y - 3.0f),
                            ImVec2(edge.x + 3.0f, edge.y + 3.0f), b_active ? active_color : handle_fill);
                        draw_list->AddRect(
                            ImVec2(edge.x - 3.0f, edge.y - 3.0f), ImVec2(edge.x + 3.0f, edge.y + 3.0f), handle_edge);
                    }
                }
            }
        }
        else if (editor->b_IsPlaying)
        {
            m_GizmoMode = EGizmoMode::None;
            m_bGizmoEntity = false;
            m_bGizmo3D = false;
        }

        // 2D gameplay entities get the same move gizmo as scene sprites. Size is
        // intentionally not exposed here: gameplay code owns what "size" means,
        // so the Inspector remains the place to edit it.
        if (!editor->b_IsPlaying && !editor->b_ActiveMapUses3DView())
        {
            const GameEditor::FEditorEntityRef* selected_entity = editor->GetSelectedEditorEntity();
            if ((selected_entity != nullptr) && (selected_entity->m_Position != nullptr))
            {
                if ((m_GizmoMode != EGizmoMode::None) &&
                    (!m_bGizmoEntity || (m_GizmoObjectId != selected_entity->m_Id)))
                {
                    m_GizmoMode = EGizmoMode::None;
                }

                const auto find_entity = [&](uint64_t id) -> GameEditor::FEditorEntityRef*
                {
                    for (GameEditor::FEditorEntityRef& entity : editor->GetEditorEntities())
                    {
                        if (entity.m_Id == id)
                        {
                            return &entity;
                        }
                    }
                    return nullptr;
                };

                const Rectangle primary_rect = entity_rect(*selected_entity);
                const Vector2 primary_size{ primary_rect.width, primary_rect.height };
                const Vector2 entity_center_world{ primary_rect.x + (primary_rect.width * 0.5f),
                    primary_rect.y + (primary_rect.height * 0.5f) };
                const float primary_rotation =
                    (selected_entity->m_Rotation != nullptr) ? *selected_entity->m_Rotation : 0.0f;
                const ETransformTool tool = static_cast<ETransformTool>(std::clamp(prefs.SceneTransformTool, 0, 2));
                const FGizmoBoxScreen box =
                    BuildGizmoBoxScreen(entity_center_world, primary_size, primary_rotation, world_to_screen);

                Vector2 group_center = entity_center_world;
                int selected_count = 0;
                Vector2 center_sum{};
                for (const uint64_t id : editor->GetSelectedEditorEntityIds())
                {
                    const GameEditor::FEditorEntityRef* entity = find_entity(id);
                    if ((entity != nullptr) && (entity->m_Position != nullptr))
                    {
                        const Rectangle rect = entity_rect(*entity);
                        center_sum.x += rect.x + (rect.width * 0.5f);
                        center_sum.y += rect.y + (rect.height * 0.5f);
                        ++selected_count;
                    }
                }
                if (selected_count > 0)
                {
                    group_center = { center_sum.x / static_cast<float>(selected_count),
                        center_sum.y / static_cast<float>(selected_count) };
                }

                const ImVec2 center = box.m_Center;
                const ImVec2 axis_x_end{ center.x + 56.0f, center.y };
                const ImVec2 axis_y_end{ center.x, center.y - 56.0f };
                constexpr float c_HandleRadius = 7.0f;
                const ImVec2 mouse = ImGui::GetIO().MousePos;

                const auto hover_circle = [&](ImVec2 point, float radius) -> bool
                {
                    return ((mouse.x - point.x) * (mouse.x - point.x)) + ((mouse.y - point.y) * (mouse.y - point.y)) <=
                        (radius * radius);
                };
                const auto hover_rect = [&](ImVec2 point, float radius) -> bool
                {
                    return (mouse.x >= point.x - radius) && (mouse.x <= point.x + radius) &&
                        (mouse.y >= point.y - radius) && (mouse.y <= point.y + radius);
                };

                int hovered_corner = -1;
                int hovered_edge = -1;
                bool b_hover_center = false;
                bool b_hover_x = false;
                bool b_hover_y = false;
                bool b_hover_rotate = false;
                const bool b_has_rotation = (selected_entity->m_Rotation != nullptr);
                const bool b_has_size = (selected_entity->m_Size != nullptr);

                if (box.m_bValid)
                {
                    if (tool == ETransformTool::Move)
                    {
                        b_hover_center = hover_circle(center, c_HandleRadius);
                        b_hover_x = DistanceToSegment(mouse, center, axis_x_end) <= c_HandleRadius;
                        b_hover_y = DistanceToSegment(mouse, center, axis_y_end) <= c_HandleRadius;
                        if (b_hover_center || b_hover_x || b_hover_y)
                        {
                            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        }
                    }
                    else if (tool == ETransformTool::Rotate)
                    {
                        const float dx = mouse.x - center.x;
                        const float dy = mouse.y - center.y;
                        const float distance = std::sqrt((dx * dx) + (dy * dy));
                        b_hover_rotate = (std::fabs(distance - box.m_RotateRadius) <= c_HandleRadius) ||
                            hover_circle(box.m_RotateHandle, c_HandleRadius + 2.0f);
                        if (b_hover_rotate)
                        {
                            if (b_has_rotation)
                            {
                                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
                            }
                            else
                            {
                                ImGui::SetMouseCursor(ImGuiMouseCursor_NotAllowed);
                                ImGui::SetTooltip(
                                    "Rotation is not exposed for this entity. Pass .Rotation to AddEntity.");
                            }
                        }
                    }
                    else if ((tool == ETransformTool::Scale) && b_has_size)
                    {
                        for (int index = 0; index < 4; ++index)
                        {
                            if (hover_rect(box.m_Corners[index], c_HandleRadius))
                            {
                                hovered_corner = index;
                                break;
                            }
                        }
                        if (hovered_corner < 0)
                        {
                            for (int index = 0; index < 4; ++index)
                            {
                                if (hover_rect(box.m_Edges[index], c_HandleRadius))
                                {
                                    hovered_edge = index;
                                    break;
                                }
                            }
                        }

                        if (hovered_corner >= 0)
                        {
                            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
                        }
                        else if (hovered_edge == 0 || hovered_edge == 2)
                        {
                            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
                        }
                        else if (hovered_edge == 1 || hovered_edge == 3)
                        {
                            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
                        }
                    }
                }

                if ((m_GizmoMode == EGizmoMode::None) && b_image_hovered &&
                    ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                {
                    m_GizmoHandle = -1;
                    if (tool == ETransformTool::Move)
                    {
                        if (b_hover_center)
                        {
                            m_GizmoMode = EGizmoMode::Move;
                        }
                        else if (b_hover_x)
                        {
                            m_GizmoMode = EGizmoMode::AxisX;
                        }
                        else if (b_hover_y)
                        {
                            m_GizmoMode = EGizmoMode::AxisY;
                        }
                    }
                    else if ((tool == ETransformTool::Rotate) && b_hover_rotate && b_has_rotation)
                    {
                        m_GizmoMode = EGizmoMode::Rotate;
                    }
                    else if ((tool == ETransformTool::Scale) && b_has_size)
                    {
                        if (hovered_corner >= 0)
                        {
                            m_GizmoMode = EGizmoMode::Scale;
                            m_GizmoHandle = hovered_corner;
                        }
                        else if (hovered_edge >= 0)
                        {
                            m_GizmoMode =
                                (hovered_edge == 1 || hovered_edge == 3) ? EGizmoMode::ScaleX : EGizmoMode::ScaleY;
                            m_GizmoHandle = hovered_edge;
                        }
                    }

                    if (m_GizmoMode != EGizmoMode::None)
                    {
                        m_bGizmoEntity = true;
                        m_bGizmo3D = false;
                        m_GizmoObjectId = selected_entity->m_Id;
                        m_GizmoStartPosition = *selected_entity->m_Position;
                        m_GizmoStartSize = primary_size;
                        m_GizmoStartRotation = primary_rotation;
                        m_GizmoStartCenter = (tool == ETransformTool::Rotate || m_GizmoMode == EGizmoMode::Scale)
                            ? group_center
                            : entity_center_world;
                        m_GizmoStartWorldMouse = scene_to_world(screen_to_scene(mouse));
                        m_GizmoStartAngle = std::atan2(mouse.y - center.y, mouse.x - center.x) * RAD2DEG;

                        m_GizmoStarts.clear();
                        const bool b_group_mode = (tool == ETransformTool::Move) || (tool == ETransformTool::Rotate) ||
                            (m_GizmoMode == EGizmoMode::Scale);
                        m_bGizmoGroupDrag = b_group_mode && (selected_count > 1);

                        const auto push_start = [&](const GameEditor::FEditorEntityRef& entity)
                        {
                            FDragStart start;
                            start.m_EntityId = entity.m_Id;
                            start.m_Position = *entity.m_Position;
                            start.m_Size = (entity.m_Size != nullptr) ? *entity.m_Size : Vector2{ 32.0f, 32.0f };
                            start.m_Rotation = (entity.m_Rotation != nullptr) ? *entity.m_Rotation : 0.0f;
                            m_GizmoStarts.push_back(start);
                        };

                        if (m_bGizmoGroupDrag)
                        {
                            for (const uint64_t id : editor->GetSelectedEditorEntityIds())
                            {
                                const GameEditor::FEditorEntityRef* entity = find_entity(id);
                                if ((entity != nullptr) && (entity->m_Position != nullptr))
                                {
                                    push_start(*entity);
                                }
                            }
                        }
                        if (m_GizmoStarts.empty())
                        {
                            push_start(*selected_entity);
                        }
                        b_gizmo_consumed = true;
                    }
                }

                if (m_bGizmoEntity && (m_GizmoMode != EGizmoMode::None) && (m_GizmoObjectId == selected_entity->m_Id))
                {
                    if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
                    {
                        const Vector2 world_mouse = scene_to_world(screen_to_scene(mouse));
                        const bool b_snap = prefs.SceneSnapEnabled;

                        if ((m_GizmoMode == EGizmoMode::Move) || (m_GizmoMode == EGizmoMode::AxisX) ||
                            (m_GizmoMode == EGizmoMode::AxisY))
                        {
                            Vector2 next = m_GizmoStartPosition;
                            if (m_GizmoMode == EGizmoMode::Move)
                            {
                                next = { m_GizmoStartPosition.x + (world_mouse.x - m_GizmoStartWorldMouse.x),
                                    m_GizmoStartPosition.y + (world_mouse.y - m_GizmoStartWorldMouse.y) };
                            }
                            else if (m_GizmoMode == EGizmoMode::AxisX)
                            {
                                next.x = m_GizmoStartPosition.x + (world_mouse.x - m_GizmoStartWorldMouse.x);
                            }
                            else
                            {
                                next.y = m_GizmoStartPosition.y + (world_mouse.y - m_GizmoStartWorldMouse.y);
                            }

                            if (b_snap)
                            {
                                next = GizmoMath::SnapVector2(next, prefs.SceneSnapStep);
                            }
                            if (m_GizmoMode == EGizmoMode::AxisX)
                            {
                                next.y = m_GizmoStartPosition.y;
                            }
                            else if (m_GizmoMode == EGizmoMode::AxisY)
                            {
                                next.x = m_GizmoStartPosition.x;
                            }

                            const Vector2 delta{ next.x - m_GizmoStartPosition.x, next.y - m_GizmoStartPosition.y };
                            for (const FDragStart& start : m_GizmoStarts)
                            {
                                GameEditor::FEditorEntityRef* entity = find_entity(start.m_EntityId);
                                if ((entity != nullptr) && (entity->m_Position != nullptr))
                                {
                                    *entity->m_Position = { start.m_Position.x + delta.x,
                                        start.m_Position.y + delta.y };
                                }
                            }
                            b_gizmo_consumed = true;
                        }
                        else if (m_GizmoMode == EGizmoMode::Rotate)
                        {
                            const ImVec2 center_screen = box.m_Center;
                            const float current_angle =
                                std::atan2(mouse.y - center_screen.y, mouse.x - center_screen.x) * RAD2DEG;
                            float delta_degrees = GizmoMath::WrapDegrees(current_angle - m_GizmoStartAngle);
                            if (b_snap)
                            {
                                const float snapped = GizmoMath::SnapAngleDegrees(
                                    m_GizmoStartRotation + delta_degrees, prefs.SceneAngleSnapDegrees);
                                delta_degrees = GizmoMath::WrapDegrees(snapped - m_GizmoStartRotation);
                            }

                            const Vector2 pivot = m_GizmoStartCenter;
                            for (const FDragStart& start : m_GizmoStarts)
                            {
                                GameEditor::FEditorEntityRef* entity = find_entity(start.m_EntityId);
                                if ((entity == nullptr) || (entity->m_Position == nullptr))
                                {
                                    continue;
                                }

                                const Vector2 size = start.m_Size;
                                const Vector2 rect_min{ start.m_Position.x + entity->m_Origin.x,
                                    start.m_Position.y + entity->m_Origin.y };
                                const Vector2 old_center{ rect_min.x + (size.x * 0.5f), rect_min.y + (size.y * 0.5f) };
                                Vector2 new_center = old_center;
                                if (m_bGizmoGroupDrag)
                                {
                                    const Vector2 offset{ old_center.x - pivot.x, old_center.y - pivot.y };
                                    const Vector2 rotated = RotatePoint(offset, delta_degrees);
                                    new_center = { pivot.x + rotated.x, pivot.y + rotated.y };
                                }

                                const float new_rotation = GizmoMath::WrapDegrees(start.m_Rotation + delta_degrees);
                                if (entity->m_Rotation != nullptr)
                                {
                                    *entity->m_Rotation = new_rotation;
                                }
                                *entity->m_Position = { new_center.x - (size.x * 0.5f) - entity->m_Origin.x,
                                    new_center.y - (size.y * 0.5f) - entity->m_Origin.y };
                            }
                            b_gizmo_consumed = true;
                        }
                        else if ((m_GizmoMode == EGizmoMode::Scale) || (m_GizmoMode == EGizmoMode::ScaleX) ||
                            (m_GizmoMode == EGizmoMode::ScaleY))
                        {
                            Vector2 local_handle{ 0.0f, 0.0f };
                            const bool b_uniform = (m_GizmoMode == EGizmoMode::Scale);
                            if (b_uniform)
                            {
                                switch (m_GizmoHandle)
                                {
                                    case 0:
                                        local_handle = { -1.0f, -1.0f };
                                        break;
                                    case 1:
                                        local_handle = { 1.0f, -1.0f };
                                        break;
                                    case 2:
                                        local_handle = { 1.0f, 1.0f };
                                        break;
                                    case 3:
                                        local_handle = { -1.0f, 1.0f };
                                        break;
                                    default:
                                        break;
                                }
                            }
                            else
                            {
                                switch (m_GizmoHandle)
                                {
                                    case 0:
                                        local_handle = { 0.0f, -1.0f };
                                        break;
                                    case 1:
                                        local_handle = { 1.0f, 0.0f };
                                        break;
                                    case 2:
                                        local_handle = { 0.0f, 1.0f };
                                        break;
                                    case 3:
                                        local_handle = { -1.0f, 0.0f };
                                        break;
                                    default:
                                        break;
                                }
                            }

                            const Vector2 rect_min{ m_GizmoStartPosition.x + selected_entity->m_Origin.x,
                                m_GizmoStartPosition.y + selected_entity->m_Origin.y };
                            const Vector2 start_center{ rect_min.x + (m_GizmoStartSize.x * 0.5f),
                                rect_min.y + (m_GizmoStartSize.y * 0.5f) };
                            const GizmoMath::FBox2D start_box{ start_center, m_GizmoStartSize, m_GizmoStartRotation };
                            const Vector2 drag_point =
                                b_snap ? GizmoMath::SnapVector2(world_mouse, prefs.SceneSnapStep) : world_mouse;
                            const GizmoMath::FBox2D scaled =
                                GizmoMath::ScaleBox2D(start_box, local_handle, drag_point, b_uniform, 0.5f);

                            float factor = 1.0f;
                            Vector2 new_size = m_GizmoStartSize;
                            if (b_uniform)
                            {
                                factor = (m_GizmoStartSize.x > 0.0001f) ? (scaled.m_Size.x / m_GizmoStartSize.x) : 1.0f;
                                if (b_snap)
                                {
                                    factor = GizmoMath::SnapValue(factor, prefs.SceneScaleSnapStep);
                                }
                                factor = std::clamp(factor, 0.01f, 100.0f);
                            }
                            else
                            {
                                if (local_handle.x != 0.0f)
                                {
                                    new_size.x = scaled.m_Size.x;
                                    if (b_snap)
                                    {
                                        new_size.x = GizmoMath::SnapValue(new_size.x, prefs.SceneSnapStep);
                                    }
                                }
                                if (local_handle.y != 0.0f)
                                {
                                    new_size.y = scaled.m_Size.y;
                                    if (b_snap)
                                    {
                                        new_size.y = GizmoMath::SnapValue(new_size.y, prefs.SceneSnapStep);
                                    }
                                }
                                new_size.x = std::max(new_size.x, 0.5f);
                                new_size.y = std::max(new_size.y, 0.5f);
                            }

                            if (b_uniform && m_bGizmoGroupDrag)
                            {
                                const Vector2 pivot = m_GizmoStartCenter;
                                for (const FDragStart& start : m_GizmoStarts)
                                {
                                    GameEditor::FEditorEntityRef* entity = find_entity(start.m_EntityId);
                                    if ((entity == nullptr) || (entity->m_Position == nullptr) ||
                                        (entity->m_Size == nullptr))
                                    {
                                        continue;
                                    }

                                    const Vector2 old_min{ start.m_Position.x + entity->m_Origin.x,
                                        start.m_Position.y + entity->m_Origin.y };
                                    const Vector2 old_center{ old_min.x + (start.m_Size.x * 0.5f),
                                        old_min.y + (start.m_Size.y * 0.5f) };
                                    const Vector2 new_center{ pivot.x + ((old_center.x - pivot.x) * factor),
                                        pivot.y + ((old_center.y - pivot.y) * factor) };
                                    const Vector2 object_size{ start.m_Size.x * factor, start.m_Size.y * factor };
                                    *entity->m_Size = object_size;
                                    *entity->m_Position = { new_center.x - (object_size.x * 0.5f) - entity->m_Origin.x,
                                        new_center.y - (object_size.y * 0.5f) - entity->m_Origin.y };
                                    if (entity->m_Rotation != nullptr)
                                    {
                                        *entity->m_Rotation = start.m_Rotation;
                                    }
                                }
                            }
                            else
                            {
                                const Vector2 current_size{ b_uniform ? (m_GizmoStartSize.x * factor) : new_size.x,
                                    b_uniform ? (m_GizmoStartSize.y * factor) : new_size.y };
                                const Vector2 anchor{ start_box.m_Center.x -
                                        RotatePoint({ local_handle.x * m_GizmoStartSize.x * 0.5f,
                                                        local_handle.y * m_GizmoStartSize.y * 0.5f },
                                            m_GizmoStartRotation)
                                            .x,
                                    start_box.m_Center.y -
                                        RotatePoint({ local_handle.x * m_GizmoStartSize.x * 0.5f,
                                                        local_handle.y * m_GizmoStartSize.y * 0.5f },
                                            m_GizmoStartRotation)
                                            .y };
                                const Vector2 rotated_center_offset = RotatePoint(
                                    { local_handle.x * current_size.x * 0.5f, local_handle.y * current_size.y * 0.5f },
                                    m_GizmoStartRotation);
                                const Vector2 new_center{ anchor.x + rotated_center_offset.x,
                                    anchor.y + rotated_center_offset.y };

                                if (selected_entity->m_Size != nullptr)
                                {
                                    *selected_entity->m_Size = current_size;
                                }
                                *selected_entity->m_Position = {
                                    new_center.x - (current_size.x * 0.5f) - selected_entity->m_Origin.x,
                                    new_center.y - (current_size.y * 0.5f) - selected_entity->m_Origin.y,
                                };
                                if (selected_entity->m_Rotation != nullptr)
                                {
                                    *selected_entity->m_Rotation = m_GizmoStartRotation;
                                }
                            }
                            b_gizmo_consumed = true;
                        }
                    }
                    else
                    {
                        std::vector<SceneCommands::FEntityTransformEntry> entries;
                        for (const FDragStart& start : m_GizmoStarts)
                        {
                            GameEditor::FEditorEntityRef* entity = find_entity(start.m_EntityId);
                            if ((entity == nullptr) || (entity->m_Position == nullptr))
                            {
                                continue;
                            }

                            const bool b_position_changed = start.m_Position.x != entity->m_Position->x ||
                                start.m_Position.y != entity->m_Position->y;
                            const bool b_size_changed = (entity->m_Size != nullptr) &&
                                (start.m_Size.x != entity->m_Size->x || start.m_Size.y != entity->m_Size->y);
                            const bool b_rotation_changed =
                                (entity->m_Rotation != nullptr) && (start.m_Rotation != *entity->m_Rotation);
                            if (!b_position_changed && !b_size_changed && !b_rotation_changed)
                            {
                                continue;
                            }

                            SceneCommands::FEntityTransformEntry entry;
                            entry.m_Position = entity->m_Position;
                            entry.m_Size = entity->m_Size;
                            entry.m_Rotation = entity->m_Rotation;
                            entry.m_Before.m_Position = start.m_Position;
                            entry.m_Before.m_Size = start.m_Size;
                            entry.m_Before.m_Rotation = start.m_Rotation;
                            entry.m_After = SceneCommands::ReadTransform(entry);
                            entries.push_back(entry);
                        }
                        if (!entries.empty())
                        {
                            const char* command_name = (m_GizmoMode == EGizmoMode::Rotate)
                                ? "Rotate Entities"
                                : (((m_GizmoMode == EGizmoMode::Scale) || (m_GizmoMode == EGizmoMode::ScaleX) ||
                                       (m_GizmoMode == EGizmoMode::ScaleY))
                                          ? "Scale Entities"
                                          : "Move Entities");
                            editor->GetCommandStack().Record(std::make_unique<SceneCommands::EntityTransformCommand>(
                                std::move(entries), command_name));
                        }
                        m_GizmoStarts.clear();
                        m_GizmoHandle = -1;
                        m_GizmoMode = EGizmoMode::None;
                        m_bGizmoEntity = false;
                    }
                }

                const ImU32 active_color = IM_COL32(255, 210, 80, 240);
                const ImU32 axis_x_color = IM_COL32(235, 90, 90, 220);
                const ImU32 axis_y_color = IM_COL32(100, 210, 130, 220);
                const ImU32 handle_fill = IM_COL32(245, 245, 245, 235);
                const ImU32 handle_edge = IM_COL32(20, 20, 20, 220);
                ImDrawList* draw_list = ImGui::GetWindowDrawList();

                if (box.m_bValid && (tool == ETransformTool::Move))
                {
                    draw_list->AddLine(
                        center, axis_x_end, (m_GizmoMode == EGizmoMode::AxisX) ? active_color : axis_x_color, 2.0f);
                    draw_list->AddTriangleFilled(axis_x_end, ImVec2(axis_x_end.x - 9.0f, axis_x_end.y - 5.0f),
                        ImVec2(axis_x_end.x - 9.0f, axis_x_end.y + 5.0f),
                        (m_GizmoMode == EGizmoMode::AxisX) ? active_color : axis_x_color);
                    draw_list->AddLine(
                        center, axis_y_end, (m_GizmoMode == EGizmoMode::AxisY) ? active_color : axis_y_color, 2.0f);
                    draw_list->AddTriangleFilled(axis_y_end, ImVec2(axis_y_end.x - 5.0f, axis_y_end.y + 9.0f),
                        ImVec2(axis_y_end.x + 5.0f, axis_y_end.y + 9.0f),
                        (m_GizmoMode == EGizmoMode::AxisY) ? active_color : axis_y_color);
                    draw_list->AddRectFilled(ImVec2(center.x - 4.0f, center.y - 4.0f),
                        ImVec2(center.x + 4.0f, center.y + 4.0f), handle_fill);
                    draw_list->AddRect(ImVec2(center.x - 4.0f, center.y - 4.0f),
                        ImVec2(center.x + 4.0f, center.y + 4.0f), handle_edge);
                }
                else if (box.m_bValid && (tool == ETransformTool::Rotate))
                {
                    const ImU32 ring_color = !b_has_rotation
                        ? IM_COL32(160, 160, 160, 150)
                        : ((m_GizmoMode == EGizmoMode::Rotate) ? active_color : IM_COL32(255, 210, 80, 200));
                    draw_list->AddCircle(center, box.m_RotateRadius, ring_color, 64, 2.0f);
                    draw_list->AddCircleFilled(
                        box.m_RotateHandle, 6.0f, b_has_rotation ? handle_fill : IM_COL32(180, 180, 180, 200));
                    draw_list->AddCircle(box.m_RotateHandle, 6.0f, ring_color, 24, 1.5f);
                }
                else if (box.m_bValid && (tool == ETransformTool::Scale) && b_has_size)
                {
                    for (int index = 0; index < 4; ++index)
                    {
                        const ImVec2 corner = box.m_Corners[index];
                        const ImU32 color =
                            (m_GizmoMode == EGizmoMode::Scale && m_GizmoHandle == index) ? active_color : handle_fill;
                        draw_list->AddRectFilled(
                            ImVec2(corner.x - 4.0f, corner.y - 4.0f), ImVec2(corner.x + 4.0f, corner.y + 4.0f), color);
                        draw_list->AddRect(ImVec2(corner.x - 4.0f, corner.y - 4.0f),
                            ImVec2(corner.x + 4.0f, corner.y + 4.0f), handle_edge);
                    }
                    for (int index = 0; index < 4; ++index)
                    {
                        const ImVec2 edge = box.m_Edges[index];
                        const bool b_active = ((m_GizmoMode == EGizmoMode::ScaleX) && (index == 1 || index == 3) &&
                                                  m_GizmoHandle == index) ||
                            ((m_GizmoMode == EGizmoMode::ScaleY) && (index == 0 || index == 2) &&
                                m_GizmoHandle == index);
                        draw_list->AddRectFilled(ImVec2(edge.x - 3.0f, edge.y - 3.0f),
                            ImVec2(edge.x + 3.0f, edge.y + 3.0f), b_active ? active_color : handle_fill);
                        draw_list->AddRect(
                            ImVec2(edge.x - 3.0f, edge.y - 3.0f), ImVec2(edge.x + 3.0f, edge.y + 3.0f), handle_edge);
                    }
                }
            }
        }

        if (!editor->b_IsPlaying && editor->b_ActiveMapUses3DView())
        {
            const GameEditor::FEditorEntityRef* selected_entity = editor->GetSelectedEditorEntity();
            if ((selected_entity != nullptr) && (selected_entity->m_Position3D != nullptr))
            {
                if ((m_GizmoMode != EGizmoMode::None) && (!m_bGizmo3D || (m_GizmoObjectId != selected_entity->m_Id)))
                {
                    m_GizmoMode = EGizmoMode::None;
                    m_GizmoHandle = -1;
                }

                const Camera3D camera = editor->GetActiveViewCamera3D();
                const float scene_width = static_cast<float>(editor->m_SceneSettings.m_SceneWidth);
                const float scene_height = static_cast<float>(editor->m_SceneSettings.m_SceneHeight);
                const auto scene_pixel_to_screen = [image_min, scene_scale](ImVec2 point) -> ImVec2
                { return { image_min.x + (point.x * scene_scale), image_min.y + (point.y * scene_scale) }; };
                const auto project_world = [&](Vector3 world, ImVec2& out_screen) -> bool
                {
                    ImVec2 scene_pixel{};
                    if (!ProjectWorldToScene(world, camera, scene_width, scene_height, scene_pixel))
                    {
                        return false;
                    }
                    out_screen = scene_pixel_to_screen(scene_pixel);
                    return true;
                };

                const auto find_entity = [&](uint64_t id) -> GameEditor::FEditorEntityRef*
                {
                    for (GameEditor::FEditorEntityRef& entity : editor->GetEditorEntities())
                    {
                        if (entity.m_Id == id)
                        {
                            return &entity;
                        }
                    }
                    return nullptr;
                };

                const ETransformTool tool = static_cast<ETransformTool>(std::clamp(prefs.SceneTransformTool, 0, 2));
                const bool b_has_rotation3d = (selected_entity->m_Rotation3D != nullptr);
                const bool b_has_size3d = (selected_entity->m_Size3D != nullptr);
                const Vector3 primary_rotation = (selected_entity->m_Rotation3D != nullptr)
                    ? *selected_entity->m_Rotation3D
                    : Vector3{ 0.0f, 0.0f, 0.0f };
                const Vector3 primary_size =
                    (selected_entity->m_Size3D != nullptr) ? *selected_entity->m_Size3D : Vector3{ 1.0f, 1.0f, 1.0f };
                const Vector3 primary_pos = *selected_entity->m_Position3D;
                const Vector3 primary_center = Vector3Add(primary_pos,
                    GizmoMath::RotateEuler(
                        Vector3Add(selected_entity->m_Origin3D, Vector3Scale(primary_size, 0.5f)), primary_rotation));
                const float max_size = std::max({ primary_size.x, primary_size.y, primary_size.z });
                const float axis_length = std::max(1.25f, max_size * 0.75f);

                Vector3 group_center = primary_center;
                int selected_count = 0;
                Vector3 center_sum{};
                for (const uint64_t id : editor->GetSelectedEditorEntityIds())
                {
                    const GameEditor::FEditorEntityRef* entity = find_entity(id);
                    if ((entity == nullptr) || (entity->m_Position3D == nullptr))
                    {
                        continue;
                    }
                    const Vector3 rotation =
                        (entity->m_Rotation3D != nullptr) ? *entity->m_Rotation3D : Vector3{ 0.0f, 0.0f, 0.0f };
                    const Vector3 size =
                        (entity->m_Size3D != nullptr) ? *entity->m_Size3D : Vector3{ 1.0f, 1.0f, 1.0f };
                    const Vector3 center = Vector3Add(*entity->m_Position3D,
                        GizmoMath::RotateEuler(Vector3Add(entity->m_Origin3D, Vector3Scale(size, 0.5f)), rotation));
                    center_sum = Vector3Add(center_sum, center);
                    ++selected_count;
                }
                if (selected_count > 0)
                {
                    group_center = Vector3Scale(center_sum, 1.0f / static_cast<float>(selected_count));
                }

                ImVec2 center_screen{};
                if (!project_world(primary_center, center_screen))
                {
                    m_GizmoMode = EGizmoMode::None;
                }
                else
                {
                    ImVec2 x_end{};
                    ImVec2 y_end{};
                    ImVec2 z_end{};
                    const bool b_x =
                        project_world(Vector3Add(primary_center, Vector3{ axis_length, 0.0f, 0.0f }), x_end);
                    const bool b_y =
                        project_world(Vector3Add(primary_center, Vector3{ 0.0f, axis_length, 0.0f }), y_end);
                    const bool b_z =
                        project_world(Vector3Add(primary_center, Vector3{ 0.0f, 0.0f, axis_length }), z_end);

                    // Keep the rotation rings at a readable screen size instead
                    // of scaling their world radius with the object.
                    float pixels_per_world = 0.0f;
                    ImVec2 unit_screen{};
                    if (project_world(Vector3Add(primary_center, Vector3{ 1.0f, 0.0f, 0.0f }), unit_screen))
                    {
                        pixels_per_world = std::max(pixels_per_world,
                            std::sqrt(((unit_screen.x - center_screen.x) * (unit_screen.x - center_screen.x)) +
                                ((unit_screen.y - center_screen.y) * (unit_screen.y - center_screen.y))));
                    }
                    if (project_world(Vector3Add(primary_center, Vector3{ 0.0f, 1.0f, 0.0f }), unit_screen))
                    {
                        pixels_per_world = std::max(pixels_per_world,
                            std::sqrt(((unit_screen.x - center_screen.x) * (unit_screen.x - center_screen.x)) +
                                ((unit_screen.y - center_screen.y) * (unit_screen.y - center_screen.y))));
                    }
                    if (project_world(Vector3Add(primary_center, Vector3{ 0.0f, 0.0f, 1.0f }), unit_screen))
                    {
                        pixels_per_world = std::max(pixels_per_world,
                            std::sqrt(((unit_screen.x - center_screen.x) * (unit_screen.x - center_screen.x)) +
                                ((unit_screen.y - center_screen.y) * (unit_screen.y - center_screen.y))));
                    }
                    const float ring_radius = (pixels_per_world > 0.0001f)
                        ? std::clamp(72.0f / pixels_per_world, 0.05f, 1000.0f)
                        : std::max(1.25f, max_size * 0.75f);

                    constexpr int c_RING_SEGMENTS = 48;
                    ImVec2 ring_x[c_RING_SEGMENTS]{};
                    ImVec2 ring_y[c_RING_SEGMENTS]{};
                    ImVec2 ring_z[c_RING_SEGMENTS]{};
                    bool ring_x_valid[c_RING_SEGMENTS]{};
                    bool ring_y_valid[c_RING_SEGMENTS]{};
                    bool ring_z_valid[c_RING_SEGMENTS]{};

                    const auto build_ring = [&](Vector3 axis_a, Vector3 axis_b, ImVec2* points, bool* valid)
                    {
                        for (int index = 0; index < c_RING_SEGMENTS; ++index)
                        {
                            const float angle =
                                (static_cast<float>(index) / static_cast<float>(c_RING_SEGMENTS)) * 2.0f * PI;
                            const float cosine = std::cos(angle);
                            const float sine = std::sin(angle);
                            const Vector3 point = Vector3Add(primary_center,
                                Vector3Add(Vector3Scale(axis_a, cosine * ring_radius),
                                    Vector3Scale(axis_b, sine * ring_radius)));
                            valid[index] = project_world(point, points[index]);
                        }
                    };
                    build_ring({ 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, ring_x, ring_x_valid);
                    build_ring({ 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, ring_y, ring_y_valid);
                    build_ring({ 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, ring_z, ring_z_valid);

                    const ImVec2 mouse = ImGui::GetIO().MousePos;
                    const auto ring_distance = [&](const ImVec2* points, const bool* valid) -> float
                    {
                        float best = std::numeric_limits<float>::max();
                        for (int index = 0; index < c_RING_SEGMENTS; ++index)
                        {
                            const int next = (index + 1) % c_RING_SEGMENTS;
                            if (valid[index] && valid[next])
                            {
                                best = std::min(best, DistanceToSegment(mouse, points[index], points[next]));
                            }
                        }
                        return best;
                    };

                    constexpr float c_HANDLE_RADIUS = 8.0f;
                    const auto hover_point = [&](ImVec2 point) -> bool
                    {
                        return ((mouse.x - point.x) * (mouse.x - point.x)) +
                            ((mouse.y - point.y) * (mouse.y - point.y)) <=
                            (c_HANDLE_RADIUS * c_HANDLE_RADIUS);
                    };
                    const auto hover_segment = [&](bool b_valid, ImVec2 end) -> bool
                    { return b_valid && (DistanceToSegment(mouse, center_screen, end) <= c_HANDLE_RADIUS); };

                    bool b_hover_center = hover_point(center_screen);
                    const bool b_hover_x = hover_segment(b_x, x_end);
                    const bool b_hover_y = hover_segment(b_y, y_end);
                    const bool b_hover_z = hover_segment(b_z, z_end);
                    int hovered_ring = -1;
                    if (tool == ETransformTool::Rotate)
                    {
                        const float distance_x = ring_distance(ring_x, ring_x_valid);
                        const float distance_y = ring_distance(ring_y, ring_y_valid);
                        const float distance_z = ring_distance(ring_z, ring_z_valid);
                        if ((distance_x <= c_HANDLE_RADIUS) && (distance_x <= distance_y) && (distance_x <= distance_z))
                        {
                            hovered_ring = 0;
                        }
                        else if ((distance_y <= c_HANDLE_RADIUS) && (distance_y <= distance_z))
                        {
                            hovered_ring = 1;
                        }
                        else if (distance_z <= c_HANDLE_RADIUS)
                        {
                            hovered_ring = 2;
                        }
                    }

                    if ((tool == ETransformTool::Move) && (b_hover_center || b_hover_x || b_hover_y || b_hover_z))
                    {
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    }
                    else if ((tool == ETransformTool::Scale) && b_has_size3d &&
                        (b_hover_center || b_hover_x || b_hover_y || b_hover_z))
                    {
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    }
                    else if ((tool == ETransformTool::Rotate) && (hovered_ring >= 0))
                    {
                        if (b_has_rotation3d)
                        {
                            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
                        }
                        else
                        {
                            ImGui::SetMouseCursor(ImGuiMouseCursor_NotAllowed);
                            ImGui::SetTooltip(
                                "Rotation is not exposed for this entity. Pass .Rotation3D to AddEntity.");
                        }
                    }

                    if ((m_GizmoMode == EGizmoMode::None) && b_image_hovered &&
                        ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                    {
                        m_GizmoHandle = -1;
                        if (tool == ETransformTool::Move)
                        {
                            if (b_hover_center)
                            {
                                m_GizmoMode = EGizmoMode::Move;
                            }
                            else if (b_hover_x)
                            {
                                m_GizmoMode = EGizmoMode::AxisX;
                            }
                            else if (b_hover_y)
                            {
                                m_GizmoMode = EGizmoMode::AxisY;
                            }
                            else if (b_hover_z)
                            {
                                m_GizmoMode = EGizmoMode::AxisZ;
                            }
                        }
                        else if ((tool == ETransformTool::Rotate) && b_has_rotation3d)
                        {
                            if (hovered_ring == 0)
                            {
                                m_GizmoMode = EGizmoMode::RotateX;
                            }
                            else if (hovered_ring == 1)
                            {
                                m_GizmoMode = EGizmoMode::RotateY;
                            }
                            else if (hovered_ring == 2)
                            {
                                m_GizmoMode = EGizmoMode::RotateZ;
                            }
                        }
                        else if ((tool == ETransformTool::Scale) && b_has_size3d)
                        {
                            if (b_hover_center)
                            {
                                m_GizmoMode = EGizmoMode::Scale;
                            }
                            else if (b_hover_x)
                            {
                                m_GizmoMode = EGizmoMode::ScaleX;
                            }
                            else if (b_hover_y)
                            {
                                m_GizmoMode = EGizmoMode::ScaleY;
                            }
                            else if (b_hover_z)
                            {
                                m_GizmoMode = EGizmoMode::ScaleZ;
                            }
                        }

                        if (m_GizmoMode != EGizmoMode::None)
                        {
                            m_bGizmo3D = true;
                            m_bGizmoEntity = false;
                            m_GizmoObjectId = selected_entity->m_Id;
                            m_GizmoStartPosition3D = primary_pos;
                            m_GizmoStartSize3D = primary_size;
                            m_GizmoStartRotation3D = primary_rotation;
                            m_GizmoStartCenter3D = (tool == ETransformTool::Rotate || m_GizmoMode == EGizmoMode::Scale)
                                ? group_center
                                : primary_center;
                            m_GizmoStartScreenMouse3D = { mouse.x, mouse.y };
                            m_GizmoStartAngle =
                                std::atan2(mouse.y - center_screen.y, mouse.x - center_screen.x) * RAD2DEG;

                            m_GizmoStarts.clear();
                            const bool b_group_mode = (tool == ETransformTool::Move) ||
                                (tool == ETransformTool::Rotate) || (m_GizmoMode == EGizmoMode::Scale);
                            m_bGizmoGroupDrag = b_group_mode && (selected_count > 1);

                            const auto push_start = [&](const GameEditor::FEditorEntityRef& entity)
                            {
                                FDragStart start;
                                start.m_EntityId = entity.m_Id;
                                start.m_Position3D = *entity.m_Position3D;
                                start.m_Size3D =
                                    (entity.m_Size3D != nullptr) ? *entity.m_Size3D : Vector3{ 1.0f, 1.0f, 1.0f };
                                start.m_Rotation3D = (entity.m_Rotation3D != nullptr) ? *entity.m_Rotation3D
                                                                                      : Vector3{ 0.0f, 0.0f, 0.0f };
                                m_GizmoStarts.push_back(start);
                            };

                            if (m_bGizmoGroupDrag)
                            {
                                for (const uint64_t id : editor->GetSelectedEditorEntityIds())
                                {
                                    const GameEditor::FEditorEntityRef* entity = find_entity(id);
                                    if ((entity != nullptr) && (entity->m_Position3D != nullptr))
                                    {
                                        push_start(*entity);
                                    }
                                }
                            }
                            if (m_GizmoStarts.empty())
                            {
                                push_start(*selected_entity);
                            }

                            if ((m_GizmoMode == EGizmoMode::AxisY) || (m_GizmoMode == EGizmoMode::ScaleY))
                            {
                                ImVec2 up_screen{};
                                if (project_world(
                                        Vector3{ primary_center.x, primary_center.y + 1.0f, primary_center.z },
                                        up_screen))
                                {
                                    const float pixels =
                                        std::sqrt(((up_screen.x - center_screen.x) * (up_screen.x - center_screen.x)) +
                                            ((up_screen.y - center_screen.y) * (up_screen.y - center_screen.y)));
                                    m_GizmoWorldPerPixel3D = 1.0f / std::max(pixels, 1.0f);
                                }
                            }
                            if ((m_GizmoMode == EGizmoMode::Move) || (m_GizmoMode == EGizmoMode::AxisX) ||
                                (m_GizmoMode == EGizmoMode::AxisZ))
                            {
                                ImVec2 scene_mouse{ (mouse.x - image_min.x) / std::max(scene_scale, 0.0001f),
                                    (mouse.y - image_min.y) / std::max(scene_scale, 0.0001f) };
                                if (!UnprojectSceneToPlane(scene_mouse, camera, scene_width, scene_height,
                                        primary_center.y, m_GizmoStartWorldMouse3D))
                                {
                                    m_GizmoMode = EGizmoMode::None;
                                    m_bGizmo3D = false;
                                }
                            }
                            b_gizmo_consumed = true;
                        }
                    }

                    if ((m_GizmoMode != EGizmoMode::None) && m_bGizmo3D && (m_GizmoObjectId == selected_entity->m_Id))
                    {
                        if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
                        {
                            const bool b_snap = prefs.SceneSnapEnabled;
                            if ((m_GizmoMode == EGizmoMode::Move) || (m_GizmoMode == EGizmoMode::AxisX) ||
                                (m_GizmoMode == EGizmoMode::AxisY) || (m_GizmoMode == EGizmoMode::AxisZ))
                            {
                                Vector3 next = m_GizmoStartPosition3D;
                                if (m_GizmoMode == EGizmoMode::AxisY)
                                {
                                    next.y = m_GizmoStartPosition3D.y +
                                        ((m_GizmoStartScreenMouse3D.y - mouse.y) * m_GizmoWorldPerPixel3D);
                                }
                                else
                                {
                                    ImVec2 scene_mouse{ (mouse.x - image_min.x) / std::max(scene_scale, 0.0001f),
                                        (mouse.y - image_min.y) / std::max(scene_scale, 0.0001f) };
                                    Vector3 ground{};
                                    if (UnprojectSceneToPlane(scene_mouse, camera, scene_width, scene_height,
                                            m_GizmoStartCenter3D.y, ground))
                                    {
                                        const Vector3 delta = Vector3Subtract(ground, m_GizmoStartWorldMouse3D);
                                        if (m_GizmoMode == EGizmoMode::Move)
                                        {
                                            next.x += delta.x;
                                            next.z += delta.z;
                                        }
                                        else if (m_GizmoMode == EGizmoMode::AxisX)
                                        {
                                            next.x += delta.x;
                                        }
                                        else if (m_GizmoMode == EGizmoMode::AxisZ)
                                        {
                                            next.z += delta.z;
                                        }
                                    }
                                }

                                if (b_snap)
                                {
                                    next = GizmoMath::SnapVector3(next, prefs.SceneSnap3DStep);
                                }
                                if (m_GizmoMode == EGizmoMode::AxisX)
                                {
                                    next.y = m_GizmoStartPosition3D.y;
                                    next.z = m_GizmoStartPosition3D.z;
                                }
                                else if (m_GizmoMode == EGizmoMode::AxisY)
                                {
                                    next.x = m_GizmoStartPosition3D.x;
                                    next.z = m_GizmoStartPosition3D.z;
                                }
                                else if (m_GizmoMode == EGizmoMode::AxisZ)
                                {
                                    next.x = m_GizmoStartPosition3D.x;
                                    next.y = m_GizmoStartPosition3D.y;
                                }

                                const Vector3 total_delta = Vector3Subtract(next, m_GizmoStartPosition3D);
                                for (const FDragStart& start : m_GizmoStarts)
                                {
                                    GameEditor::FEditorEntityRef* entity = find_entity(start.m_EntityId);
                                    if ((entity != nullptr) && (entity->m_Position3D != nullptr))
                                    {
                                        *entity->m_Position3D = Vector3Add(start.m_Position3D, total_delta);
                                    }
                                }
                                b_gizmo_consumed = true;
                            }
                            else if ((m_GizmoMode == EGizmoMode::RotateX) || (m_GizmoMode == EGizmoMode::RotateY) ||
                                (m_GizmoMode == EGizmoMode::RotateZ))
                            {
                                const ImVec2 pivot_screen = [&]()
                                {
                                    ImVec2 screen{};
                                    project_world(primary_center, screen);
                                    return screen;
                                }();
                                const float current_angle =
                                    std::atan2(mouse.y - pivot_screen.y, mouse.x - pivot_screen.x) * RAD2DEG;
                                float delta_degrees = GizmoMath::WrapDegrees(current_angle - m_GizmoStartAngle);
                                const int axis_index = (m_GizmoMode == EGizmoMode::RotateX)
                                    ? 0
                                    : ((m_GizmoMode == EGizmoMode::RotateY) ? 1 : 2);
                                float* start_component = nullptr;
                                if (axis_index == 0)
                                {
                                    start_component = &m_GizmoStartRotation3D.x;
                                }
                                else if (axis_index == 1)
                                {
                                    start_component = &m_GizmoStartRotation3D.y;
                                }
                                else
                                {
                                    start_component = &m_GizmoStartRotation3D.z;
                                }
                                if (b_snap)
                                {
                                    const float snapped = GizmoMath::SnapAngleDegrees(
                                        *start_component + delta_degrees, prefs.SceneAngleSnapDegrees);
                                    delta_degrees = GizmoMath::WrapDegrees(snapped - *start_component);
                                }

                                const Vector3 axis = (axis_index == 0)
                                    ? Vector3{ 1.0f, 0.0f, 0.0f }
                                    : ((axis_index == 1) ? Vector3{ 0.0f, 1.0f, 0.0f } : Vector3{ 0.0f, 0.0f, 1.0f });
                                for (const FDragStart& start : m_GizmoStarts)
                                {
                                    GameEditor::FEditorEntityRef* entity = find_entity(start.m_EntityId);
                                    if ((entity == nullptr) || (entity->m_Position3D == nullptr))
                                    {
                                        continue;
                                    }

                                    const Vector3 size = start.m_Size3D;
                                    const Vector3 old_center = Vector3Add(start.m_Position3D,
                                        GizmoMath::RotateEuler(Vector3Add(entity->m_Origin3D, Vector3Scale(size, 0.5f)),
                                            start.m_Rotation3D));
                                    const Vector3 new_center = m_bGizmoGroupDrag
                                        ? GizmoMath::RotateAroundAxis(
                                              old_center, m_GizmoStartCenter3D, axis, delta_degrees)
                                        : old_center;
                                    Vector3 new_rotation = start.m_Rotation3D;
                                    if (axis_index == 0)
                                    {
                                        new_rotation.x = GizmoMath::WrapDegrees(new_rotation.x + delta_degrees);
                                    }
                                    else if (axis_index == 1)
                                    {
                                        new_rotation.y = GizmoMath::WrapDegrees(new_rotation.y + delta_degrees);
                                    }
                                    else
                                    {
                                        new_rotation.z = GizmoMath::WrapDegrees(new_rotation.z + delta_degrees);
                                    }

                                    if (entity->m_Rotation3D != nullptr)
                                    {
                                        *entity->m_Rotation3D = new_rotation;
                                    }
                                    const Vector3 local_center =
                                        Vector3Add(entity->m_Origin3D, Vector3Scale(size, 0.5f));
                                    *entity->m_Position3D =
                                        Vector3Subtract(new_center, GizmoMath::RotateEuler(local_center, new_rotation));
                                }
                                b_gizmo_consumed = true;
                            }
                            else if ((m_GizmoMode == EGizmoMode::Scale) || (m_GizmoMode == EGizmoMode::ScaleX) ||
                                (m_GizmoMode == EGizmoMode::ScaleY) || (m_GizmoMode == EGizmoMode::ScaleZ))
                            {
                                if (m_GizmoMode == EGizmoMode::Scale)
                                {
                                    ImVec2 pivot_screen{};
                                    project_world(m_GizmoStartCenter3D, pivot_screen);
                                    const float start_dx = m_GizmoStartScreenMouse3D.x - pivot_screen.x;
                                    const float start_dy = m_GizmoStartScreenMouse3D.y - pivot_screen.y;
                                    const float start_distance =
                                        std::max(std::sqrt((start_dx * start_dx) + (start_dy * start_dy)), 1.0f);
                                    const float current_dx = ImGui::GetIO().MousePos.x - pivot_screen.x;
                                    const float current_dy = ImGui::GetIO().MousePos.y - pivot_screen.y;
                                    const float current_distance = std::max(
                                        std::sqrt((current_dx * current_dx) + (current_dy * current_dy)), 1.0f);
                                    float factor = current_distance / start_distance;
                                    if (b_snap)
                                    {
                                        factor = GizmoMath::SnapValue(factor, prefs.SceneScaleSnapStep);
                                    }
                                    factor = std::clamp(factor, 0.01f, 100.0f);

                                    for (const FDragStart& start : m_GizmoStarts)
                                    {
                                        GameEditor::FEditorEntityRef* entity = find_entity(start.m_EntityId);
                                        if ((entity == nullptr) || (entity->m_Position3D == nullptr))
                                        {
                                            continue;
                                        }
                                        const Vector3 object_size =
                                            (entity->m_Size3D != nullptr) ? *entity->m_Size3D : start.m_Size3D;
                                        const Vector3 old_center = Vector3Add(start.m_Position3D,
                                            GizmoMath::RotateEuler(
                                                Vector3Add(entity->m_Origin3D, Vector3Scale(object_size, 0.5f)),
                                                start.m_Rotation3D));
                                        const Vector3 new_center = Vector3Add(m_GizmoStartCenter3D,
                                            Vector3Scale(Vector3Subtract(old_center, m_GizmoStartCenter3D), factor));
                                        const Vector3 new_size = Vector3Scale(object_size, factor);
                                        if (entity->m_Size3D != nullptr)
                                        {
                                            *entity->m_Size3D = new_size;
                                        }
                                        *entity->m_Position3D = Vector3Subtract(new_center,
                                            GizmoMath::RotateEuler(
                                                Vector3Add(entity->m_Origin3D, Vector3Scale(new_size, 0.5f)),
                                                start.m_Rotation3D));
                                    }
                                }
                                else
                                {
                                    const int axis_index = (m_GizmoMode == EGizmoMode::ScaleX)
                                        ? 0
                                        : ((m_GizmoMode == EGizmoMode::ScaleY) ? 1 : 2);
                                    const Vector3 axis = (axis_index == 0)
                                        ? Vector3{ 1.0f, 0.0f, 0.0f }
                                        : ((axis_index == 1) ? Vector3{ 0.0f, 1.0f, 0.0f }
                                                             : Vector3{ 0.0f, 0.0f, 1.0f });
                                    ImVec2 pivot_screen{};
                                    ImVec2 axis_screen{};
                                    project_world(m_GizmoStartCenter3D, pivot_screen);
                                    project_world(Vector3Add(m_GizmoStartCenter3D, axis), axis_screen);
                                    const float axis_dx = axis_screen.x - pivot_screen.x;
                                    const float axis_dy = axis_screen.y - pivot_screen.y;
                                    const float axis_length_px = std::sqrt((axis_dx * axis_dx) + (axis_dy * axis_dy));
                                    if (axis_length_px > 1.0f)
                                    {
                                        const float inv_length = 1.0f / axis_length_px;
                                        const float mouse_dx = mouse.x - m_GizmoStartScreenMouse3D.x;
                                        const float mouse_dy = mouse.y - m_GizmoStartScreenMouse3D.y;
                                        const float pixels = (mouse_dx * axis_dx + mouse_dy * axis_dy) * inv_length;
                                        const float delta_world = pixels / axis_length_px;
                                        float new_component = 0.0f;
                                        if (axis_index == 0)
                                        {
                                            new_component = m_GizmoStartSize3D.x + delta_world;
                                        }
                                        else if (axis_index == 1)
                                        {
                                            new_component = m_GizmoStartSize3D.y + delta_world;
                                        }
                                        else
                                        {
                                            new_component = m_GizmoStartSize3D.z + delta_world;
                                        }
                                        if (b_snap)
                                        {
                                            new_component = GizmoMath::SnapValue(new_component, prefs.SceneSnap3DStep);
                                        }
                                        new_component = std::max(new_component, 0.01f);

                                        float delta_size = 0.0f;
                                        Vector3 new_size = m_GizmoStartSize3D;
                                        if (axis_index == 0)
                                        {
                                            delta_size = new_component - m_GizmoStartSize3D.x;
                                            new_size.x = new_component;
                                        }
                                        else if (axis_index == 1)
                                        {
                                            delta_size = new_component - m_GizmoStartSize3D.y;
                                            new_size.y = new_component;
                                        }
                                        else
                                        {
                                            delta_size = new_component - m_GizmoStartSize3D.z;
                                            new_size.z = new_component;
                                        }

                                        const Vector3 new_center =
                                            Vector3Add(m_GizmoStartCenter3D, Vector3Scale(axis, delta_size * 0.5f));
                                        if (selected_entity->m_Size3D != nullptr)
                                        {
                                            *selected_entity->m_Size3D = new_size;
                                        }
                                        const Vector3 local_center =
                                            Vector3Add(selected_entity->m_Origin3D, Vector3Scale(new_size, 0.5f));
                                        *selected_entity->m_Position3D = Vector3Subtract(
                                            new_center, GizmoMath::RotateEuler(local_center, m_GizmoStartRotation3D));
                                    }
                                }
                                b_gizmo_consumed = true;
                            }
                        }
                        else
                        {
                            std::vector<SceneCommands::FEntityTransformEntry> entries;
                            for (const FDragStart& start : m_GizmoStarts)
                            {
                                GameEditor::FEditorEntityRef* entity = find_entity(start.m_EntityId);
                                if ((entity == nullptr) || (entity->m_Position3D == nullptr))
                                {
                                    continue;
                                }

                                const bool b_position_changed = start.m_Position3D.x != entity->m_Position3D->x ||
                                    start.m_Position3D.y != entity->m_Position3D->y ||
                                    start.m_Position3D.z != entity->m_Position3D->z;
                                const bool b_size_changed = (entity->m_Size3D != nullptr) &&
                                    (start.m_Size3D.x != entity->m_Size3D->x ||
                                        start.m_Size3D.y != entity->m_Size3D->y ||
                                        start.m_Size3D.z != entity->m_Size3D->z);
                                const bool b_rotation_changed = (entity->m_Rotation3D != nullptr) &&
                                    (start.m_Rotation3D.x != entity->m_Rotation3D->x ||
                                        start.m_Rotation3D.y != entity->m_Rotation3D->y ||
                                        start.m_Rotation3D.z != entity->m_Rotation3D->z);
                                if (!b_position_changed && !b_size_changed && !b_rotation_changed)
                                {
                                    continue;
                                }

                                SceneCommands::FEntityTransformEntry entry;
                                entry.m_Position3D = entity->m_Position3D;
                                entry.m_Size3D = entity->m_Size3D;
                                entry.m_Rotation3D = entity->m_Rotation3D;
                                entry.m_Before.m_Position3D = start.m_Position3D;
                                entry.m_Before.m_Size3D = start.m_Size3D;
                                entry.m_Before.m_Rotation3D = start.m_Rotation3D;
                                entry.m_After = SceneCommands::ReadTransform(entry);
                                entries.push_back(entry);
                            }
                            if (!entries.empty())
                            {
                                const char* command_name =
                                    ((m_GizmoMode == EGizmoMode::RotateX) || (m_GizmoMode == EGizmoMode::RotateY) ||
                                        (m_GizmoMode == EGizmoMode::RotateZ))
                                    ? "Rotate Entities"
                                    : (((m_GizmoMode == EGizmoMode::Scale) || (m_GizmoMode == EGizmoMode::ScaleX) ||
                                           (m_GizmoMode == EGizmoMode::ScaleY) || (m_GizmoMode == EGizmoMode::ScaleZ))
                                              ? "Scale Entities"
                                              : "Move Entities");
                                editor->GetCommandStack().Record(
                                    std::make_unique<SceneCommands::EntityTransformCommand>(
                                        std::move(entries), command_name));
                            }
                            m_GizmoStarts.clear();
                            m_GizmoHandle = -1;
                            m_GizmoMode = EGizmoMode::None;
                            m_bGizmoGroupDrag = false;
                        }
                    }

                    const ImU32 axis_x_color = IM_COL32(235, 90, 90, 230);
                    const ImU32 axis_y_color = IM_COL32(100, 210, 130, 230);
                    const ImU32 axis_z_color = IM_COL32(90, 140, 235, 230);
                    const ImU32 active_color = IM_COL32(255, 210, 80, 240);
                    const ImU32 handle_fill = IM_COL32(245, 245, 245, 235);
                    const ImU32 handle_edge = IM_COL32(20, 20, 20, 220);
                    ImDrawList* draw_list = ImGui::GetWindowDrawList();

                    // Oriented selection box.
                    if (selected_entity->m_Size3D != nullptr)
                    {
                        const Vector3 half = Vector3Scale(*selected_entity->m_Size3D, 0.5f);
                        Vector3 corners[8];
                        int corner_index = 0;
                        for (int z = -1; z <= 1; z += 2)
                        {
                            for (int y = -1; y <= 1; y += 2)
                            {
                                for (int x = -1; x <= 1; x += 2)
                                {
                                    const Vector3 local = Vector3Add(
                                        selected_entity->m_Origin3D, Vector3{ half.x * x, half.y * y, half.z * z });
                                    corners[corner_index++] = Vector3Add(*selected_entity->m_Position3D,
                                        GizmoMath::RotateEuler(local,
                                            (selected_entity->m_Rotation3D != nullptr) ? *selected_entity->m_Rotation3D
                                                                                       : Vector3{ 0.0f, 0.0f, 0.0f }));
                                }
                            }
                        }
                        ImVec2 screen_corners[8];
                        bool valid[8]{};
                        for (int index = 0; index < 8; ++index)
                        {
                            valid[index] = project_world(corners[index], screen_corners[index]);
                        }
                        constexpr int edges[12][2] = { { 0, 1 }, { 0, 2 }, { 1, 3 }, { 2, 3 }, { 4, 5 }, { 4, 6 },
                            { 5, 7 }, { 6, 7 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };
                        for (const auto& edge : edges)
                        {
                            if (valid[edge[0]] && valid[edge[1]])
                            {
                                draw_list->AddLine(screen_corners[edge[0]], screen_corners[edge[1]],
                                    IM_COL32(255, 255, 255, 90), 1.0f);
                            }
                        }
                    }

                    if (tool == ETransformTool::Move)
                    {
                        const auto draw_axis = [&](bool b_valid, ImVec2 end, ImU32 color, EGizmoMode mode)
                        {
                            if (!b_valid)
                            {
                                return;
                            }
                            const bool b_active = (m_GizmoMode == mode);
                            draw_list->AddLine(center_screen, end, b_active ? active_color : color, 2.0f);
                            draw_list->AddCircleFilled(end, 4.0f, b_active ? active_color : color);
                        };
                        draw_axis(b_x, x_end, axis_x_color, EGizmoMode::AxisX);
                        draw_axis(b_y, y_end, axis_y_color, EGizmoMode::AxisY);
                        draw_axis(b_z, z_end, axis_z_color, EGizmoMode::AxisZ);
                        draw_list->AddRectFilled(ImVec2(center_screen.x - 4.0f, center_screen.y - 4.0f),
                            ImVec2(center_screen.x + 4.0f, center_screen.y + 4.0f), handle_fill);
                        draw_list->AddRect(ImVec2(center_screen.x - 4.0f, center_screen.y - 4.0f),
                            ImVec2(center_screen.x + 4.0f, center_screen.y + 4.0f), handle_edge);
                    }
                    else if (tool == ETransformTool::Rotate)
                    {
                        const auto draw_ring =
                            [&](const ImVec2* points, const bool* valid, ImU32 color, EGizmoMode mode)
                        {
                            const bool b_active = b_has_rotation3d && (m_GizmoMode == mode);
                            for (int index = 0; index < c_RING_SEGMENTS; ++index)
                            {
                                const int next = (index + 1) % c_RING_SEGMENTS;
                                if (valid[index] && valid[next])
                                {
                                    draw_list->AddLine(points[index], points[next], b_active ? active_color : color,
                                        b_active ? 2.5f : 2.0f);
                                }
                            }
                        };
                        const ImU32 disabled_color = IM_COL32(160, 160, 160, 150);
                        draw_ring(ring_x, ring_x_valid, b_has_rotation3d ? axis_x_color : disabled_color,
                            EGizmoMode::RotateX);
                        draw_ring(ring_y, ring_y_valid, b_has_rotation3d ? axis_y_color : disabled_color,
                            EGizmoMode::RotateY);
                        draw_ring(ring_z, ring_z_valid, b_has_rotation3d ? axis_z_color : disabled_color,
                            EGizmoMode::RotateZ);
                    }
                    else if ((tool == ETransformTool::Scale) && b_has_size3d)
                    {
                        const auto draw_scale_axis = [&](bool b_valid, ImVec2 end, ImU32 color, EGizmoMode mode)
                        {
                            if (!b_valid)
                            {
                                return;
                            }
                            const bool b_active = (m_GizmoMode == mode);
                            draw_list->AddLine(center_screen, end, b_active ? active_color : color, 2.0f);
                            draw_list->AddRectFilled(ImVec2(end.x - 5.0f, end.y - 5.0f),
                                ImVec2(end.x + 5.0f, end.y + 5.0f), b_active ? active_color : color);
                        };
                        draw_scale_axis(b_x, x_end, axis_x_color, EGizmoMode::ScaleX);
                        draw_scale_axis(b_y, y_end, axis_y_color, EGizmoMode::ScaleY);
                        draw_scale_axis(b_z, z_end, axis_z_color, EGizmoMode::ScaleZ);
                        const bool b_active_center = (m_GizmoMode == EGizmoMode::Scale);
                        draw_list->AddRectFilled(ImVec2(center_screen.x - 5.0f, center_screen.y - 5.0f),
                            ImVec2(center_screen.x + 5.0f, center_screen.y + 5.0f),
                            b_active_center ? active_color : handle_fill);
                        draw_list->AddRect(ImVec2(center_screen.x - 5.0f, center_screen.y - 5.0f),
                            ImVec2(center_screen.x + 5.0f, center_screen.y + 5.0f), handle_edge);
                    }
                }
            }
            else if (m_bGizmo3D)
            {
                m_GizmoMode = EGizmoMode::None;
                m_GizmoHandle = -1;
            }
        }

        if (!editor->b_IsPlaying)
        {
            // Tool shortcuts are editor-wide: selecting in the hierarchy and
            // pressing E must not require the viewport to hold focus. Skip them
            // while typing, while the terminal captures keys, during a drag, or
            // while the 3D fly controls are active.
            if (!ImGui::GetIO().WantTextInput && !editor->GetTerminal().b_IsKeyboardCaptured() &&
                !ImGui::IsMouseDown(ImGuiMouseButton_Right) && (m_GizmoMode == EGizmoMode::None) && !m_bDragging)
            {
                int next_tool = prefs.SceneTransformTool;
                if (ImGui::IsKeyPressed(ImGuiKey_W, false))
                {
                    next_tool = static_cast<int>(ETransformTool::Move);
                }
                else if (ImGui::IsKeyPressed(ImGuiKey_E, false))
                {
                    next_tool = static_cast<int>(ETransformTool::Rotate);
                }
                else if (ImGui::IsKeyPressed(ImGuiKey_R, false))
                {
                    next_tool = static_cast<int>(ETransformTool::Scale);
                }

                if (next_tool != prefs.SceneTransformTool)
                {
                    prefs.SceneTransformTool = next_tool;
                    m_GizmoMode = EGizmoMode::None;
                    m_GizmoHandle = -1;
                    m_GizmoStarts.clear();
                    m_bGizmoEntity = false;
                    m_bGizmo3D = false;
                    EditorPreferences::GetInstance().m_bSaveToFile();
                }
            }

            // Grid/snap toggles stay viewport-local.
            if (!ImGui::GetIO().WantTextInput && !editor->GetTerminal().b_IsKeyboardCaptured() &&
                (b_image_hovered || ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)))
            {
                if (ImGui::IsKeyChordPressed(ImGuiMod_Shift | ImGuiKey_G))
                {
                    prefs.SceneSnapEnabled = !prefs.SceneSnapEnabled;
                    EditorPreferences::GetInstance().m_bSaveToFile();
                }
                else if (ImGui::IsKeyPressed(ImGuiKey_G, false))
                {
                    prefs.SceneGridEnabled = !prefs.SceneGridEnabled;
                    EditorPreferences::GetInstance().m_bSaveToFile();
                }
            }

            if (mutable_camera != nullptr)
            {
                ImGuiIO& io = ImGui::GetIO();

                if (b_image_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle))
                {
                    m_bPanning = true;
                }

                if (m_bPanning)
                {
                    if (ImGui::IsMouseDown(ImGuiMouseButton_Middle))
                    {
                        const Vector2 current_world = scene_to_world(screen_to_scene(io.MousePos));
                        const Vector2 previous_world = scene_to_world(screen_to_scene(
                            ImVec2{ io.MousePos.x - io.MouseDelta.x, io.MousePos.y - io.MouseDelta.y }));
                        Camera2DMath::Pan(*mutable_camera, previous_world, current_world);
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    }
                    else
                    {
                        m_bPanning = false;
                    }
                }
                else if (b_image_hovered && io.MouseWheel != 0.0f)
                {
                    Camera2DMath::b_ZoomAt(*mutable_camera, screen_to_scene(io.MousePos), io.MouseWheel);
                }

                if (!io.WantTextInput &&
                    (b_image_hovered || ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) &&
                    ImGui::IsKeyPressed(ImGuiKey_F))
                {
                    bool b_has_target = false;
                    Vector2 center{ 0.0f, 0.0f };

                    if (const GameEditor::FEditorEntityRef* entity = editor->GetSelectedEditorEntity())
                    {
                        if (entity->m_Position != nullptr)
                        {
                            const Rectangle rect = entity_rect(*entity);
                            center = { rect.x + (rect.width * 0.5f), rect.y + (rect.height * 0.5f) };
                            b_has_target = true;
                        }
                    }
                    else if (const t_SceneObject* object = editor->GetSelectedSceneObject())
                    {
                        const Rectangle rect = object_rect(*object);
                        center = { rect.x + (rect.width * 0.5f), rect.y + (rect.height * 0.5f) };
                        b_has_target = true;
                    }

                    if (b_has_target)
                    {
                        Camera2DMath::Frame(*mutable_camera, center);
                    }
                }
            }
            else
            {
                m_bPanning = false;
            }

            if (editor->b_ActiveMapUses3DView())
            {
                EditorCamera3D& editor_camera = editor->GetEditorCamera3D();
                ImGuiIO& io = ImGui::GetIO();

                if (b_image_hovered)
                {
                    if (ImGui::IsMouseDown(ImGuiMouseButton_Right))
                    {
                        editor_camera.Look(io.MouseDelta.x, io.MouseDelta.y);
                        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
                        b_camera_navigating = true;

                        const float move_right =
                            (ImGui::IsKeyDown(ImGuiKey_D) ? 1.0f : 0.0f) - (ImGui::IsKeyDown(ImGuiKey_A) ? 1.0f : 0.0f);
                        const float move_forward =
                            (ImGui::IsKeyDown(ImGuiKey_W) ? 1.0f : 0.0f) - (ImGui::IsKeyDown(ImGuiKey_S) ? 1.0f : 0.0f);
                        const float move_up =
                            (ImGui::IsKeyDown(ImGuiKey_E) ? 1.0f : 0.0f) - (ImGui::IsKeyDown(ImGuiKey_Q) ? 1.0f : 0.0f);

                        if (!io.WantTextInput && ((move_right != 0.0f) || (move_forward != 0.0f) || (move_up != 0.0f)))
                        {
                            editor_camera.Move({ move_right, move_up, move_forward }, io.DeltaTime, io.KeyShift);
                        }
                    }
                    if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle))
                    {
                        editor_camera.Pan(io.MouseDelta.x, io.MouseDelta.y, image_size.y);
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        b_camera_navigating = true;
                    }
                    if (io.MouseWheel != 0.0f)
                    {
                        editor_camera.Dolly(io.MouseWheel);
                    }
                }

                if (!io.WantTextInput &&
                    (b_image_hovered || ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) &&
                    ImGui::IsKeyPressed(ImGuiKey_F))
                {
                    if (const GameEditor::FEditorEntityRef* entity = editor->GetSelectedEditorEntity();
                        (entity != nullptr) && (entity->m_Position3D != nullptr))
                    {
                        const Vector3 rotation =
                            (entity->m_Rotation3D != nullptr) ? *entity->m_Rotation3D : Vector3{ 0.0f, 0.0f, 0.0f };
                        const Vector3 size =
                            (entity->m_Size3D != nullptr) ? *entity->m_Size3D : Vector3{ 1.0f, 1.0f, 1.0f };
                        const Vector3 local_center = Vector3Add(entity->m_Origin3D, Vector3Scale(size, 0.5f));
                        const Vector3 center =
                            Vector3Add(*entity->m_Position3D, GizmoMath::RotateEuler(local_center, rotation));
                        const float radius = std::max(0.1f, Vector3Length(size) * 0.5f);

                        editor_camera.Focus(center, radius);
                    }
                }
            }

            // 3D click selection: ray against each entity's editor box.
            if (!editor->b_IsPlaying && editor->b_ActiveMapUses3DView() && !b_gizmo_consumed && !b_camera_navigating &&
                b_image_hovered && !m_bDragging && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            {
                const Camera3D camera_3d = editor->GetActiveViewCamera3D();
                const Vector2 scene_mouse = screen_to_scene(ImGui::GetMousePos());
                const Ray ray = GetScreenToWorldRayEx(scene_mouse, camera_3d, editor->m_SceneSettings.m_SceneWidth,
                    editor->m_SceneSettings.m_SceneHeight);

                float best_distance = std::numeric_limits<float>::max();
                uint64_t best_id = 0;
                for (const GameEditor::FEditorEntityRef& entity : editor->GetEditorEntities())
                {
                    if ((entity.m_Position3D == nullptr) || ((entity.m_Visible != nullptr) && !*entity.m_Visible))
                    {
                        continue;
                    }

                    const Vector3 size = (entity.m_Size3D != nullptr) ? *entity.m_Size3D : Vector3{ 1.0f, 1.0f, 1.0f };
                    const Vector3 rotation =
                        (entity.m_Rotation3D != nullptr) ? *entity.m_Rotation3D : Vector3{ 0.0f, 0.0f, 0.0f };
                    const Vector3 half = Vector3Scale(size, 0.5f);
                    const Vector3 local_center = Vector3Add(entity.m_Origin3D, half);
                    const Vector3 center =
                        Vector3Add(*entity.m_Position3D, GizmoMath::RotateEuler(local_center, rotation));

                    const RayCollision hit = GizmoMath::RayOBBIntersect(ray, center, half, rotation);
                    if (hit.hit && hit.distance < best_distance)
                    {
                        best_distance = hit.distance;
                        best_id = entity.m_Id;
                    }
                }

                if (best_id != 0)
                {
                    const ImGuiIO& io = ImGui::GetIO();
                    if (io.KeyCtrl)
                    {
                        editor->ToggleEditorEntitySelection(best_id);
                    }
                    else if (io.KeyShift)
                    {
                        editor->AddEditorEntityToSelection(best_id);
                    }
                    else
                    {
                        editor->SelectEditorEntity(best_id);
                    }
                    b_gizmo_consumed = true;
                }
                else if (!ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyShift)
                {
                    editor->ClearSelection();
                }
            }

            if (!b_gizmo_consumed && b_image_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !m_bDragging)
            {
                const ImGuiIO& io = ImGui::GetIO();
                const bool b_additive = io.KeyCtrl || io.KeyShift;
                const Vector2 scene_mouse = screen_to_scene(ImGui::GetMousePos());
                const Vector2 world_mouse = scene_to_world(scene_mouse);
                bool b_hit_entity = false;

                // Gameplay entities take priority over editor props.
                const auto& editor_entities = editor->GetEditorEntities();
                for (auto it = editor_entities.rbegin(); it != editor_entities.rend(); ++it)
                {
                    if (it->m_Position == nullptr)
                    {
                        continue;
                    }
                    if (it->m_Visible != nullptr && !*it->m_Visible)
                    {
                        continue;
                    }
                    const Rectangle rect = entity_rect(*it);
                    const Vector2 center{ rect.x + (rect.width * 0.5f), rect.y + (rect.height * 0.5f) };
                    const float rotation = (it->m_Rotation != nullptr) ? *it->m_Rotation : 0.0f;
                    if (!GizmoMath::PointInBox2D(world_mouse, center, { rect.width, rect.height }, rotation))
                    {
                        continue;
                    }

                    b_hit_entity = true;
                    if (b_additive)
                    {
                        if (io.KeyCtrl)
                        {
                            editor->ToggleEditorEntitySelection(it->m_Id);
                        }
                        else
                        {
                            editor->AddEditorEntityToSelection(it->m_Id);
                        }
                        break;
                    }

                    if (editor->m_SelectionKind != GameEditor::EEditorSelectionKind::GameplayEntity ||
                        !editor->b_IsEditorEntitySelected(it->m_Id))
                    {
                        editor->SelectEditorEntity(it->m_Id);
                    }

                    // Drag the whole selection from its captured start values.
                    if (static_cast<ETransformTool>(std::clamp(prefs.SceneTransformTool, 0, 2)) == ETransformTool::Move)
                    {
                        m_bDragging = true;
                        m_bDraggingEntity = true;
                        m_DragEntityId = it->m_Id;
                        m_DragStartWorldMouse = world_mouse;
                        m_DragStarts.clear();
                        for (const uint64_t id : editor->GetSelectedEditorEntityIds())
                        {
                            for (const GameEditor::FEditorEntityRef& entity : editor->GetEditorEntities())
                            {
                                if (entity.m_Id == id && entity.m_Position != nullptr)
                                {
                                    FDragStart start;
                                    start.m_EntityId = id;
                                    start.m_Position = *entity.m_Position;
                                    start.m_Size = (entity.m_Size != nullptr) ? *entity.m_Size : Vector2{ 1.0f, 1.0f };
                                    start.m_Rotation = (entity.m_Rotation != nullptr) ? *entity.m_Rotation : 0.0f;
                                    m_DragStarts.push_back(start);
                                    break;
                                }
                            }
                        }
                    }
                    break;
                }

                if (!b_hit_entity)
                {
                    // Topmost first: higher layer wins, later object wins a tie.
                    std::vector<const t_SceneObject*> ordered;
                    ordered.reserve(scene.GetObjects().size());
                    for (const t_SceneObject& object : scene.GetObjects())
                    {
                        if (object.m_bVisible)
                        {
                            ordered.push_back(&object);
                        }
                    }
                    std::ranges::stable_sort(ordered, {}, [](const t_SceneObject* object) { return object->m_Layer; });

                    const t_SceneObject* hit = nullptr;
                    for (auto it = ordered.rbegin(); it != ordered.rend(); ++it)
                    {
                        const Rectangle rect = object_rect(**it);
                        const Vector2 rotated_half =
                            GizmoMath::Rotate({ rect.width * 0.5f, rect.height * 0.5f }, (*it)->m_Rotation);
                        const Vector2 center{ rect.x + rotated_half.x, rect.y + rotated_half.y };
                        if (GizmoMath::PointInBox2D(
                                world_mouse, center, { rect.width, rect.height }, (*it)->m_Rotation))
                        {
                            hit = *it;
                            break;
                        }
                    }

                    if (hit != nullptr)
                    {
                        if (b_additive)
                        {
                            if (io.KeyCtrl)
                            {
                                editor->ToggleSceneObjectSelection(hit->m_Id);
                            }
                            else
                            {
                                editor->AddSceneObjectToSelection(hit->m_Id);
                            }
                        }
                        else
                        {
                            if (editor->m_SelectionKind != GameEditor::EEditorSelectionKind::SceneObject ||
                                !editor->b_IsSceneObjectSelected(hit->m_Id))
                            {
                                editor->SelectSceneObject(hit->m_Id);
                            }

                            if (static_cast<ETransformTool>(std::clamp(prefs.SceneTransformTool, 0, 2)) ==
                                ETransformTool::Move)
                            {
                                m_bDragging = true;
                                m_bDraggingEntity = false;
                                m_DragObjectId = hit->m_Id;
                                m_DragStartWorldMouse = world_mouse;
                                m_DragStarts.clear();
                                for (const uint32_t id : editor->GetSelectedSceneObjectIds())
                                {
                                    if (const t_SceneObject* object = scene.FindObject(id))
                                    {
                                        FDragStart start;
                                        start.m_SceneId = id;
                                        start.m_Position = object->m_Position;
                                        start.m_Scale = object->m_Scale;
                                        start.m_Rotation = object->m_Rotation;
                                        m_DragStarts.push_back(start);
                                    }
                                }
                            }
                        }
                    }
                    else if (!b_additive)
                    {
                        editor->ClearSelection();
                    }
                    // Additive click on empty space keeps the existing set.
                }
            }

            if (m_bDragging)
            {
                const ImGuiIO& io = ImGui::GetIO();
                const Vector2 current_world = scene_to_world(screen_to_scene(io.MousePos));
                const Vector2 delta = { current_world.x - m_DragStartWorldMouse.x,
                    current_world.y - m_DragStartWorldMouse.y };

                if (m_bDraggingEntity)
                {
                    for (const FDragStart& start : m_DragStarts)
                    {
                        for (GameEditor::FEditorEntityRef& entity : editor->GetEditorEntities())
                        {
                            if (entity.m_Id != start.m_EntityId || entity.m_Position == nullptr)
                            {
                                continue;
                            }

                            Vector2 position = { start.m_Position.x + delta.x, start.m_Position.y + delta.y };
                            if (prefs.SceneSnapEnabled)
                            {
                                position = GizmoMath::SnapVector2(position, prefs.SceneSnapStep);
                            }
                            *entity.m_Position = position;
                            break;
                        }
                    }
                }
                else
                {
                    bool b_moved = false;
                    for (const FDragStart& start : m_DragStarts)
                    {
                        t_SceneObject* object = scene.FindObject(start.m_SceneId);
                        if (object == nullptr)
                        {
                            continue;
                        }

                        Vector2 position = { start.m_Position.x + delta.x, start.m_Position.y + delta.y };
                        if (prefs.SceneSnapEnabled)
                        {
                            position = GizmoMath::SnapVector2(position, prefs.SceneSnapStep);
                        }
                        object->m_Position = position;
                        b_moved = true;
                    }
                    if (b_moved)
                    {
                        scene.MarkDirty();
                    }
                }

                if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
                {
                    if (m_bDraggingEntity)
                    {
                        std::vector<SceneCommands::FEntityTransformEntry> entries;
                        for (const FDragStart& start : m_DragStarts)
                        {
                            for (GameEditor::FEditorEntityRef& entity : editor->GetEditorEntities())
                            {
                                if (entity.m_Id != start.m_EntityId || entity.m_Position == nullptr)
                                {
                                    continue;
                                }
                                if (start.m_Position.x == entity.m_Position->x &&
                                    start.m_Position.y == entity.m_Position->y)
                                {
                                    break;
                                }

                                SceneCommands::FEntityTransformEntry entry;
                                entry.m_Position = entity.m_Position;
                                entry.m_Before.m_Position = start.m_Position;
                                entry.m_After.m_Position = *entity.m_Position;
                                entries.push_back(entry);
                                break;
                            }
                        }
                        if (!entries.empty())
                        {
                            editor->GetCommandStack().Record(std::make_unique<SceneCommands::EntityTransformCommand>(
                                std::move(entries), "Move Entities"));
                        }
                    }
                    else
                    {
                        std::vector<SceneCommands::FSceneObjectTransformEntry> entries;
                        for (const FDragStart& start : m_DragStarts)
                        {
                            t_SceneObject* object = scene.FindObject(start.m_SceneId);
                            if (object == nullptr)
                            {
                                continue;
                            }

                            const SceneCommands::FSceneObjectTransform after = SceneCommands::ReadTransform(*object);
                            if (start.m_Position.x == after.m_Position.x && start.m_Position.y == after.m_Position.y)
                            {
                                continue;
                            }

                            SceneCommands::FSceneObjectTransformEntry entry;
                            entry.m_Id = start.m_SceneId;
                            entry.m_Before = { start.m_Position, start.m_Rotation, start.m_Scale };
                            entry.m_After = after;
                            entries.push_back(entry);
                        }
                        if (!entries.empty())
                        {
                            editor->GetCommandStack().Record(
                                std::make_unique<SceneCommands::SceneObjectsTransformCommand>(
                                    scene, std::move(entries), "Move Objects"));
                        }
                    }

                    m_bDragging = false;
                    m_bDraggingEntity = false;
                    m_DragStarts.clear();
                }
            }
        }
        else
        {
            m_bDragging = false;
            m_bDraggingEntity = false;
            m_bPanning = false;
        }

        // Delete works from the viewport too: the hierarchy is not the only
        // place a multi-selection can be created.
        if (!editor->b_IsPlaying && !ImGui::GetIO().WantTextInput && !editor->GetTerminal().b_IsKeyboardCaptured() &&
            (b_image_hovered || ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) &&
            ImGui::IsKeyPressed(ImGuiKey_Delete) &&
            editor->m_SelectionKind == GameEditor::EEditorSelectionKind::SceneObject &&
            !editor->GetSelectedSceneObjectIds().empty())
        {
            const std::vector<uint32_t> ids = editor->GetSelectedSceneObjectIds();
            const std::string prompt = ids.size() > 1
                ? "Delete the " + std::to_string(ids.size()) + " selected scene objects?"
                : std::string("Delete the selected scene object?");
            if (tinyfd_messageBox("Delete Object", prompt.c_str(), "yesno", "warning", 0) == 1)
            {
                editor->GetCommandStack().Push(std::make_unique<SceneCommands::SceneObjectRemoveCommand>(scene, ids));
                editor->ClearSelection();
            }
        }

        if (ImGui::BeginDragDropTarget())
        {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("RAYWAVES_ASSET"))
            {
                const std::string relative_path(
                    static_cast<const char*>(payload->Data), static_cast<size_t>(payload->DataSize) - 1);
                if (!relative_path.empty())
                {
                    const Vector2 position = scene_to_world(screen_to_scene(ImGui::GetMousePos()));
                    auto command = std::make_unique<SceneCommands::SceneObjectAddCommand>(
                        scene, "Sprite", position, relative_path);
                    auto* raw = command.get();
                    editor->GetCommandStack().Push(std::move(command));
                    editor->SelectSceneObject(raw->Id());
                }
            }
            ImGui::EndDragDropTarget();
        }

        if (editor->b_IsPlaying && b_image_hovered)
        {
            ImGui::SetTooltip("Pause playback to edit.");
        }

        if (!editor->b_IsPlaying && mutable_camera != nullptr)
        {
            const char* tool_name = (prefs.SceneTransformTool == static_cast<int>(ETransformTool::Rotate))
                ? "Rotate"
                : ((prefs.SceneTransformTool == static_cast<int>(ETransformTool::Scale)) ? "Scale" : "Move");
            const std::string hint = std::string("Tool: ") + tool_name +
                " (W/E/R)  |  MMB Pan  |  Wheel Zoom  |  F Frame  |  G Grid  |  Shift+G Snap";
            const ImVec2 text_size = ImGui::CalcTextSize(hint.c_str());
            const ImVec2 text_pos{ image_min.x + 8.0f, image_max.y - text_size.y - 8.0f };
            ImDrawList* draw_list = ImGui::GetWindowDrawList();
            draw_list->AddRectFilled(ImVec2{ text_pos.x - 4.0f, text_pos.y - 2.0f },
                ImVec2{ text_pos.x + text_size.x + 4.0f, text_pos.y + text_size.y + 2.0f }, IM_COL32(0, 0, 0, 140),
                3.0f);
            draw_list->AddText(text_pos, ImGui::GetColorU32(ImGuiCol_TextDisabled), hint.c_str());

            // Readout occupies the opposite corner so it never covers the hint.
            char position_text[96] = "x -  y -";
            if (b_image_hovered)
            {
                const Vector2 cursor_world =
                    GetScreenToWorld2D(screen_to_scene(ImGui::GetIO().MousePos), *mutable_camera);
                std::snprintf(position_text, sizeof(position_text), "x %.1f  y %.1f", cursor_world.x, cursor_world.y);
            }

            char state_text[96];
            std::snprintf(state_text, sizeof(state_text), "Zoom %d%%  |  Sel %d",
                static_cast<int>(std::lround(mutable_camera->zoom * 100.0f)),
                static_cast<int>(editor->GetSelectionCount()));

            const float line_height = ImGui::GetTextLineHeight();
            const float readout_width =
                std::max(ImGui::CalcTextSize(position_text).x, ImGui::CalcTextSize(state_text).x);

            // Small viewports cannot fit the hint and the readout side by side,
            // so the readout moves above the hint instead of overlapping it.
            const float readout_bottom_y =
                (image_size.x < (text_size.x + readout_width + 32.0f)) ? text_pos.y - 8.0f : image_max.y - 8.0f;
            const ImVec2 readout_max{ image_max.x - 8.0f, readout_bottom_y };
            const ImVec2 readout_min{ readout_max.x - readout_width - 8.0f,
                readout_max.y - (line_height * 2.0f) - 6.0f };
            draw_list->AddRectFilled(readout_min, readout_max, IM_COL32(0, 0, 0, 140), 3.0f);
            draw_list->AddText(ImVec2{ readout_min.x + 4.0f, readout_min.y + 3.0f },
                ImGui::GetColorU32(ImGuiCol_TextDisabled), position_text);
            draw_list->AddText(ImVec2{ readout_min.x + 4.0f, readout_min.y + 3.0f + line_height },
                ImGui::GetColorU32(ImGuiCol_Text), state_text);
        }
        else if (!editor->b_IsPlaying && mutable_camera == nullptr && b_image_hovered)
        {
            ImGui::SetMouseCursor(ImGuiMouseCursor_NotAllowed);
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleVar();

    ImGui::End();
}
