#include "doctest/doctest.h"

#if defined(__linux__)
#include <cstdlib>
#include <raylib.h>

// Regression coverage for the GCC 13.3 loop-unswitching miscompile that made
// rlLoadTexture(NULL, ...) skip colour-buffer storage. LoadRenderTexture() then
// returned an incomplete FBO and the editor viewport stayed blank.
//
// The test needs a GL context, so it runs only when a display server exists.
// Release CI runs it under Xvfb against the packaged raylib.
TEST_CASE("Render textures allocate colour storage")
{
    if ((std::getenv("DISPLAY") == nullptr) && (std::getenv("WAYLAND_DISPLAY") == nullptr))
    {
        MESSAGE("Skipping render-texture test: no display server");
        return;
    }

    InitWindow(64, 64, "RayWaves render texture test");
    if (!IsWindowReady())
    {
        MESSAGE("Skipping render-texture test: raylib window could not be created");
        return;
    }

    RenderTexture2D target = LoadRenderTexture(16, 16);
    CHECK(target.id > 0);
    CHECK(target.texture.id > 0);

    if ((target.id > 0) && (target.texture.id > 0))
    {
        BeginTextureMode(target);
        ClearBackground(RAYWHITE);
        EndTextureMode();

        Image image = LoadImageFromTexture(target.texture);
        CHECK(image.data != nullptr);
        if (image.data != nullptr)
        {
            const Color pixel = GetImageColor(image, 8, 8);
            CHECK(pixel.r == 245);
            CHECK(pixel.g == 245);
            CHECK(pixel.b == 245);
            CHECK(pixel.a == 255);

            UnloadImage(image);
        }
    }

    UnloadRenderTexture(target);
    CloseWindow();
}
#endif
