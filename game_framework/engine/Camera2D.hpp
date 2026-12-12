#pragma once

#include "Math.hpp"
#include <array>
#include <optional>

namespace gf
{
    inline constexpr int CanvasWidth = 960;
    inline constexpr int CanvasHeight = 540;
    inline constexpr Vec2 DefaultCanvasSize{CanvasWidth, CanvasHeight};

    struct Mat4
    {
        // The four columns are consecutive, as expected by OpenGL.
        std::array<float, 16> elements{};

        const float* data() const { return elements.data(); }
    };

    struct Viewport
    {
        // Rectangle in framebuffer pixels, with a top-left origin.
        int x{}, y{}, width{}, height{};
        Vec2 canvasSize{DefaultCanvasSize};

        static Viewport fit(int width, int height);
        static Viewport fit(int width, int height, Vec2 canvasSize);

        // mapMouse samples the center of a discrete framebuffer pixel.
        // Both input conversions omit points outside the fitted viewport.
        std::optional<Vec2> mapMouse(int x, int y) const;
        std::optional<Vec2> mapCursor(double framebufferX, double framebufferY) const;
        std::optional<Vec2> mapWindowCursor(double windowX, double windowY, int windowWidth, int windowHeight,
            int framebufferWidth, int framebufferHeight) const;
        Vec2 canvasToFramebuffer(Vec2 point) const;
    };

    class Camera2D
    {
    public:
        Camera2D() = default;
        explicit Camera2D(Vec2 canvasSize);

        Vec2 position() const { return position_; }
        float rotation() const { return rotation_; }
        float zoom() const { return zoom_; }
        Vec2 canvasSize() const { return canvasSize_; }

        void setPosition(Vec2 worldCenter);
        // Positive angles turn the camera counterclockwise in world space.
        void setRotation(float radians);
        void setZoom(float zoom);
        void setCanvasSize(Vec2 canvasSize);

        // Screen points use logical canvas units with origin at the bottom left.
        Vec2 worldToScreen(Vec2 point) const;
        Vec2 screenToWorld(Vec2 point) const;
        Mat4 viewMatrix() const;
        Mat4 projectionMatrix() const;
        Mat4 viewProjection() const;

    private:
        Vec2 position_{CanvasWidth * 0.5f, CanvasHeight * 0.5f};
        Vec2 canvasSize_{DefaultCanvasSize};
        float rotation_{};
        float zoom_{1};
    };
}
