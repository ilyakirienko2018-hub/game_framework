#pragma once

namespace gf { class Logger; }

namespace checks
{
    void camera();
    bool render(const gf::Logger& logger, bool preferOpenGl46);
    void benchmark(const gf::Logger& logger);
}
