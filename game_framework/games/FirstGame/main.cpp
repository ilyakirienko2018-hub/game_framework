#include <Application.hpp>
#include <algorithm>
#include <cmath>
#include <memory>

class FirstGame final : public gf::Scene
{
    static constexpr gf::Rect PlayerBox{ 0, 0, 32, 32 };
    static constexpr gf::Rect GemBox{ 0, 0, 24, 24 };

    gf::Entity player_ = world_.create({ 100, 100 },
        gf::Sprite{ PlayerBox, gf::Color::hex(0x71E5BA) });
    gf::Entity gem_ = world_.create({ 640, 350 },
        gf::Sprite{ GemBox, gf::Color::hex(0xFFC65F) });

    void update(const gf::Input& input, float dt) override
    {
        using gf::Key;
        const gf::Vec2 move{
            float(input.down(Key::D) - input.down(Key::A)),
            float(input.down(Key::W) - input.down(Key::S))
        };
        auto& pos = world_.at(player_).transform.position;
        if (const float length = std::hypot(move.x, move.y); length > 0)
            pos += move * (240.f * dt / length);
        pos.x = std::clamp(pos.x, 0.f, 928.f);
        pos.y = std::clamp(pos.y, 0.f, 508.f);

        if (const auto* gem = world_.find(gem_);
            gem && PlayerBox.offset(pos).overlaps(GemBox.offset(gem->transform.position)))
            world_.destroy(gem_);
    }

    void render(gf::Renderer& r, float alpha, bool debug) const override
    {
        r.drawWorld(world_, {}, alpha, debug);
        r.text({ 24, 516 }, world_.find(gem_) ? "WASD - COLLECT THE GEM" : "YOU WIN!", 2, {});
    }
};

int main()
{
    gf::Application app("First Game");
    app.run(std::make_unique<FirstGame>());
}