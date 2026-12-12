#include "Renderer.hpp"
#ifdef _WIN32
#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#endif
#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace gf
{
    namespace
    {
        struct Vertex
        {
            Vec2 point;
            Vec2 uv;
            Color color;
            GLuint textureSlot;
        };

        constexpr std::size_t MaxQuads = 2048;
        constexpr std::size_t TextureSlots = 8;
        constexpr std::array<GLushort, 6> QuadIndices{0, 1, 2, 0, 2, 3};
        static_assert(MaxQuads * 4 - 1 <= std::numeric_limits<GLushort>::max());

        struct Glyph
        {
            char character;
            unsigned rows[7];
        };

        constexpr Glyph Glyphs[] = {
            {'0',{14,17,19,21,25,17,14}}, {'1',{4,12,4,4,4,4,14}}, {'2',{14,17,1,2,4,8,31}},
            {'3',{30,1,1,14,1,1,30}}, {'4',{2,6,10,18,31,2,2}}, {'5',{31,16,16,30,1,1,30}},
            {'6',{14,16,16,30,17,17,14}}, {'7',{31,1,2,4,8,8,8}}, {'8',{14,17,17,14,17,17,14}},
            {'9',{14,17,17,15,1,1,14}}, {'A',{14,17,17,31,17,17,17}}, {'B',{30,17,17,30,17,17,30}},
            {'C',{14,17,16,16,16,17,14}}, {'D',{30,17,17,17,17,17,30}}, {'E',{31,16,16,30,16,16,31}},
            {'F',{31,16,16,30,16,16,16}}, {'G',{14,17,16,23,17,17,15}}, {'H',{17,17,17,31,17,17,17}},
            {'I',{14,4,4,4,4,4,14}}, {'J',{7,2,2,2,18,18,12}}, {'K',{17,18,20,24,20,18,17}},
            {'L',{16,16,16,16,16,16,31}}, {'M',{17,27,21,21,17,17,17}}, {'N',{17,25,21,19,17,17,17}},
            {'O',{14,17,17,17,17,17,14}}, {'P',{30,17,17,30,16,16,16}}, {'Q',{14,17,17,17,21,18,13}},
            {'R',{30,17,17,30,20,18,17}}, {'S',{15,16,16,14,1,1,30}}, {'T',{31,4,4,4,4,4,4}},
            {'U',{17,17,17,17,17,17,14}}, {'V',{17,17,17,17,17,10,4}}, {'W',{17,17,17,21,21,21,10}},
            {'X',{17,17,10,4,10,17,17}}, {'Y',{17,17,10,4,4,4,4}}, {'Z',{31,1,2,4,8,16,31}},
            {'/',{1,1,2,4,8,16,16}}, {'-',{0,0,0,31,0,0,0}}, {'+',{0,4,4,31,4,4,0}},
            {'.',{0,0,0,0,0,12,12}}, {':',{0,12,12,0,12,12,0}}, {'!',{4,4,4,4,4,0,4}},
            {'?',{14,17,1,2,4,0,4}}, {'[',{14,8,8,8,8,8,14}}, {']',{14,2,2,2,2,2,14}}
        };
        constexpr int FontWidth = 96, FontHeight = 48;

        const char* VertexSource = R"(#version 330 core
layout(location=0) in vec2 point;
layout(location=1) in vec2 uv;
layout(location=2) in vec4 tint;
layout(location=3) in uint textureSlot;
uniform mat4 viewProjection;
out vec2 texCoord;
out vec4 color;
flat out uint imageIndex;
void main() {
    gl_Position = viewProjection * vec4(point, 0.0, 1.0);
    texCoord = uv;
    color = tint;
    imageIndex = textureSlot;
})";
        std::string fragmentSource()
        {
            std::string source = R"(#version 330 core
in vec2 texCoord;
in vec4 color;
flat in uint imageIndex;
out vec4 pixel;
)";
            source += "uniform sampler2D images[" + std::to_string(TextureSlots) + "];\n";
            source += R"(
void main() {
    vec2 dx = dFdx(texCoord);
    vec2 dy = dFdy(texCoord);
    vec4 texel = vec4(1.0);
    switch (imageIndex) {
)";
            // GLSL 3.30 requires constant sampler indices, even in a sampler array.
            for (std::size_t i = 0; i < TextureSlots; ++i)
            {
                const auto index = std::to_string(i);
                source += "case " + index + "u: texel = textureGrad(images[" + index + "], texCoord, dx, dy); break;\n";
            }
            return source + "}\n pixel = color * texel;\n}\n";
        }

        struct TextureRegistry
        {
            std::map<GLuint, bool> ids;

            void collect()
            {
                for (auto it = ids.begin(); it != ids.end();)
                {
                    if (it->second)
                    {
                        glDeleteTextures(1, &it->first);
                        it = ids.erase(it);
                    }
                    else
                        ++it;
                }
            }

            void destroyAll()
            {
                for (const auto& item : ids)
                    glDeleteTextures(1, &item.first);
            }
        };
    }

    struct Texture2D::Resource
    {
        std::weak_ptr<TextureRegistry> owner;
        GLuint id{};
        int width{}, height{};

        ~Resource()
        {
            // Handles may outlive the renderer. Only the renderer's thread calls GL.
            if (const auto registry = owner.lock())
                registry->ids.find(id)->second = true;
        }
    };

    Texture2D::operator bool() const noexcept { return resource_ && !resource_->owner.expired(); }
    int Texture2D::width() const noexcept { return *this ? resource_->width : 0; }
    int Texture2D::height() const noexcept { return *this ? resource_->height : 0; }

    UV TextureAtlas::region(int x, int y, int width, int height) const
    {
        const int atlasWidth = texture_.width(), atlasHeight = texture_.height();
        if (x < 0 || y < 0 || width <= 0 || height <= 0
            || x > atlasWidth - width || y > atlasHeight - height)
            throw std::invalid_argument("Texture atlas region is out of bounds.");
        return {static_cast<float>(x) / atlasWidth, static_cast<float>(y) / atlasHeight,
            static_cast<float>(x + width) / atlasWidth, static_cast<float>(y + height) / atlasHeight};
    }

    Texture2D AssetManager::loadTexture(const std::filesystem::path& path)
    {
        const auto key = std::filesystem::weakly_canonical(path);
        std::erase_if(textures_, [](const auto& item) { return item.second.expired(); });
        if (const auto it = textures_.find(key); it != textures_.end())
        {
            Texture2D cached;
            cached.resource_ = it->second.lock();
            return cached;
        }
        auto texture = renderer_.loadTexture(key);
        textures_.emplace(key, texture.resource_);
        return texture;
    }

    struct Renderer::State
    {
        GLFWwindow* window{};
        GLuint program{}, vao{}, vbo{}, ebo{};
        std::shared_ptr<TextureRegistry> registry = std::make_shared<TextureRegistry>();
        Texture white, font;
        std::array<Texture, TextureSlots> textures;
        std::size_t textureCount{};
        RenderStats stats;
        VertexUpload upload{VertexUpload::Replace};
        GLint cameraUniform{-1};
        Viewport viewport;
        Vec2 baseCanvas{DefaultCanvasSize};
        int framebufferWidth{}, framebufferHeight{};
        std::string driver, version;
        std::vector<Vertex> vertices;
        std::vector<const Object*> renderList;

        ~State()
        {
            if (!window || glfwGetCurrentContext() != window)
                return;
            registry->destroyAll();
            if (ebo) glDeleteBuffers(1, &ebo);
            if (vbo) glDeleteBuffers(1, &vbo);
            if (vao) glDeleteVertexArrays(1, &vao);
            if (program)
            {
                glUseProgram(0);
                glDeleteProgram(program);
            }
        }

        void initialize(GLFWwindow* handle)
        {
            if (!handle || glfwGetCurrentContext() != handle)
                throw std::runtime_error("A current GLFW context is required to initialize the renderer.");
            if (!gladLoadGL(glfwGetProcAddress) || !GLAD_GL_VERSION_3_3)
                throw std::runtime_error("GLAD could not load the required OpenGL 3.3 Core functions.");
            window = handle;
            const auto* renderer = glGetString(GL_RENDERER);
            driver = renderer ? reinterpret_cast<const char*>(renderer) : "Unknown renderer";
            const auto* contextVersion = glGetString(GL_VERSION);
            version = contextVersion ? reinterpret_cast<const char*>(contextVersion) : "Unknown version";

            program = glCreateProgram();
            if (!program)
                throw std::runtime_error("OpenGL could not create a shader program.");
            const auto fragment = fragmentSource();
            for (const auto& [type, source] : { std::pair{GL_VERTEX_SHADER, VertexSource},
                std::pair{GL_FRAGMENT_SHADER, fragment.c_str()} })
            {
                const auto shader = glCreateShader(type);
                if (!shader)
                    throw std::runtime_error("OpenGL could not create a shader.");
                glShaderSource(shader, 1, &source, nullptr);
                glCompileShader(shader);
                GLint compiled = 0;
                glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
                if (!compiled)
                {
                    GLint length = 0;
                    glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
                    std::string log(std::max(1, length), '\0');
                    glGetShaderInfoLog(shader, length, nullptr, log.data());
                    glDeleteShader(shader);
                    throw std::runtime_error("GLSL compilation failed: " + log);
                }
                glAttachShader(program, shader);
                glDeleteShader(shader);
            }

            glLinkProgram(program);
            GLint linked = 0;
            glGetProgramiv(program, GL_LINK_STATUS, &linked);
            if (!linked)
            {
                GLint length = 0;
                glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
                std::string log(std::max(1, length), '\0');
                glGetProgramInfoLog(program, length, nullptr, log.data());
                throw std::runtime_error("GLSL linking failed: " + log);
            }
            glUseProgram(program);
            cameraUniform = glGetUniformLocation(program, "viewProjection");
            const auto images = glGetUniformLocation(program, "images[0]");
            if (cameraUniform == -1 || images == -1)
                throw std::runtime_error("OpenGL could not locate the 2D renderer uniforms.");
            std::array<GLint, TextureSlots> units{};
            for (std::size_t i = 0; i < units.size(); ++i)
                units[i] = static_cast<GLint>(i);
            glUniform1iv(images, static_cast<GLsizei>(units.size()), units.data());

            glGenVertexArrays(1, &vao);
            glBindVertexArray(vao);
            glGenBuffers(1, &vbo);
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            glGenBuffers(1, &ebo);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
            std::array<GLushort, MaxQuads * QuadIndices.size()> indices{};
            for (std::size_t quad = 0; quad < MaxQuads; ++quad)
            {
                for (std::size_t i = 0; i < QuadIndices.size(); ++i)
                    indices[quad * QuadIndices.size() + i] = static_cast<GLushort>(quad * 4 + QuadIndices[i]);
            }
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(indices)),
                indices.data(), GL_STATIC_DRAW);
            glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
            glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                reinterpret_cast<const void*>(offsetof(Vertex, uv)));
            glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                reinterpret_cast<const void*>(offsetof(Vertex, color)));
            glVertexAttribIPointer(3, 1, GL_UNSIGNED_INT, sizeof(Vertex),
                reinterpret_cast<const void*>(offsetof(Vertex, textureSlot)));
            for (GLuint attribute = 0; attribute < 4; ++attribute)
                glEnableVertexAttribArray(attribute);

            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            if (glGetError() != GL_NO_ERROR)
                throw std::runtime_error("OpenGL could not initialize the 2D renderer state.");
            vertices.reserve(MaxQuads * 4);
        }

        void flush()
        {
            if (vertices.empty())
                return;
            for (std::size_t i = 0; i < textureCount; ++i)
            {
                glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(i));
                glBindTexture(GL_TEXTURE_2D, textures[i].resource_->id);
            }
            glActiveTexture(GL_TEXTURE0);
            const auto size = static_cast<GLsizeiptr>(vertices.size() * sizeof(Vertex));
            const auto start = std::chrono::steady_clock::now();
            if (upload == VertexUpload::Replace)
                glBufferData(GL_ARRAY_BUFFER, size, vertices.data(), GL_STREAM_DRAW);
            else
            {
                glBufferData(GL_ARRAY_BUFFER, MaxQuads * 4 * sizeof(Vertex), nullptr, GL_STREAM_DRAW);
                glBufferSubData(GL_ARRAY_BUFFER, 0, size, vertices.data());
            }
            stats.uploadCpuMs += std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - start).count();
            const auto quads = vertices.size() / 4;
            const auto count = static_cast<GLsizei>(quads * QuadIndices.size());
            glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_SHORT, nullptr);
            ++stats.drawCalls;
            stats.quads += quads;
            stats.uploadedBytes += static_cast<std::size_t>(size);
            stats.textureBinds += textureCount;
            vertices.clear();
            for (std::size_t i = 0; i < textureCount; ++i)
                textures[i] = {};
            textureCount = 0;
        }

        void emit(const std::array<Vec2, 4>& points, Color bottom, Color top, const Texture& texture, UV uv)
        {
            const auto& image = texture.resource_ ? texture : white;
            const auto& owner = image.resource_->owner;
            if (owner.owner_before(registry) || registry.owner_before(owner))
                throw std::invalid_argument("Texture does not belong to this renderer.");
            if (vertices.size() == MaxQuads * 4)
                flush();
            const auto end = textures.begin() + textureCount;
            auto slot = static_cast<std::size_t>(std::find(textures.begin(), end, image) - textures.begin());
            if (slot == textureCount)
            {
                if (textureCount == TextureSlots)
                {
                    flush();
                    slot = 0;
                }
                textures[textureCount++] = image;
            }
            const Vec2 coords[] = { {uv.left, uv.bottom}, {uv.right, uv.bottom},
                {uv.right, uv.top}, {uv.left, uv.top} };
            for (std::size_t i = 0; i < points.size(); ++i)
                vertices.push_back({points[i], coords[i], i < 2 ? bottom : top, static_cast<GLuint>(slot)});
        }
    };

    Renderer::Renderer(GLFWwindow* window) : state_(std::make_unique<State>()), assets_(*this)
    {
        state_->initialize(window);
        constexpr std::array<std::uint8_t, 4> white{ 255, 255, 255, 255 };
        state_->white = createTexture(1, 1, white);
        std::array<std::uint8_t, FontWidth * FontHeight * 4> pixels{};
        for (const auto& glyph : Glyphs)
        {
            const int index = glyph.character - 32;
            for (int row = 0; row < 7; ++row)
            {
                for (int column = 0; column < 5; ++column)
                {
                    if ((glyph.rows[row] & (16u >> column)) == 0)
                        continue;
                    const int x = (index % 16) * 6 + column;
                    const int y = (index / 16) * 8 + row;
                    std::fill_n(pixels.data() + (y * FontWidth + x) * 4, 4, std::uint8_t{255});
                }
            }
        }
        state_->font = createTexture(FontWidth, FontHeight, pixels);
    }

    Renderer::~Renderer() = default;

    Texture Renderer::createTexture(int width, int height, std::span<const std::uint8_t> rgba)
    {
        GLint maximum = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maximum);
        if (width <= 0 || height <= 0 || width > maximum || height > maximum
            || rgba.size() != static_cast<std::size_t>(width) * height * 4)
            throw std::invalid_argument("Invalid RGBA texture dimensions or data size.");
        Texture result;
        result.resource_ = std::make_shared<Texture2D::Resource>();
        GLuint texture = 0;
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        if (!texture || glGetError() != GL_NO_ERROR)
        {
            glDeleteTextures(1, &texture);
            throw std::runtime_error("OpenGL texture upload failed.");
        }
        try
        {
            state_->registry->ids.emplace(texture, false);
        }
        catch (...)
        {
            glDeleteTextures(1, &texture);
            throw;
        }
        result.resource_->id = texture;
        result.resource_->width = width;
        result.resource_->height = height;
        result.resource_->owner = state_->registry;
        return result;
    }

    Texture Renderer::loadTexture(const std::filesystem::path& path)
    {
#ifdef _WIN32
        using Microsoft::WRL::ComPtr;
        const HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(apartment) && apartment != RPC_E_CHANGED_MODE)
            throw std::runtime_error("COM initialization failed while loading a texture.");
        struct ComScope
        {
            bool owns;
            ~ComScope() { if (owns) CoUninitialize(); }
        } scope{ SUCCEEDED(apartment) };
        const auto check = [](HRESULT result)
        {
            if (FAILED(result)) throw std::runtime_error("WIC could not decode the texture.");
        };
        ComPtr<IWICImagingFactory> factory;
        check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&factory)));
        ComPtr<IWICBitmapDecoder> decoder;
        check(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
            WICDecodeMetadataCacheOnDemand, &decoder));
        ComPtr<IWICBitmapFrameDecode> frame;
        check(decoder->GetFrame(0, &frame));
        ComPtr<IWICFormatConverter> converter;
        check(factory->CreateFormatConverter(&converter));
        check(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA,
            WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
        UINT width = 0, height = 0;
        check(converter->GetSize(&width, &height));
        GLint maximum = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maximum);
        const auto size = static_cast<std::uint64_t>(width) * height * 4;
        if (!width || !height || width > static_cast<UINT>(maximum) || height > static_cast<UINT>(maximum)
            || size > std::numeric_limits<UINT>::max())
            throw std::runtime_error("Decoded texture dimensions exceed the limits of the renderer.");
        std::vector<std::uint8_t> rgba(static_cast<std::size_t>(size));
        check(converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(size), rgba.data()));
        return createTexture(static_cast<int>(width), static_cast<int>(height), rgba);
#else
        (void)path;
        throw std::runtime_error("File-based texture loading currently requires Windows Imaging Component.");
#endif
    }

    RenderStats Renderer::stats() const { return state_->stats; }

    void Renderer::setVertexUpload(VertexUpload method)
    {
        state_->flush();
        state_->upload = method;
    }

    void Renderer::begin(int width, int height, Vec2 canvasSize)
    {
        auto& s = *state_;
        const Camera2D screen(canvasSize);
        s.flush();
        s.registry->collect();
        s.stats = {};
        s.baseCanvas = canvasSize;
        s.framebufferWidth = std::max(0, width);
        s.framebufferHeight = std::max(0, height);
        setCamera(screen);
        glDisable(GL_SCISSOR_TEST);
        glClearColor(0.013f, 0.018f, 0.032f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT);
    }

    void Renderer::setCamera(const Camera2D& camera)
    {
        auto& s = *state_;
        s.flush();
        s.viewport = Viewport::fit(s.framebufferWidth, s.framebufferHeight, camera.canvasSize());
        const auto& view = s.viewport;
        glViewport(view.x, s.framebufferHeight - view.y - view.height, view.width, view.height);
        const auto matrix = camera.viewProjection();
        glUniformMatrix4fv(s.cameraUniform, 1, GL_FALSE, matrix.data());
    }

    void Renderer::resetCamera()
    {
        setCamera(Camera2D(state_->baseCanvas));
    }

    void Renderer::present()
    {
        state_->flush();
        glfwSwapBuffers(state_->window);
    }

    void Renderer::quad(Rect r, Color color, const Texture& texture, UV uv, bool flipX)
    {
        if (flipX) std::swap(uv.left, uv.right);
        state_->emit({ Vec2{r.x,r.y}, Vec2{r.right(),r.y}, Vec2{r.right(),r.top()}, Vec2{r.x,r.top()} },
            color, color, texture, uv);
    }

    void Renderer::gradient(Rect r, Color bottom, Color top)
    {
        state_->emit({ Vec2{r.x,r.y}, Vec2{r.right(),r.y}, Vec2{r.right(),r.top()}, Vec2{r.x,r.top()} },
            bottom, top, state_->white, {});
    }

    void Renderer::line(Vec2 from, Vec2 to, float thickness, Color color)
    {
        const auto delta = to - from;
        const float length = std::hypot(delta.x, delta.y);
        if (length == 0) return;
        const Vec2 normal = Vec2{-delta.y, delta.x} * (thickness * 0.5f / length);
        state_->emit({ from - normal, to - normal, to + normal, from + normal },
            color, color, state_->white, {});
    }

    void Renderer::outline(Rect r, float thickness, Color color)
    {
        quad({r.x, r.y, r.w, thickness}, color);
        quad({r.x, r.top() - thickness, r.w, thickness}, color);
        quad({r.x, r.y + thickness, thickness, r.h - thickness * 2}, color);
        quad({r.right() - thickness, r.y + thickness, thickness, r.h - thickness * 2}, color);
    }

    void Renderer::text(Vec2 at, std::string_view value, float scale, Color color)
    {
        const float origin = at.x;
        for (unsigned char c : value)
        {
            if (c == '\n') { at.x = origin; at.y -= 9 * scale; continue; }
            if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
            if (c != ' ')
            {
                const int index = c >= 32 && c < 128 ? c - 32 : '?' - 32;
                const float x = static_cast<float>((index % 16) * 6);
                const float y = static_cast<float>((index / 16) * 8);
                quad({at.x, at.y - 7 * scale, 5 * scale, 7 * scale}, color, state_->font,
                    {x / FontWidth, y / FontHeight, (x + 5) / FontWidth, (y + 7) / FontHeight});
            }
            at.x += 6 * scale;
        }
    }

    void Renderer::drawWorld(const World& world, Vec2 camera, float alpha, bool debug)
    {
        auto& list = state_->renderList;
        list.clear();
        for (const auto& [id, object] : world.objects())
            if (object.sprite) list.push_back(&object);
        std::stable_sort(list.begin(), list.end(), [](const Object* lhs, const Object* rhs)
            { return lhs->sprite->layer < rhs->sprite->layer; });
        for (const auto* object : list)
        {
            const auto& sprite = *object->sprite;
            auto points = object->transform.corners(sprite.area, alpha);
            for (auto& point : points)
                point = point - camera;
            auto uv = sprite.uv;
            if (sprite.flipX) std::swap(uv.left, uv.right);
            state_->emit(points, sprite.color, sprite.color, sprite.texture, uv);
        }
        if (debug)
        {
            for (const auto& [id, object] : world.objects())
            {
                if (object.body)
                    outline(object.body->area.offset(object.transform.position - camera), 1,
                        object.body->type == BodyType::Static ? Color::hex(0x5CF7B0) : Color::hex(0xFF7078));
            }
        }
    }

    std::array<std::uint8_t, 4> Renderer::readPixel(Vec2 point)
    {
        const auto& s = *state_;
        const auto& view = s.viewport;
        if (!(point.x >= 0 && point.x < view.canvasSize.x && point.y >= 0 && point.y < view.canvasSize.y))
            return {};
        const auto x = static_cast<int>(static_cast<double>(point.x) / view.canvasSize.x * view.width);
        const auto y = static_cast<int>(static_cast<double>(point.y) / view.canvasSize.y * view.height);
        return readFramebufferPixel(view.x + x, view.y + view.height - y - 1);
    }

    std::array<std::uint8_t, 4> Renderer::readFramebufferPixel(int x, int y)
    {
        auto& s = *state_;
        if (x < 0 || x >= s.framebufferWidth || y < 0 || y >= s.framebufferHeight)
            return {};
        s.flush();
        std::array<std::uint8_t, 4> pixel{};
        glReadPixels(x, s.framebufferHeight - y - 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel.data());
        return pixel;
    }

    const char* Renderer::driver() const { return state_->driver.c_str(); }
    const char* Renderer::version() const { return state_->version.c_str(); }
}
