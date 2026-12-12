#pragma once

#include "Camera2D.hpp"
#include "World.hpp"
#include <array>
#include <filesystem>
#include <memory>
#include <span>
#include <string_view>

struct GLFWwindow;

namespace gf
{
    class Application;

    enum class VertexUpload { Replace, OrphanAndUpdate };

    struct RenderStats
    {
        std::size_t drawCalls{}, quads{}, textureBinds{}, uploadedBytes{};
        double uploadCpuMs{};
    };

    class Renderer
    {
    public:
        ~Renderer();
        Renderer(const Renderer&) = delete;
        Renderer& operator=(const Renderer&) = delete;

        // Texture rows are supplied top to bottom in RGBA8 format.
        Texture createTexture(int width, int height, std::span<const std::uint8_t> rgba);
        Texture loadTexture(const std::filesystem::path& path);
        AssetManager& assets() { return assets_; }
        RenderStats stats() const;
        void setVertexUpload(VertexUpload method);

        void begin(int width, int height, Vec2 canvasSize = DefaultCanvasSize);
        void present();
        void setCamera(const Camera2D& camera);
        void resetCamera();
        void quad(Rect rect, Color color, const Texture& texture = {}, UV uv = {}, bool flipX = false);
        void gradient(Rect rect, Color bottom, Color top);
        void line(Vec2 from, Vec2 to, float thickness, Color color);
        void outline(Rect rect, float thickness, Color color);
        void text(Vec2 topLeft, std::string_view value, float scale, Color color);
        void drawWorld(const World& world, Vec2 camera, float alpha, bool debug = false);

        // The logical canvas uses a bottom-left origin. Framebuffer pixels use a top-left origin.
        std::array<std::uint8_t, 4> readPixel(Vec2 point);
        std::array<std::uint8_t, 4> readFramebufferPixel(int x, int y);
        const char* driver() const;
        const char* version() const;

    private:
        friend class Application;
        explicit Renderer(GLFWwindow* window);

        struct State;
        std::unique_ptr<State> state_;
        AssetManager assets_;
    };
}
