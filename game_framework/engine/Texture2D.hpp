#pragma once

#include "Math.hpp"
#include <filesystem>
#include <map>
#include <memory>
#include <utility>

namespace gf
{
    class Renderer;

    class Texture2D
    {
    public:
        Texture2D() = default;
        explicit operator bool() const noexcept;
        int width() const noexcept;
        int height() const noexcept;
        bool operator==(const Texture2D&) const = default;

    private:
        friend class Renderer;
        friend class AssetManager;
        struct Resource;
        std::shared_ptr<Resource> resource_;
    };

    using Texture = Texture2D;

    class TextureAtlas
    {
    public:
        explicit TextureAtlas(Texture2D texture = {}) : texture_(std::move(texture)) {}
        const Texture2D& texture() const { return texture_; }
        // Pixel rectangle with a top-left origin, like the source image.
        UV region(int x, int y, int width, int height) const;

    private:
        Texture2D texture_;
    };

    class AssetManager
    {
    public:
        AssetManager(const AssetManager&) = delete;
        AssetManager& operator=(const AssetManager&) = delete;
        // Relative paths are resolved against the working directory.
        Texture2D loadTexture(const std::filesystem::path& path);

    private:
        friend class Renderer;
        explicit AssetManager(Renderer& renderer) : renderer_(renderer) {}
        Renderer& renderer_;
        std::map<std::filesystem::path, std::weak_ptr<Texture2D::Resource>> textures_;
    };
}
