#include "Camera2D.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>

namespace gf
{
    namespace
    {
        bool isFinite(Vec2 point)
        {
            return std::isfinite(point.x) && std::isfinite(point.y);
        }

        void validateCanvas(Vec2 size)
        {
            if (!isFinite(size) || size.x <= 0 || size.y <= 0)
                throw std::invalid_argument("Canvas dimensions must be finite and positive.");
        }
    }

    Viewport Viewport::fit(int width, int height)
    {
        return fit(width, height, DefaultCanvasSize);
    }

    Viewport Viewport::fit(int width, int height, Vec2 size)
    {
        validateCanvas(size);
        if (width <= 0 || height <= 0)
            return {0, 0, 0, 0, size};

        const auto scale = std::min(static_cast<double>(width) / size.x,
            static_cast<double>(height) / size.y);
        const auto w = static_cast<int>(std::clamp(std::round(size.x * scale), 1.0,
            static_cast<double>(width)));
        const auto h = static_cast<int>(std::clamp(std::round(size.y * scale), 1.0,
            static_cast<double>(height)));
        return {(width - w) / 2, (height - h) / 2, w, h, size};
    }

    std::optional<Vec2> Viewport::mapMouse(int px, int py) const
    {
        return mapCursor(px + 0.5, py + 0.5);
    }

    std::optional<Vec2> Viewport::mapCursor(double framebufferX, double framebufferY) const
    {
        const double localX = framebufferX - x;
        const double localY = framebufferY - y;
        if (!(localX >= 0 && localX < width && localY >= 0 && localY < height))
            return {};

        return Vec2{static_cast<float>(localX * canvasSize.x / width),
            static_cast<float>((1.0 - localY / height) * canvasSize.y)};
    }

    std::optional<Vec2> Viewport::mapWindowCursor(double windowX, double windowY, int windowWidth, int windowHeight,
        int framebufferWidth, int framebufferHeight) const
    {
        if (!(windowX >= 0 && windowX < windowWidth && windowY >= 0 && windowY < windowHeight)
            || framebufferWidth <= 0 || framebufferHeight <= 0)
            return {};
        return mapCursor(windowX * framebufferWidth / windowWidth, windowY * framebufferHeight / windowHeight);
    }

    Vec2 Viewport::canvasToFramebuffer(Vec2 point) const
    {
        if (width <= 0 || height <= 0)
            throw std::logic_error("Cannot map a point through an empty viewport.");

        return {static_cast<float>(x + static_cast<double>(point.x) * width / canvasSize.x),
            static_cast<float>(y + (1.0 - static_cast<double>(point.y) / canvasSize.y) * height)};
    }

    Camera2D::Camera2D(Vec2 canvasSize)
    {
        setCanvasSize(canvasSize);
        position_ = canvasSize * 0.5f;
    }

    void Camera2D::setPosition(Vec2 worldCenter)
    {
        if (!isFinite(worldCenter))
            throw std::invalid_argument("Camera position must be finite.");
        position_ = worldCenter;
    }

    void Camera2D::setRotation(float radians)
    {
        if (!std::isfinite(radians))
            throw std::invalid_argument("Camera rotation must be finite.");
        rotation_ = radians;
    }

    void Camera2D::setZoom(float zoom)
    {
        if (!std::isfinite(zoom) || zoom <= 0)
            throw std::invalid_argument("Camera zoom must be finite and positive.");
        zoom_ = zoom;
    }

    void Camera2D::setCanvasSize(Vec2 canvasSize)
    {
        validateCanvas(canvasSize);
        canvasSize_ = canvasSize;
    }

    Vec2 Camera2D::worldToScreen(Vec2 point) const
    {
        const auto angle = static_cast<double>(rotation_);
        const double cosine = std::cos(angle);
        const double sine = std::sin(angle);
        const double dx = static_cast<double>(point.x) - position_.x;
        const double dy = static_cast<double>(point.y) - position_.y;
        return {static_cast<float>((cosine * dx + sine * dy) * zoom_ + canvasSize_.x * 0.5),
            static_cast<float>((-sine * dx + cosine * dy) * zoom_ + canvasSize_.y * 0.5)};
    }

    Vec2 Camera2D::screenToWorld(Vec2 point) const
    {
        const auto angle = static_cast<double>(rotation_);
        const double cosine = std::cos(angle);
        const double sine = std::sin(angle);
        const double dx = (point.x - canvasSize_.x * 0.5) / zoom_;
        const double dy = (point.y - canvasSize_.y * 0.5) / zoom_;
        return {static_cast<float>(cosine * dx - sine * dy + position_.x),
            static_cast<float>(sine * dx + cosine * dy + position_.y)};
    }

    Mat4 Camera2D::viewMatrix() const
    {
        const auto angle = static_cast<double>(rotation_);
        const double cosine = std::cos(angle);
        const double sine = std::sin(angle);
        return {{
            static_cast<float>(cosine), static_cast<float>(-sine), 0, 0,
            static_cast<float>(sine), static_cast<float>(cosine), 0, 0,
            0, 0, 1, 0,
            static_cast<float>(-cosine * position_.x - sine * position_.y),
            static_cast<float>(sine * position_.x - cosine * position_.y), 0, 1
        }};
    }

    Mat4 Camera2D::projectionMatrix() const
    {
        return {{
            static_cast<float>(2.0 * zoom_ / canvasSize_.x), 0, 0, 0,
            0, static_cast<float>(2.0 * zoom_ / canvasSize_.y), 0, 0,
            0, 0, -1, 0,
            0, 0, 0, 1
        }};
    }

    Mat4 Camera2D::viewProjection() const
    {
        auto view = viewMatrix();
        const auto projection = projectionMatrix();
        // Multiplying by a diagonal projection scales each row of the view.
        for (std::size_t column = 0; column < 16; column += 4)
        {
            view.elements[column] *= projection.elements[0];
            view.elements[column + 1] *= projection.elements[5];
            view.elements[column + 2] *= projection.elements[10];
        }
        return view;
    }
}
