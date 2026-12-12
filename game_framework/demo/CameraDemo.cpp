#include "Demo.hpp"
#include "../engine/Camera2D.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>
#include <stdexcept>
#include <string_view>

namespace demo
{
    namespace
    {
        using namespace gf;
        constexpr Vec2 CanvasCenter{CanvasWidth / 2.f, CanvasHeight / 2.f};
        constexpr Color Text = Color::hex(0xE3F3EB), Muted = Color::hex(0xA0B7B3),
            Mint = Color::hex(0x9DF9C6);
        constexpr Rect MapBounds{-480, -360, 1920, 1260};

        struct Landmark
        {
            Vec2 point;
            Tile tile;
            std::string_view name;
            Color accent;
        };

        constexpr Landmark Landmarks[]{
            {{230, 317}, Scout, "SURVEY POST", Color::hex(0x77C9BD)},
            {{498, 211}, Crystal, "CORE SAMPLE", Color::hex(0xB4D389)},
            {{713, 362}, Knight, "WATCH STATION", Color::hex(0xF5C58B)},
            {{880, 146}, Sentinel, "RELAY ARRAY", Color::hex(0xECA6B2)},
            {{1160, 330}, ScoutStep, "EAST OUTPOST", Color::hex(0x77C9BD)},
            {{-235, 190}, Crystal, "WEST OUTPOST", Color::hex(0xB4D389)}
        };

        class CameraDemo final : public Scene
        {
        public:
            explicit CameraDemo(const Art* art)
            {
                for (const auto& landmark : Landmarks)
                    world_.create(landmark.point, Sprite{{-40, -34, 80, 80}, {},
                        art ? art->texture() : Texture{}, art ? art->uv(landmark.tile) : UV{}, 1});
            }

            const Camera2D& camera() const { return camera_; }
            Vec2 canvasSize() const override { return camera_.canvasSize(); }

            void render(Renderer& renderer, float alpha, bool debug) const override
            {
                renderer.gradient({0, 0, CanvasWidth, CanvasHeight},
                    Color::hex(0x101E23), Color::hex(0x15272B));

                renderer.setCamera(camera_);
                drawMap(renderer);
                renderer.drawWorld(world_, {}, alpha, debug);
                for (const auto& landmark : Landmarks)
                    renderer.text({landmark.point.x - 62, landmark.point.y - 51}, landmark.name,
                        1.5f, landmark.accent);
                if (mouse_)
                {
                    const auto point = camera_.screenToWorld(*mouse_);
                    const float radius = 8 / camera_.zoom();
                    renderer.line({point.x - radius, point.y}, {point.x + radius, point.y}, 1.5f / camera_.zoom(), Mint);
                    renderer.line({point.x, point.y - radius}, {point.x, point.y + radius}, 1.5f / camera_.zoom(), Mint);
                }

                renderer.resetCamera();
                drawHud(renderer);
            }

        private:
            void update(const Input& input, float dt) override
            {
                mouse_ = input.mouse();
                const Vec2 move{
                    static_cast<float>((input.down(Key::D) || input.down(Key::Right))
                        - (input.down(Key::A) || input.down(Key::Left))),
                    static_cast<float>((input.down(Key::W) || input.down(Key::Up))
                        - (input.down(Key::S) || input.down(Key::Down)))
                };
                const float length = std::hypot(move.x, move.y);
                if (length > 0)
                    camera_.setPosition(camera_.screenToWorld(CanvasCenter + move * (320.f * dt / length)));

                const int turn = input.down(Key::Q) - input.down(Key::E);
                if (turn)
                    camera_.setRotation(camera_.rotation() + turn * 1.65f * dt);

                if (input.down(Key::MouseRight) && mouse_)
                {
                    if (drag_)
                        camera_.setPosition(camera_.position()
                            + camera_.screenToWorld(*drag_) - camera_.screenToWorld(*mouse_));
                    drag_ = mouse_;
                }
                else
                    drag_.reset();

                const int keyboardZoom = input.down(Key::Two) - input.down(Key::One);
                if (keyboardZoom)
                    zoom(std::exp(1.5f * dt * keyboardZoom), CanvasCenter);
                if (const float wheel = input.scroll().y; wheel != 0 && mouse_)
                    zoom(std::pow(1.18f, std::clamp(wheel, -20.f, 20.f)), *mouse_);
            }

            void zoom(float factor, Vec2 anchor)
            {
                const Vec2 before = camera_.screenToWorld(anchor);
                camera_.setZoom(std::clamp(camera_.zoom() * factor, 0.35f, 4.0f));
                camera_.setPosition(camera_.position() + before - camera_.screenToWorld(anchor));
            }

            void drawMap(Renderer& renderer) const
            {
                renderer.gradient(MapBounds, Color::hex(0x18292D), Color::hex(0x204137));
                const float lineWidth = 1.f / camera_.zoom();
                for (int x = -480; x <= 1440; x += 40)
                    renderer.line({static_cast<float>(x), MapBounds.y},
                        {static_cast<float>(x), MapBounds.top()}, lineWidth, Color::hex(0x6FA794, 0.22f));
                for (int y = -360; y <= 900; y += 40)
                    renderer.line({MapBounds.x, static_cast<float>(y)},
                        {MapBounds.right(), static_cast<float>(y)}, lineWidth, Color::hex(0x6FA794, 0.22f));
                renderer.line({MapBounds.x, 0}, {MapBounds.right(), 0}, lineWidth * 2, Color::hex(0xEFB063, 0.6f));
                renderer.line({0, MapBounds.y}, {0, MapBounds.top()}, lineWidth * 2, Color::hex(0x88CFBD, 0.6f));
                for (const auto& landmark : Landmarks)
                {
                    const auto p = landmark.point;
                    const Rect pad{p.x - 58, p.y - 42, 116, 96};
                    renderer.quad(pad, Color::hex(0x101F23, 0.85f));
                    renderer.outline(pad, 1.5f, landmark.accent);
                    renderer.quad({pad.x + 8, pad.top() - 5, 22, 2}, landmark.accent);
                }
            }

            void drawHud(Renderer& renderer) const
            {
                renderer.quad({0, 469, CanvasWidth, 71}, Color::hex(0x111E24, 0.97f));
                renderer.quad({27, 488, 3, 34}, Mint);
                renderer.text({43, 521}, "CAMERA LAB", 3.5f, Text);
                renderer.text({44, 490}, "PAN / ROTATE / ZOOM", 1.45f, Muted);
                const auto p = camera_.position();
                renderer.text({583, 519}, std::format("POS {:.0f} / {:.0f}", p.x, p.y), 1.6f, Text);
                renderer.text({583, 494}, std::format("ROT {:.0f} DEG   ZOOM {:.2f}X",
                    camera_.rotation() * 180 / std::numbers::pi_v<float>, camera_.zoom()), 1.6f, Mint);

                renderer.quad({0, 0, CanvasWidth, 44}, Color::hex(0x111E24, 0.97f));
                renderer.text({27, 32}, "WASD / RMB  PAN    Q / E  ROTATE    WHEEL / 1 / 2  ZOOM",
                    1.5f, Text);
                renderer.text({27, 16}, "F1  SIGNAL BELOW    F2  THE VAULT    R  RESET", 1.35f, Muted);
                if (mouse_)
                {
                    const auto world = camera_.screenToWorld(*mouse_);
                    renderer.text({715, 23}, std::format("CURSOR {:.0f} / {:.0f}", world.x, world.y),
                        1.35f, Muted);
                }
            }

            Camera2D camera_;
            std::optional<Vec2> mouse_;
            std::optional<Vec2> drag_;
        };
    }

    std::unique_ptr<gf::Scene> makeCameraDemo(const Art* art)
    {
        return std::make_unique<CameraDemo>(art);
    }

    void checkCameraDemo()
    {
        CameraDemo scene(nullptr);
        Input input;
        const auto& camera = scene.camera();
        const auto near = [](Vec2 a, Vec2 b)
        {
            return std::hypot(a.x - b.x, a.y - b.y) < 0.01f;
        };

        input.keyEvent(static_cast<unsigned>(Key::D), true);
        input.keyEvent(static_cast<unsigned>(Key::Q), true);
        scene.tick(input);
        if (!(camera.position().x > CanvasCenter.x && camera.rotation() > 0))
            throw std::runtime_error("Camera demo keyboard pan/rotation failed.");
        input.loseFocus();

        constexpr Vec2 Cursor{232, 174};
        input.mouseEvent(Cursor);
        const auto worldAtCursor = camera.screenToWorld(Cursor);
        input.scrollEvent({0, 2});
        scene.tick(input);
        if (!(camera.zoom() > 1 && near(camera.screenToWorld(Cursor), worldAtCursor)))
            throw std::runtime_error("Camera demo zoom did not preserve the cursor anchor.");
        input.endStep();
        input.mouseButtonEvent(Key::MouseRight, true);
        scene.tick(input);
        constexpr Vec2 Dragged{296, 217};
        input.mouseEvent(Dragged);
        scene.tick(input);
        if (!near(camera.screenToWorld(Dragged), worldAtCursor))
            throw std::runtime_error("Camera demo drag did not keep the world point under the cursor.");
    }
}
