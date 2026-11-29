#include "GizmoMath.h"

#include <algorithm>
#include <cmath>
#include <raymath.h>

namespace GizmoMath
{
namespace
{
constexpr float c_MIN_SIZE = 0.0001f;

float ClampSize(float value, float min_size)
{
    return std::max(value, std::max(min_size, c_MIN_SIZE));
}
} // namespace

float SnapValue(float value, float step)
{
    if (step <= 0.0f || !std::isfinite(step) || !std::isfinite(value))
    {
        return value;
    }
    return std::round(value / step) * step;
}

Vector2 SnapVector2(Vector2 value, float step)
{
    return { SnapValue(value.x, step), SnapValue(value.y, step) };
}

Vector3 SnapVector3(Vector3 value, float step)
{
    return { SnapValue(value.x, step), SnapValue(value.y, step), SnapValue(value.z, step) };
}

float WrapDegrees(float degrees)
{
    if (!std::isfinite(degrees))
    {
        return 0.0f;
    }
    float wrapped = std::fmod(degrees + 180.0f, 360.0f);
    if (wrapped < 0.0f)
    {
        wrapped += 360.0f;
    }
    return wrapped - 180.0f;
}

float SnapAngleDegrees(float degrees, float step)
{
    if (step <= 0.0f || !std::isfinite(step))
    {
        return WrapDegrees(degrees);
    }
    return WrapDegrees(std::round(degrees / step) * step);
}

Vector2 Rotate(Vector2 point, float degrees)
{
    const float radians = degrees * DEG2RAD;
    const float cosine = std::cos(radians);
    const float sine = std::sin(radians);
    return { (point.x * cosine) - (point.y * sine), (point.x * sine) + (point.y * cosine) };
}

bool PointInBox2D(Vector2 point, Vector2 center, Vector2 size, float rotation)
{
    const Vector2 local = Rotate({ point.x - center.x, point.y - center.y }, -rotation);
    return (std::fabs(local.x) <= (size.x * 0.5f)) && (std::fabs(local.y) <= (size.y * 0.5f));
}

float RotationRingRadiusPx(float object_half_extent_px)
{
    if (!std::isfinite(object_half_extent_px))
    {
        return 44.0f;
    }
    return std::clamp(object_half_extent_px + 32.0f, 44.0f, 120.0f);
}

float RotationDeltaDegrees(Vector2 center, Vector2 start_point, Vector2 current_point)
{
    const Vector2 start_delta{ start_point.x - center.x, start_point.y - center.y };
    const Vector2 current_delta{ current_point.x - center.x, current_point.y - center.y };
    if ((start_delta.x == 0.0f && start_delta.y == 0.0f) || (current_delta.x == 0.0f && current_delta.y == 0.0f))
    {
        return 0.0f;
    }

    const float start_angle = std::atan2(start_delta.y, start_delta.x) * RAD2DEG;
    const float current_angle = std::atan2(current_delta.y, current_delta.x) * RAD2DEG;
    return WrapDegrees(current_angle - start_angle);
}

FBox2D ScaleBox2D(const FBox2D& start, Vector2 local_handle, Vector2 current_world, bool b_uniform, float min_size)
{
    FBox2D result = start;
    const Vector2 start_size{ ClampSize(start.m_Size.x, min_size), ClampSize(start.m_Size.y, min_size) };
    result.m_Size = start_size;

    const Vector2 anchor_local{ -local_handle.x * start_size.x * 0.5f, -local_handle.y * start_size.y * 0.5f };
    const Vector2 anchor_world = start.m_Center + Rotate(anchor_local, start.m_Rotation);
    const Vector2 local_current = Rotate(current_world - anchor_world, -start.m_Rotation);

    if (b_uniform)
    {
        float factor = 0.0f;
        if (local_handle.x != 0.0f)
        {
            factor = std::max(factor, (local_handle.x * local_current.x) / start_size.x);
        }
        if (local_handle.y != 0.0f)
        {
            factor = std::max(factor, (local_handle.y * local_current.y) / start_size.y);
        }
        if (!std::isfinite(factor))
        {
            factor = 0.0f;
        }

        const float min_factor = min_size / std::max(start_size.x, start_size.y);
        factor = std::max(factor, min_factor);
        result.m_Size = { start_size.x * factor, start_size.y * factor };
    }
    else
    {
        if (local_handle.x != 0.0f)
        {
            result.m_Size.x = ClampSize(local_handle.x * local_current.x, min_size);
        }
        if (local_handle.y != 0.0f)
        {
            result.m_Size.y = ClampSize(local_handle.y * local_current.y, min_size);
        }
    }

    const Vector2 new_center_local{ local_handle.x * result.m_Size.x * 0.5f, local_handle.y * result.m_Size.y * 0.5f };
    result.m_Center = anchor_world + Rotate(new_center_local, start.m_Rotation);
    result.m_Rotation = start.m_Rotation;
    return result;
}

Matrix EulerRotation(Vector3 degrees)
{
    return MatrixRotateXYZ({ degrees.x * DEG2RAD, degrees.y * DEG2RAD, degrees.z * DEG2RAD });
}

Vector3 RotateEulerInverse(Vector3 point, Vector3 degrees)
{
    return Vector3Transform(point, MatrixTranspose(EulerRotation(degrees)));
}

Vector3 RotateEuler(Vector3 point, Vector3 degrees)
{
    return Vector3Transform(point, EulerRotation(degrees));
}

Vector3 RotateAroundAxis(Vector3 point, Vector3 pivot, Vector3 axis, float degrees)
{
    const Vector3 offset = Vector3Subtract(point, pivot);
    return Vector3Add(pivot, Vector3RotateByAxisAngle(offset, axis, degrees * DEG2RAD));
}

FBox3D ScaleBox3D(const FBox3D& start, Vector3 local_handle, Vector3 current_world, bool b_uniform, float min_size)
{
    FBox3D result = start;
    const Vector3 start_size{ ClampSize(start.m_Size.x, min_size), ClampSize(start.m_Size.y, min_size),
        ClampSize(start.m_Size.z, min_size) };
    result.m_Size = start_size;

    const Vector3 anchor_local{ -local_handle.x * start_size.x * 0.5f, -local_handle.y * start_size.y * 0.5f,
        -local_handle.z * start_size.z * 0.5f };
    const Vector3 anchor_world = Vector3Add(start.m_Center, RotateEuler(anchor_local, start.m_Rotation));
    const Vector3 local_current = RotateEulerInverse(Vector3Subtract(current_world, anchor_world), start.m_Rotation);

    if (b_uniform)
    {
        float factor = 0.0f;
        if (local_handle.x != 0.0f)
        {
            factor = std::max(factor, (local_handle.x * local_current.x) / start_size.x);
        }
        if (local_handle.y != 0.0f)
        {
            factor = std::max(factor, (local_handle.y * local_current.y) / start_size.y);
        }
        if (local_handle.z != 0.0f)
        {
            factor = std::max(factor, (local_handle.z * local_current.z) / start_size.z);
        }
        if (!std::isfinite(factor))
        {
            factor = 0.0f;
        }

        const float min_factor = min_size / std::max({ start_size.x, start_size.y, start_size.z });
        factor = std::max(factor, min_factor);
        result.m_Size = { start_size.x * factor, start_size.y * factor, start_size.z * factor };
    }
    else
    {
        if (local_handle.x != 0.0f)
        {
            result.m_Size.x = ClampSize(local_handle.x * local_current.x, min_size);
        }
        if (local_handle.y != 0.0f)
        {
            result.m_Size.y = ClampSize(local_handle.y * local_current.y, min_size);
        }
        if (local_handle.z != 0.0f)
        {
            result.m_Size.z = ClampSize(local_handle.z * local_current.z, min_size);
        }
    }

    const Vector3 new_center_local{ local_handle.x * result.m_Size.x * 0.5f, local_handle.y * result.m_Size.y * 0.5f,
        local_handle.z * result.m_Size.z * 0.5f };
    result.m_Center = Vector3Add(anchor_world, RotateEuler(new_center_local, start.m_Rotation));
    result.m_Rotation = start.m_Rotation;
    return result;
}

RayCollision RayOBBIntersect(Ray ray, Vector3 center, Vector3 half_extents, Vector3 rotation_degrees)
{
    const Matrix inverse = MatrixTranspose(EulerRotation(rotation_degrees));

    Ray local_ray;
    local_ray.position = Vector3Transform(Vector3Subtract(ray.position, center), inverse);
    local_ray.direction = Vector3Transform(ray.direction, inverse);

    const Vector3 half{ std::max(half_extents.x, c_MIN_SIZE), std::max(half_extents.y, c_MIN_SIZE),
        std::max(half_extents.z, c_MIN_SIZE) };
    const BoundingBox box{ { -half.x, -half.y, -half.z }, { half.x, half.y, half.z } };
    return GetRayCollisionBox(local_ray, box);
}
} // namespace GizmoMath
