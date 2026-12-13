// Bruce simulator front end: an SDL2 window showing the simulated AMOLED
// panel, with the mouse as the finger and the keyboard as the two buttons.
//
// The firmware (setup()/loop() and its FreeRTOS tasks) runs on its own
// threads; this thread only pumps events, feeds the virtual board and blits
// the panel.
#include "panel.h"
#include "png.h"
#include "sim.h"

#include <Arduino.h>
#include <SDL.h>

#include <chrono>
#include <unistd.h>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

void firmwareMain() {
    sim::markFirmwareThread();
    try {
        setup();
    } catch (sim::Unavailable &) {
        fprintf(stderr, "[sim] a stubbed feature was reached during setup(); continuing to loop()\n");
    } catch (...) {
        fprintf(stderr, "[sim] setup() ended its task\n");
        fflush(nullptr);
        _exit(2);
    }
    for (;;) {
        try {
            loop();
        } catch (sim::Unavailable &) {
            // a stubbed feature was opened: back to the main menu
        } catch (...) {
            // vTaskDelete(NULL) on the loop task: on hardware the loop would simply stop
            fprintf(stderr, "[sim] loop task ended\n");
            fflush(nullptr);
            _exit(2);
        }
    }
}

struct Frame {
    std::vector<uint32_t> px;
    int w, h;
};

bool screenshot(Frame &f, const std::string &path) {
    sim::panel().render(f.px.data(), sim::opt.cornerMode, true);
    bool ok = writePng(path, f.px.data(), f.w, f.h);
    fprintf(stderr, ok ? "[sim] screenshot: %s\n" : "[sim] cannot write %s\n", path.c_str());
    return ok;
}

void sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

void pressBoot(bool down) { sim::gpioDrive(sim::kBootPin, down ? LOW : HIGH); }

// ---- script ---------------------------------------------------------------
// Commands separated by ';' or newlines:
//   wait <ms> | tap <x> <y> [ms] | swipe <x1> <y1> <x2> <y2> [ms] | boot [ms]
//   pwr | pwrlong | battery <0-100>
//   charging <0|1> | corners <0|1|2> | strict <0|1> | shot <file.png> | quit
struct Script {
    std::vector<std::vector<std::string>> cmds;
    size_t pc = 0;
    bool failed = false; // a command could not be carried out: the run must not exit 0
    uint64_t resumeAt = 0;
    int pendingRelease = 0; // 1 = touch, 2 = boot, 3 = pwr
    // A swipe in progress: the finger travels from (sx0, sy0) to (sx1, sy1).
    bool swiping = false;
    int sx0 = 0, sy0 = 0, sx1 = 0, sy1 = 0;
    uint64_t swipeStart = 0, swipeMs = 0;

    void load(const std::string &text) {
        std::string cur;
        auto flush = [&] {
            std::istringstream is(cur);
            std::vector<std::string> words;
            std::string w;
            while (is >> w) words.push_back(w);
            if (!words.empty() && words[0][0] != '#') cmds.push_back(words);
            cur.clear();
        };
        for (char c : text) {
            if (c == ';' || c == '\n') flush();
            else cur += c;
        }
        flush();
    }
    bool done() const { return pc >= cmds.size() && pendingRelease == 0 && !swiping; }

    // Returns false when the simulator should exit.
    bool step(Frame &frame) {
        uint64_t now = sim::nowMicros() / 1000;
        if (swiping) {
            const uint64_t t = now - swipeStart;
            if (t >= swipeMs) {
                sim::touchSet(true, sx1, sy1);
                swiping = false;
                pendingRelease = 1;
                resumeAt = now + 30; // rest on the end point, then lift
            } else {
                sim::touchSet(true, sx0 + (int)((int64_t)(sx1 - sx0) * (int64_t)t / (int64_t)swipeMs),
                              sy0 + (int)((int64_t)(sy1 - sy0) * (int64_t)t / (int64_t)swipeMs));
            }
            return true;
        }
        if (now < resumeAt) return true;
        if (pendingRelease == 1) sim::touchSet(false, 0, 0);
        if (pendingRelease == 2) pressBoot(false);
        if (pendingRelease == 3) sim::pmu.pkeyDown = false;
        if (pendingRelease) {
            pendingRelease = 0;
            resumeAt = now + 150;
            return true;
        }
        if (pc >= cmds.size()) return true;
        const auto &c = cmds[pc++];
        auto arg = [&](size_t i, int def) { return c.size() > i ? atoi(c[i].c_str()) : def; };
        const std::string &op = c[0];
        if (op == "wait") resumeAt = now + arg(1, 100);
        else if (op == "tap") {
            sim::touchSet(true, arg(1, 0), arg(2, 0));
            pendingRelease = 1;
            resumeAt = now + arg(3, 120);
        } else if (op == "swipe") {
            sx0 = arg(1, 0), sy0 = arg(2, 0), sx1 = arg(3, 0), sy1 = arg(4, 0);
            swipeMs = (uint64_t)std::max(1, arg(5, 250));
            swipeStart = now;
            swiping = true;
            sim::touchSet(true, sx0, sy0);
        } else if (op == "boot") {
            pressBoot(true);
            pendingRelease = 2;
            resumeAt = now + arg(1, 150);
        } else if (op == "pwr" || op == "pwrlong") {
            sim::pmu.pkeyDown = true;
            pendingRelease = 3;
            resumeAt = now + arg(1, op == "pwr" ? 300 : 3500);
        }
        else if (op == "battery") sim::pmu.percent = arg(1, 50);
        else if (op == "charging") sim::pmu.charging = arg(1, 1) != 0;
        else if (op == "corners") sim::opt.cornerMode = arg(1, 1);
        else if (op == "strict") sim::panel().strict = arg(1, 1) != 0;
        else if (op == "shot") {
            if (!screenshot(frame, c.size() > 1 ? c[1] : "screenshot.png")) failed = true;
        }
        else if (op == "quit") return false;
        else {
            fprintf(stderr, "[sim] script: unknown command '%s'\n", op.c_str());
            failed = true;
        }
        return true;
    }
};

void usage() {
    puts("bruce-sim - Bruce firmware simulator (Waveshare ESP32-S3-Touch-AMOLED-2.06)\n"
         "\n"
         "  --data DIR         directory holding sd/, littlefs/ and nvs/ (default: ./data)\n"
         "  --scale N          window scale factor (default 1)\n"
         "  --corners MODE     0 = raw panel, 1 = bezel mask (default), 2 = x-ray\n"
         "  --no-strict        do not model the CO5300 address-window quirk\n"
         "  --script 'CMDS'    run commands, separated by ';' (see README)\n"
         "  --script-file F    same, read from a file\n"
         "  --headless         no window; needs a script ending in 'quit'\n"
         "  --quiet-stubs      do not log calls into stubbed firmware modules\n"
         "  --trace-panel      log the commands sent to the display controller\n"
         "\n"
         "Mouse = touch. Enter/Space = BOOT button (select). Esc = PWR button (back),\n"
         "hold 1 s for a long press. F1 corners, F2 screenshot, F3 strict panel,\n"
         "+/- battery level, C charger, Q quit.");
}

} // namespace

int main(int argc, char **argv) {
    sim::setArgv(argv);
    Script script;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) {
                fprintf(stderr, "bruce-sim: option %s needs a value\n", a.c_str());
                exit(2);
            }
            return argv[++i];
        };
        if (a == "--data") sim::opt.dataDir = next();
        else if (a == "--scale") sim::opt.scale = (float)atof(next().c_str());
        else if (a == "--corners") sim::opt.cornerMode = atoi(next().c_str());
        else if (a == "--no-strict") sim::opt.strictPanel = false;
        else if (a == "--headless") sim::opt.headless = true;
        else if (a == "--quiet-stubs") sim::opt.quietStubs = true;
        else if (a == "--trace-panel") sim::opt.tracePanel = true;
        else if (a == "--script") script.load(next());
        else if (a == "--script-file") {
            std::ifstream f(next());
            std::stringstream ss;
            ss << f.rdbuf();
            script.load(ss.str());
        } else {
            usage();
            return a == "--help" || a == "-h" ? 0 : 2;
        }
    }
    if (sim::opt.scale <= 0) sim::opt.scale = 1;

    sim::Panel &panel = sim::panel();
    panel.strict = sim::opt.strictPanel;
    Frame frame{std::vector<uint32_t>((size_t)panel.width() * panel.height()), panel.width(), panel.height()};

    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    SDL_Texture *texture = nullptr;
    if (!sim::opt.headless) {
        if (SDL_Init(SDL_INIT_VIDEO) != 0) {
            fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
            return 1;
        }
        window = SDL_CreateWindow("Bruce simulator", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                  (int)(frame.w * sim::opt.scale), (int)(frame.h * sim::opt.scale),
                                  SDL_WINDOW_ALLOW_HIGHDPI);
        renderer = window ? SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC)
                          : nullptr;
        if (!renderer && window) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
        if (!renderer) {
            fprintf(stderr, "SDL window: %s\n", SDL_GetError());
            return 1;
        }
        SDL_RenderSetLogicalSize(renderer, frame.w, frame.h);
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, frame.w,
                                    frame.h);
    }

    std::thread(firmwareMain).detach();

    bool running = true;
    bool mouseDown = false;
    int shots = 0;
    while (running) {
        if (window) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                switch (e.type) {
                    case SDL_QUIT: running = false; break;
                    case SDL_MOUSEBUTTONDOWN:
                        if (e.button.button == SDL_BUTTON_LEFT) {
                            mouseDown = true;
                            sim::touchSet(true, e.button.x, e.button.y);
                        }
                        break;
                    case SDL_MOUSEMOTION:
                        if (mouseDown) sim::touchSet(true, e.motion.x, e.motion.y);
                        break;
                    case SDL_MOUSEBUTTONUP:
                        if (e.button.button == SDL_BUTTON_LEFT) {
                            mouseDown = false;
                            sim::touchSet(false, 0, 0);
                        }
                        break;
                    case SDL_KEYDOWN:
                        if (e.key.repeat) break;
                        switch (e.key.keysym.sym) {
                            case SDLK_RETURN:
                            case SDLK_SPACE: pressBoot(true); break;
                            case SDLK_ESCAPE: sim::pmu.pkeyDown = true; break;
                            case SDLK_F1: sim::opt.cornerMode = (sim::opt.cornerMode + 1) % 3; break;
                            case SDLK_F2: screenshot(frame, "screenshot-" + std::to_string(++shots) + ".png"); break;
                            case SDLK_F3:
                                panel.strict = !panel.strict;
                                fprintf(stderr, "[sim] strict CO5300 model: %s\n", panel.strict ? "on" : "off");
                                break;
                            case SDLK_EQUALS:
                            case SDLK_PLUS:
                            case SDLK_KP_PLUS: sim::pmu.percent = std::min(100, sim::pmu.percent + 10); break;
                            case SDLK_MINUS:
                            case SDLK_KP_MINUS: sim::pmu.percent = std::max(0, sim::pmu.percent - 10); break;
                            case SDLK_c: sim::pmu.charging = !sim::pmu.charging; break;
                            case SDLK_q: running = false; break;
                            default: break;
                        }
                        break;
                    case SDL_KEYUP:
                        switch (e.key.keysym.sym) {
                            case SDLK_RETURN:
                            case SDLK_SPACE: pressBoot(false); break;
                            case SDLK_ESCAPE: sim::pmu.pkeyDown = false; break;
                            default: break;
                        }
                        break;
                    default: break;
                }
            }
        }

        if (!script.step(frame)) running = false;
        if (sim::opt.headless && script.done()) running = false;
        if (sim::pmu.shutdown) {
            fprintf(stderr, "[sim] powered off by the firmware\n");
            running = false;
        }

        if (window) {
            if (panel.render(frame.px.data(), sim::opt.cornerMode, false)) {
                SDL_UpdateTexture(texture, nullptr, frame.px.data(), frame.w * 4);
            }
            SDL_RenderClear(renderer);
            SDL_RenderCopy(renderer, texture, nullptr, nullptr);
            SDL_RenderPresent(renderer);
            SDL_Delay(5);
        } else {
            sleepMs(5);
        }
    }

    auto st = panel.stats();
    if (st.droppedOneRow || st.droppedPartial) {
        fprintf(stderr, "[sim] panel dropped %llu one-row and %llu incomplete window writes (of %llu)\n",
                (unsigned long long)st.droppedOneRow, (unsigned long long)st.droppedPartial,
                (unsigned long long)(st.writes + st.droppedPartial));
    }
    sim::exiting = true;
    fflush(nullptr);
    _exit(script.failed ? 1 : 0); // firmware threads are still running; do not run their destructors
}
