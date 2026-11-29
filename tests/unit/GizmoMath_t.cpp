#include "Editor/GizmoMath.h"
#include "doctest/doctest.h"
#include <cmath>

TEST_CASE("GizmoMath: scalar snapping")
{
    CHECK(GizmoMath::SnapValue(7.6f, 4.0f) == doctest::Approx(8.0f));
    CHECK(GizmoMath::SnapValue(-7.6f, 4.0f) == doctest::Approx(-8.0f));
    CHECK(GizmoMath::SnapValue(3.0f, 0.0f) == doctest::Approx(3.0f));
    CHECK(GizmoMath::SnapValue(3.0f, -2.0f) == doctest::Approx(3.0f));

    const Vector2 snapped_2d = GizmoMath::SnapVector2({ 7.6f, -2.4f }, 4.0f);
    CHECK(snapped_2d.x == doctest::Approx(8.0f));
    CHECK(snapped_2d.y == doctest::Approx(-4.0f));

    const Vector3 snapped_3d = GizmoMath::SnapVector3({ 0.4f, 0.6f, -1.5f }, 0.5f);
    CHECK(snapped_3d.x == doctest::Approx(0.5f));
    CHECK(snapped_3d.y == doctest::Approx(0.5f));
    CHECK(snapped_3d.z == doctest::Approx(-1.5f));
}

TEST_CASE("GizmoMath: angle wrapping and snapping")
{
    CHECK(GizmoMath::WrapDegrees(370.0f) == doctest::Approx(10.0f));
    CHECK(GizmoMath::WrapDegrees(-190.0f) == doctest::Approx(170.0f));
    CHECK(GizmoMath::WrapDegrees(180.0f) == doctest::Approx(-180.0f));

    CHECK(GizmoMath::SnapAngleDegrees(8.0f, 15.0f) == doctest::Approx(15.0f));
    CHECK(GizmoMath::SnapAngleDegrees(-8.0f, 15.0f) == doctest::Approx(-15.0f));
    CHECK(GizmoMath::SnapAngleDegrees(100.0f, 0.0f) == doctest::Approx(100.0f));
}

TEST_CASE("GizmoMath: point-in-box respects rotation")
{
    CHECK(GizmoMath::PointInBox2D({ 0.0f, 0.0f }, { 0.0f, 0.0f }, { 10.0f, 10.0f }, 0.0f));
    CHECK_FALSE(GizmoMath::PointInBox2D({ 6.0f, 0.0f }, { 0.0f, 0.0f }, { 10.0f, 10.0f }, 0.0f));

    CHECK(GizmoMath::PointInBox2D({ 0.0f, 4.0f }, { 0.0f, 0.0f }, { 10.0f, 2.0f }, 90.0f));
    CHECK_FALSE(GizmoMath::PointInBox2D({ 4.0f, 0.0f }, { 0.0f, 0.0f }, { 10.0f, 2.0f }, 90.0f));
}

TEST_CASE("GizmoMath: rotation ring radius stays visible")
{
    CHECK(GizmoMath::RotationRingRadiusPx(0.0f) == doctest::Approx(44.0f));
    CHECK(GizmoMath::RotationRingRadiusPx(10.0f) == doctest::Approx(44.0f));
    CHECK(GizmoMath::RotationRingRadiusPx(50.0f) == doctest::Approx(82.0f));
    CHECK(GizmoMath::RotationRingRadiusPx(1000.0f) == doctest::Approx(120.0f));
}

TEST_CASE("GizmoMath: rotation delta is signed and wraps")
{
    const float quarter_turn = GizmoMath::RotationDeltaDegrees({ 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.0f, 1.0f });
    CHECK(quarter_turn == doctest::Approx(90.0f));

    const Vector2 start{ std::cos(179.0f * DEG2RAD) * 10.0f, std::sin(179.0f * DEG2RAD) * 10.0f };
    const Vector2 current{ std::cos(-179.0f * DEG2RAD) * 10.0f, std::sin(-179.0f * DEG2RAD) * 10.0f };
    const float across_boundary = GizmoMath::RotationDeltaDegrees({ 0.0f, 0.0f }, start, current);
    CHECK(across_boundary == doctest::Approx(2.0f));
}

TEST_CASE("GizmoMath: 2D edge scaling anchors the opposite edge")
{
    GizmoMath::FBox2D start;
    start.m_Size = { 10.0f, 10.0f };

    const GizmoMath::FBox2D right = GizmoMath::ScaleBox2D(start, { 1.0f, 0.0f }, { 20.0f, 0.0f }, false, 0.1f);
    CHECK(right.m_Size.x == doctest::Approx(25.0f));
    CHECK(right.m_Size.y == doctest::Approx(10.0f));
    CHECK(right.m_Center.x == doctest::Approx(7.5f));
    CHECK(right.m_Center.y == doctest::Approx(0.0f));

    const GizmoMath::FBox2D left = GizmoMath::ScaleBox2D(start, { -1.0f, 0.0f }, { -20.0f, 0.0f }, false, 0.1f);
    CHECK(left.m_Size.x == doctest::Approx(25.0f));
    CHECK(left.m_Center.x == doctest::Approx(-7.5f));

    const GizmoMath::FBox2D top = GizmoMath::ScaleBox2D(start, { 0.0f, -1.0f }, { 0.0f, -20.0f }, false, 0.1f);
    CHECK(top.m_Size.y == doctest::Approx(25.0f));
    CHECK(top.m_Center.y == doctest::Approx(-7.5f));
}

TEST_CASE("GizmoMath: uniform 2D scaling keeps the opposite corner fixed")
{
    GizmoMath::FBox2D start;
    start.m_Size = { 10.0f, 10.0f };

    const GizmoMath::FBox2D scaled = GizmoMath::ScaleBox2D(start, { 1.0f, 1.0f }, { 20.0f, 20.0f }, true, 0.1f);
    CHECK(scaled.m_Size.x == doctest::Approx(scaled.m_Size.y));
    CHECK(scaled.m_Size.x == doctest::Approx(25.0f));
    CHECK(scaled.m_Center.x == doctest::Approx(7.5f));
    CHECK(scaled.m_Center.y == doctest::Approx(7.5f));
}

TEST_CASE("GizmoMath: 2D scaling respects rotation")
{
    GizmoMath::FBox2D start;
    start.m_Size = { 10.0f, 10.0f };
    start.m_Rotation = 90.0f;

    // The right edge points down the screen after a 90 degree rotation.
    const GizmoMath::FBox2D scaled = GizmoMath::ScaleBox2D(start, { 1.0f, 0.0f }, { 0.0f, 20.0f }, false, 0.1f);
    CHECK(scaled.m_Size.x == doctest::Approx(25.0f));
    CHECK(scaled.m_Center.x == doctest::Approx(0.0f));
    CHECK(scaled.m_Center.y == doctest::Approx(7.5f));
}

TEST_CASE("GizmoMath: scaling clamps to the minimum size")
{
    GizmoMath::FBox2D start;
    start.m_Size = { 10.0f, 10.0f };

    const GizmoMath::FBox2D collapsed = GizmoMath::ScaleBox2D(start, { 1.0f, 0.0f }, { -5.0f, 0.0f }, false, 0.5f);
    CHECK(collapsed.m_Size.x == doctest::Approx(0.5f));
}

TEST_CASE("GizmoMath: 3D axis and uniform scaling")
{
    GizmoMath::FBox3D start;
    start.m_Size = { 2.0f, 2.0f, 2.0f };

    const GizmoMath::FBox3D axis =
        GizmoMath::ScaleBox3D(start, { 1.0f, 0.0f, 0.0f }, { 10.0f, 0.0f, 0.0f }, false, 0.1f);
    CHECK(axis.m_Size.x == doctest::Approx(11.0f));
    CHECK(axis.m_Size.y == doctest::Approx(2.0f));
    CHECK(axis.m_Size.z == doctest::Approx(2.0f));
    CHECK(axis.m_Center.x == doctest::Approx(4.5f));

    const GizmoMath::FBox3D uniform =
        GizmoMath::ScaleBox3D(start, { 1.0f, 1.0f, 1.0f }, { 10.0f, 10.0f, 10.0f }, true, 0.1f);
    CHECK(uniform.m_Size.x == doctest::Approx(11.0f));
    CHECK(uniform.m_Size.y == doctest::Approx(11.0f));
    CHECK(uniform.m_Size.z == doctest::Approx(11.0f));
    CHECK(uniform.m_Center.x == doctest::Approx(4.5f));
    CHECK(uniform.m_Center.y == doctest::Approx(4.5f));
    CHECK(uniform.m_Center.z == doctest::Approx(4.5f));
}

TEST_CASE("GizmoMath: oriented box ray hits respect rotation")
{
    const Ray hit_ray{ { 0.0f, 0.0f, -5.0f }, { 0.0f, 0.0f, 1.0f } };
    const RayCollision hit =
        GizmoMath::RayOBBIntersect(hit_ray, { 0.0f, 0.0f, 0.0f }, { 2.0f, 1.0f, 1.0f }, { 0.0f, 0.0f, 0.0f });
    CHECK(hit.hit);
    CHECK(hit.distance == doctest::Approx(4.0f));

    // Rotating the long X axis onto Z makes the world X extent 1, so this ray
    // now misses even though it hit the unrotated box.
    const Ray miss_ray{ { 1.5f, 0.0f, -5.0f }, { 0.0f, 0.0f, 1.0f } };
    const RayCollision rotated =
        GizmoMath::RayOBBIntersect(miss_ray, { 0.0f, 0.0f, 0.0f }, { 2.0f, 1.0f, 1.0f }, { 0.0f, 90.0f, 0.0f });
    CHECK_FALSE(rotated.hit);
}
