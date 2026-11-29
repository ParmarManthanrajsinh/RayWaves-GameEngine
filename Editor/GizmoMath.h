#pragma once
#include <raylib.h>

// Pure transform math for the editor viewport. Kept free of ImGui so the
// snapping, rotation, scaling, and picking rules are unit-testable.
namespace GizmoMath
{
// Rounds to the nearest multiple of step. A non-positive step disables
// snapping and returns the value unchanged.
float SnapValue(float value, float step);
Vector2 SnapVector2(Vector2 value, float step);
Vector3 SnapVector3(Vector3 value, float step);

// Normalizes degrees to [-180, 180) so rotation never grows without bound.
float WrapDegrees(float degrees);

// Snaps an angle to a step, then normalizes it.
float SnapAngleDegrees(float degrees, float step);

Vector2 Rotate(Vector2 point, float degrees);

// Point-in-box test in the box's local space.
bool PointInBox2D(Vector2 point, Vector2 center, Vector2 size, float rotation);

// Screen-space radius for a rotation ring around an object whose half-extent is
// object_half_extent_px. Clamped so the handle stays visible for huge or tiny
// selections.
float RotationRingRadiusPx(float object_half_extent_px);

// Signed screen-space angle from start_point to current_point around center.
// Positive values follow raylib's clockwise screen rotation.
float RotationDeltaDegrees(Vector2 center, Vector2 start_point, Vector2 current_point);

// A rotated 2D box used by scene sprites and gameplay entities.
struct FBox2D
{
    Vector2 m_Center{ 0.0f, 0.0f };
    Vector2 m_Size{ 1.0f, 1.0f };
    float m_Rotation = 0.0f;
};

// Scales a box from one corner or edge. local_handle uses -1/0/1 on each axis:
// (+1, 0) is the right edge, (0, -1) the top edge, (+1, +1) the bottom-right
// corner. The opposite corner/edge stays fixed. With b_uniform the aspect ratio
// is preserved. Sizes are clamped to min_size.
FBox2D ScaleBox2D(const FBox2D& start, Vector2 local_handle, Vector2 current_world, bool b_uniform, float min_size);

struct FBox3D
{
    Vector3 m_Center{ 0.0f, 0.0f, 0.0f };
    Vector3 m_Size{ 1.0f, 1.0f, 1.0f };
    // Euler degrees, applied in raylib's MatrixRotateXYZ order.
    Vector3 m_Rotation{ 0.0f, 0.0f, 0.0f };
};

// 3D counterpart of ScaleBox2D. local_handle marks the dragged face/corner;
// all-zero components keep that size. The opposite side stays fixed.
FBox3D ScaleBox3D(const FBox3D& start, Vector3 local_handle, Vector3 current_world, bool b_uniform, float min_size);

Matrix EulerRotation(Vector3 degrees);
Vector3 RotateEuler(Vector3 point, Vector3 degrees);
Vector3 RotateEulerInverse(Vector3 point, Vector3 degrees);

// Rotates point around pivot using a world-space axis.
Vector3 RotateAroundAxis(Vector3 point, Vector3 pivot, Vector3 axis, float degrees);

// Ray against an oriented box. half_extents are local (already scaled), and
// rotation is Euler degrees. The returned distance is world-space.
RayCollision RayOBBIntersect(Ray ray, Vector3 center, Vector3 half_extents, Vector3 rotation_degrees);
} // namespace GizmoMath
