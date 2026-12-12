#include "RendererChecks.hpp"
#include "../demo/Demo.hpp"
#include "../engine/Camera2D.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace checks
{
    namespace
    {
        using namespace gf;
        constexpr Vec2 Center{CanvasWidth / 2.f, CanvasHeight / 2.f};

        void expect(bool result, const char* message)
        {
            if (!result) throw std::runtime_error(message);
        }

        bool near(Vec2 a, Vec2 b)
        {
            return std::hypot(a.x - b.x, a.y - b.y) < 0.002f;
        }

        bool rgb(const std::array<std::uint8_t, 4>& pixel, int r, int g, int b)
        {
            return std::abs(pixel[0] - r) <= 2 && std::abs(pixel[1] - g) <= 2 && std::abs(pixel[2] - b) <= 2;
        }

        Vec2 transform(const Mat4& matrix, Vec2 p)
        {
            const auto& m = matrix.elements;
            return {m[0] * p.x + m[4] * p.y + m[12], m[1] * p.x + m[5] * p.y + m[13]};
        }

        void checkGeometry(Renderer& renderer, int width, int height)
        {
            renderer.begin(width, height);
            // Four differently colored texels verify the geometry and UVs of both triangles.
            constexpr std::array<std::uint8_t, 16> pixels{
                255, 0, 0, 255, 0, 255, 0, 255,
                0, 0, 255, 255, 255, 255, 0, 255
            };
            const auto atlas = renderer.createTexture(2, 2, pixels);
            renderer.quad({10, 10, 80, 80}, {}, atlas);
            renderer.quad({110, 10, 80, 80}, {}, atlas, {}, true);
            expect(rgb(renderer.readPixel({30, 70}), 255, 0, 0)
                && rgb(renderer.readPixel({70, 70}), 0, 255, 0)
                && rgb(renderer.readPixel({30, 30}), 0, 0, 255)
                && rgb(renderer.readPixel({70, 30}), 255, 255, 0)
                && rgb(renderer.readPixel({130, 70}), 0, 255, 0)
                && rgb(renderer.readPixel({170, 30}), 0, 0, 255),
                "Indexed textured geometry had missing coverage or incorrect UVs.");

            renderer.begin(width, height);
            renderer.quad({20, 20, 40, 40}, Color::hex(0xFF0000));
            for (int i = 0; i < 3000; ++i)
                renderer.quad({-40, -40, 10, 10}, {});
            renderer.quad({140, 20, 40, 40}, Color::hex(0x0000FF));
            expect(rgb(renderer.readPixel({40, 40}), 255, 0, 0)
                && rgb(renderer.readPixel({160, 40}), 0, 0, 255),
                "The indexed batch dropped vertices at capacity.");
        }

        void checkAlpha(Renderer& renderer, int width, int height)
        {
            renderer.begin(width, height);
            constexpr std::array<std::uint8_t, 4> green{0, 255, 0, 128};
            const auto texture = renderer.createTexture(1, 1, green);
            const Rect area{20, 20, 80, 80};
            World world;
            // The opaque sprite sorts first. Equal-layer sprites retain their submission order.
            world.create({}, Sprite{area, Color::hex(0x0000FF, 0.5f), {}, {}, 2});
            world.create({}, Sprite{area, {}, texture, {}, 2});
            world.create({}, Sprite{area, Color::hex(0xFF0000), {}, {}, 1});
            renderer.drawWorld(world, {}, 1);
            expect(rgb(renderer.readPixel({60, 60}), 63, 128, 64),
                "Alpha blending changed across texture batches or equal layers.");
            expect(renderer.stats().drawCalls == 1 && renderer.stats().quads == 3
                && renderer.stats().textureBinds == 2, "Two textures did not share one ordered draw.");
        }

        void checkTextureSlots(Renderer& renderer, int width, int height)
        {
            renderer.begin(width, height);
            for (int i = 0; i < 9; ++i)
            {
                const std::array<std::uint8_t, 4> pixel{static_cast<std::uint8_t>(20 * i), 110, 75, 255};
                const auto texture = renderer.createTexture(1, 1, pixel);
                renderer.quad({20 + 30.f * i, 20, 20, 20}, {}, texture);
                if (i == 8)
                    renderer.quad({20, 20, 20, 20}, Color::hex(0xFFFFFF, 0.5f), texture);
                // Only the pending batch keeps the texture alive after this scope.
            }
            expect(rgb(renderer.readPixel({30, 30}), 80, 110, 75),
                "The translucent overlay lost submission order across batches.");
            for (int i = 1; i < 9; ++i)
                expect(rgb(renderer.readPixel({30 + 30.f * i, 30}), 20 * i, 110, 75),
                    "Texture slot overflow changed a sprite or lost its texture.");
            const auto stats = renderer.stats();
            expect(stats.drawCalls == 2 && stats.quads == 10 && stats.textureBinds == 9
                && stats.uploadedBytes > 0, "Batch counters did not account for texture slot overflow.");
        }

        void checkAssets(Renderer& renderer, int width, int height)
        {
#ifdef _WIN32
            // A 1x1 24-bit BMP with one red texel and a padding byte.
            constexpr std::array<unsigned char, 58> bmp{
                'B','M',58,0,0,0,0,0,0,0,54,0,0,0,
                40,0,0,0,1,0,0,0,1,0,0,0,1,0,24,0,
                0,0,0,0,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
                0,0,255,0
            };
            const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
            const auto path = std::filesystem::temp_directory_path()
                / ("gf-atlas-test-" + std::to_string(tick) + ".bmp");
            struct Fixture
            {
                std::filesystem::path path;
                ~Fixture() { std::error_code error; std::filesystem::remove(path, error); }
            } fixture{path};
            {
                std::ofstream out(path, std::ios::binary);
                out.write(reinterpret_cast<const char*>(bmp.data()), bmp.size());
                out.close();
                expect(out.good(), "Could not write the texture cache fixture.");
            }
            const auto texture = renderer.assets().loadTexture(path);
            const auto same = renderer.assets().loadTexture(path.parent_path() / "." / path.filename());
            expect(texture == same && texture.width() == 1 && texture.height() == 1,
                "The texture cache did not reuse the canonical path.");
            const TextureAtlas atlas(texture);
            renderer.begin(width, height);
            renderer.quad({5, 5, 60, 60}, {}, atlas.texture(), atlas.region(0, 0, 1, 1));
            expect(rgb(renderer.readPixel({30, 30}), 255, 0, 0), "Atlas region did not render the decoded texel.");
            try
            {
                atlas.region(1, 0, 1, 1);
                throw std::runtime_error("Atlas accepted an out-of-bounds region.");
            }
            catch (const std::invalid_argument&) {}
#else
            (void)renderer;
            (void)width;
            (void)height;
#endif
        }

        void checkSpriteTransform(Renderer& renderer, int width, int height)
        {
            renderer.begin(width, height);
            World world;
            const auto id = world.create({120, 120}, Sprite{{0, 0, 20, 10}, Color::hex(0xDB7022)});
            auto& pose = world.at(id).transform;
            pose.pivot = {10, 0};
            world.beginStep();
            pose.rotation = std::numbers::pi_v<float> / 2;
            pose.scale = {3, 1};
            pose.position = {140, 120};
            const auto halfway = pose.corners({0, 0, 20, 10}, 0.5f);
            expect(near(halfway[0], {125.85786f, 105.85786f}), "Sprite interpolation lost a transform channel.");
            renderer.drawWorld(world, {}, 1);
            expect(rgb(renderer.readPixel({146, 96}), 219, 112, 34)
                && rgb(renderer.readPixel({161, 121}), 3, 5, 8),
                "The rendered sprite did not rotate and scale about its local pivot.");

            pose = {};
            pose.rotation = 179 * std::numbers::pi_v<float> / 180;
            pose.snapshot();
            pose.rotation = -pose.rotation;
            expect(near(pose.corners({0, 0, 20, 10}, 0.5f)[1], {-20, 0}),
                "Sprite rotation interpolation took the long path around pi.");
        }

        void checkCameraPass(Renderer& renderer, int width, int height)
        {
            renderer.begin(width, height);
            renderer.quad({20, 20, 30, 30}, Color::hex(0xFF0000));
            Camera2D camera;
            camera.setPosition({220, 180});
            camera.setRotation(0.7f);
            camera.setZoom(1.5f);
            renderer.setCamera(camera);
            renderer.quad({260, 200, 70, 32}, Color::hex(0x00FF00));
            renderer.resetCamera();
            renderer.quad({100, 20, 30, 30}, Color::hex(0x0000FF));
            expect(rgb(renderer.readPixel({35, 35}), 255, 0, 0)
                && rgb(renderer.readPixel(camera.worldToScreen({295, 216})), 0, 255, 0)
                && rgb(renderer.readPixel({115, 35}), 0, 0, 255),
                "The camera pass disagrees with CPU coordinates or affected HUD geometry.");

            renderer.begin(width, height);
            const Camera2D square({300, 300});
            renderer.setCamera(square);
            renderer.quad({0, 0, 300, 300}, Color::hex(0xFFFF00));
            expect(rgb(renderer.readPixel({150, 150}), 255, 255, 0),
                "The renderer did not use the camera's logical canvas.");
            renderer.resetCamera();
        }

        void checkDemos(Renderer& renderer, int width, int height)
        {
            const demo::Art art(renderer);
            struct Probe { demo::Mode mode; int red, green, blue; Vec2 point; };
            constexpr Probe probes[]{
                {demo::Mode::Platform, 160, 255, 216, {29, 506}},
                {demo::Mode::Combat, 239, 120, 136, {29, 506}},
                {demo::Mode::Camera, 157, 249, 198, {28, 506}}
            };
            for (const auto& probe : probes)
            {
                const auto scene = demo::makeScene(probe.mode, &art);
                scene->tick(Input{});
                renderer.begin(width, height);
                scene->render(renderer, 1, probe.mode == demo::Mode::Platform);
                expect(rgb(renderer.readPixel(probe.point), probe.red, probe.green, probe.blue),
                    "An existing demo or the CameraDemo HUD did not render.");
                renderer.present();
            }
        }

        class EmptyScene final : public Scene
        {
            void render(Renderer&, float, bool) const override {}
        };

        class CustomCanvasScene final : public Scene
        {
            Vec2 canvasSize() const override { return {1280, 720}; }
            void render(Renderer& r, float, bool) const override
            {
                r.setCamera(Camera2D({300, 300}));
                r.resetCamera();
                r.quad({1100, 620, 60, 60}, Color::hex(0xFF00FF));
                expect(rgb(r.readPixel({1130, 650}), 255, 0, 255),
                    "Application or resetCamera discarded the scene's custom canvas.");
            }
        };

        void checkResize(Application& app, int windowWidth, int windowHeight, bool tall)
        {
            const auto previous = app.framebufferSize();
            app.resizeWindow(windowWidth, windowHeight);
            app.run(std::make_unique<EmptyScene>(), {}, 2);
            const auto [width, height] = app.framebufferSize();
            const auto fit = Viewport::fit(width, height);
            expect(width > 0 && height > 0 && previous != std::pair{width, height}
                && (tall ? fit.y > 0 && fit.x == 0 : fit.x > 0 && fit.y == 0),
                "GLFW resize did not update the framebuffer or select the right aspect fit.");

            auto& renderer = app.renderer();
            renderer.begin(width, height);
            renderer.quad({0, 0, CanvasWidth, CanvasHeight}, Color::hex(0xFFFF00));
            const auto bar = tall ? renderer.readFramebufferPixel(width / 2, 0)
                                  : renderer.readFramebufferPixel(0, height / 2);
            expect(rgb(renderer.readFramebufferPixel(width / 2, height / 2), 255, 255, 0)
                && rgb(bar, 3, 5, 8),
                "Rendering after resize did not stay inside the letterbox.");
        }
    }

    void camera()
    {
        Camera2D camera;
        expect(near(camera.worldToScreen({120, 320}), {120, 320}), "Default camera broke canvas coordinates.");
        camera.setPosition({100, 200});
        camera.setRotation(std::numbers::pi_v<float> / 2);
        camera.setZoom(2);
        expect(near(camera.worldToScreen({110, 200}), {480, 250})
            && near(camera.worldToScreen({100, 210}), {500, 270}),
            "Camera rotation or zoom used the wrong basis.");
        expect(near(camera.screenToWorld(Center), camera.position()), "Camera center did not map to canvas center.");
        for (const Vec2 world : { Vec2{24, -31}, Vec2{761, 519}, Vec2{110, 211} })
        {
            const auto screen = camera.worldToScreen(world);
            expect(near(camera.screenToWorld(screen), world), "World/screen round-trip failed.");
            const auto clip = transform(camera.viewProjection(), world);
            expect(near(clip, transform(camera.projectionMatrix(), transform(camera.viewMatrix(), world)))
                && near(clip, {screen.x / Center.x - 1, screen.y / Center.y - 1}),
                "View and projection matrices disagree with worldToScreen.");
        }

        const auto tall = Viewport::fit(801, 901);
        const auto wide = Viewport::fit(1600, 800);
        const auto highDpi = Viewport::fit(1600, 1800);
        const auto square = Viewport::fit(900, 600, {300, 300});
        expect(tall.y > 0 && wide.x > 0 && square.width == 600 && square.height == 600,
            "Viewport did not preserve the logical aspect ratio.");
        expect(!tall.mapCursor(200, 10) && !wide.mapCursor(10, 200) && !Viewport::fit(0, 0).mapCursor(0, 0),
            "Letterbox or minimized-window coordinates were accepted.");
        for (const auto& view : {tall, wide, highDpi, square})
        {
            const Vec2 point{105.25f, 135.75f};
            const auto pixel = view.canvasToFramebuffer(point);
            const auto mapped = view.mapCursor(pixel.x, pixel.y);
            expect(mapped && near(*mapped, point), "Framebuffer/canvas round-trip failed.");
        }
        const auto atDpi1 = Viewport::fit(800, 900).mapCursor(220.5, 410.25);
        const auto atDpi2 = highDpi.mapCursor(441., 820.5);
        expect(atDpi1 && atDpi2 && near(*atDpi1, *atDpi2), "Cursor changed in logical space when DPI changed.");

        const Camera2D custom({1280, 720});
        const auto fit = Viewport::fit(1600, 1800, custom.canvasSize());
        const auto logical = fit.mapWindowCursor(600, 375, 800, 900, 1600, 1800);
        expect(logical && near(*logical, {960, 480})
            && near(custom.screenToWorld(*logical), {960, 480}),
            "A high-DPI pointer did not land on the custom camera's world point.");
        expect(!fit.mapWindowCursor(400, 10, 800, 900, 1600, 1800),
            "Pointer input inside a custom viewport's letterbox was accepted.");

        try
        {
            camera.setZoom(std::numeric_limits<float>::quiet_NaN());
            throw std::runtime_error("Camera accepted an invalid zoom.");
        }
        catch (const std::invalid_argument&)
        {
            expect(camera.zoom() == 2, "Invalid zoom modified the camera.");
        }
    }

    bool render(const gf::Logger& logger, bool preferOpenGl46)
    {
        Texture2D survivor;
        {
            Application app("Game Framework OpenGL verification",
                {.visible = false, .vsync = false, .logger = &logger, .preferOpenGl46 = preferOpenGl46});
            if (preferOpenGl46 && app.contextVersion() < std::pair{4, 6})
            {
                std::cout << "OpenGL 4.6 unavailable. Run the OpenGL 3.3 baseline test.\n";
                return false;
            }

            auto& renderer = app.renderer();
            const auto [width, height] = app.framebufferSize();
            expect(width > 0 && height > 0, "The GLFW framebuffer has invalid dimensions.");
            checkGeometry(renderer, width, height);
            checkAlpha(renderer, width, height);
            checkTextureSlots(renderer, width, height);
            checkAssets(renderer, width, height);
            checkSpriteTransform(renderer, width, height);
            checkCameraPass(renderer, width, height);
            checkDemos(renderer, width, height);
            renderer.setVertexUpload(VertexUpload::OrphanAndUpdate);
            checkAlpha(renderer, width, height);
            app.run(std::make_unique<CustomCanvasScene>(), {}, 1);
            checkResize(app, 620, 680, true);
            checkResize(app, 1050, 340, false);
            constexpr std::array<std::uint8_t, 4> white{255, 255, 255, 255};
            survivor = renderer.createTexture(1, 1, white);
            std::cout << "Geometry, UVs, batching, textures, transforms, camera, demos and resize passed on OpenGL "
                << renderer.version() << ". Renderer: " << renderer.driver() << '\n';
        }
        expect(!survivor, "A texture remained valid after its renderer was destroyed.");
        survivor = {};
        return true;
    }

    void benchmark(const gf::Logger& logger)
    {
        using Clock = std::chrono::steady_clock;
        constexpr int Sprites = 8192;
        constexpr std::size_t Samples = 12;
        Application app("Renderer benchmark", {.visible = false, .vsync = false, .logger = &logger});
        app.resizeWindow(CanvasWidth, CanvasHeight);
        app.run(std::make_unique<EmptyScene>(), {}, 1);
        const auto [width, height] = app.framebufferSize();
        auto& renderer = app.renderer();
        std::array<Texture2D, 8> textures;
        for (std::size_t i = 0; i < textures.size(); ++i)
        {
            const std::array<std::uint8_t, 4> pixel{static_cast<std::uint8_t>(25 * i), 190, 220, 180};
            textures[i] = renderer.createTexture(1, 1, pixel);
        }
        const auto frame = [&]
        {
            const auto start = Clock::now();
            renderer.begin(width, height);
            for (int i = 0; i < Sprites; ++i)
                renderer.quad({(i % 128) * 7.5f, (i / 128) * 8.f, 7, 7}, {}, textures[i % textures.size()]);
            renderer.readPixel({2, 2}); // Submit and wait for the back buffer on both routes.
            return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        };
        std::array<std::array<double, Samples>, 2> times{}, uploads{};
        constexpr std::array methods{VertexUpload::Replace, VertexUpload::OrphanAndUpdate};
        for (int i = -4; i < static_cast<int>(Samples); ++i)
        {
            for (std::size_t j = 0; j < methods.size(); ++j)
            {
                const auto mode = (j + static_cast<unsigned>(i)) % methods.size();
                renderer.setVertexUpload(methods[mode]);
                const auto elapsed = frame();
                if (i >= 0)
                {
                    times[mode][i] = elapsed;
                    uploads[mode][i] = renderer.stats().uploadCpuMs;
                }
            }
        }
        const auto median = [](auto samples)
        {
            std::ranges::sort(samples);
            return (samples[Samples / 2] + samples[Samples / 2 - 1]) / 2;
        };
        const auto stats = renderer.stats();
        std::cout << renderer.driver() << " / " << renderer.version() << " / " << width << "x" << height
            << '\n' << stats.quads << " sprites, " << stats.drawCalls << " draws, "
            << stats.textureBinds << " texture binds, " << stats.uploadedBytes << " vertex bytes per frame\n"
            << "Median frame with readback / CPU upload, milliseconds\n"
            << "glBufferData(data): " << median(times[0]) << " / " << median(uploads[0]) << '\n'
            << "orphan + glBufferSubData: " << median(times[1]) << " / " << median(uploads[1]) << '\n';
    }
}
