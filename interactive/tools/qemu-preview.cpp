#include <SDL.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {
constexpr int width = 1072, height = 1448;

struct Guest {
    FILE *input = nullptr, *output = nullptr;
    pid_t pid = -1;
    char directory[32] = "/tmp/kindle-qemu.XXXXXX";
    std::string screenshot;

    void start() {
        if (!mkdtemp(directory)) throw std::runtime_error("cannot create screenshot directory");
        screenshot = std::string(directory) + "/screen.pgm";
        int sockets[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) != 0)
            throw std::runtime_error("cannot create guest socket");
        pid = fork();
        if (pid == 0) {
            close(sockets[0]);
            dup2(sockets[1], STDIN_FILENO);
            dup2(sockets[1], STDOUT_FILENO);
            close(sockets[1]);
            execlp("qemu-arm", "qemu-arm", "-cpu", "cortex-a9", "build/kindle/calendar",
                "--headless", "build/calendar.js", static_cast<char *>(nullptr));
            _exit(127);
        }
        close(sockets[1]);
        if (pid < 0) {
            close(sockets[0]);
            throw std::runtime_error("cannot launch QEMU");
        }
        input = fdopen(dup(sockets[0]), "w");
        output = fdopen(sockets[0], "r");
        if (!input || !output) throw std::runtime_error("cannot connect to guest streams");
    }

    ~Guest() {
        if (input) fclose(input);
        if (output) fclose(output);
        if (pid > 0) waitpid(pid, nullptr, 0);
        if (!screenshot.empty()) {
            unlink(screenshot.c_str());
            rmdir(directory);
        }
    }

    unsigned stats() {
        char line[80];
        unsigned count;
        if (fflush(input) || !fgets(line, sizeof(line), output)
            || sscanf(line, "presentations %u", &count) != 1)
            throw std::runtime_error("QEMU calendar stopped responding");
        return count;
    }

    void capture(std::vector<uint32_t> &pixels) {
        fprintf(input, "shot %s\nstats\n", screenshot.c_str());
        stats();
        std::ifstream file(screenshot, std::ios::binary);
        std::string magic;
        int w, h, maximum;
        if (!(file >> magic >> w >> h >> maximum) || magic != "P5"
            || w != width || h != height || maximum != 255 || file.get() != '\n')
            throw std::runtime_error("invalid guest screenshot");
        for (auto &pixel : pixels) {
            int gray = file.get();
            if (gray == EOF) throw std::runtime_error("truncated guest screenshot");
            pixel = 0xff000000u | (0x010101u * gray);
        }
    }
};

void sdl_check(bool ok) {
    if (!ok) throw std::runtime_error(SDL_GetError());
}
}

int main() {
    try {
        signal(SIGPIPE, SIG_IGN);
        sdl_check(SDL_Init(SDL_INIT_VIDEO) == 0);
        struct SdlSession { ~SdlSession() { SDL_Quit(); } } sdl;
        auto *window = SDL_CreateWindow("Kindle Calendar — QEMU ARM", SDL_WINDOWPOS_CENTERED,
            SDL_WINDOWPOS_CENTERED, width / 2, height / 2, SDL_WINDOW_RESIZABLE);
        sdl_check(window != nullptr);
        auto *renderer = SDL_CreateRenderer(window, -1, 0);
        sdl_check(renderer != nullptr);
        sdl_check(SDL_RenderSetLogicalSize(renderer, width, height) == 0);
        auto *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
            SDL_TEXTUREACCESS_STREAMING, width, height);
        sdl_check(texture != nullptr);
        Guest guest;
        guest.start();
        std::vector<uint32_t> pixels(width * height);
        unsigned previous = 0;
        bool running = true;
        bool mouse_down = false;
        int mouse_x = 0, mouse_y = 0;
        auto time = SDL_GetTicks();
        while (running) {
            const auto now = SDL_GetTicks();
            fprintf(guest.input, "advance %u\nstats\n", now - time);
            time = now;
            unsigned count = guest.stats();
            if (count != previous) {
                guest.capture(pixels);
                sdl_check(SDL_UpdateTexture(texture, nullptr, pixels.data(), width * 4) == 0);
                previous = count;
            }
            sdl_check(SDL_RenderCopy(renderer, texture, nullptr, nullptr) == 0);
            SDL_RenderPresent(renderer);
            SDL_Event event;
            if (!SDL_WaitEventTimeout(&event, 250)) continue;
            do {
                if (event.type == SDL_QUIT || (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE)) {
                    running = false;
                } else if (event.type == SDL_MOUSEMOTION && mouse_down) {
                    mouse_x = event.motion.x;
                    mouse_y = event.motion.y;
                    fprintf(guest.input, "touch %d %d 1\n", mouse_x, mouse_y);
                } else if ((event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP)
                    && event.button.button == SDL_BUTTON_LEFT) {
                    mouse_down = event.type == SDL_MOUSEBUTTONDOWN;
                    mouse_x = event.button.x;
                    mouse_y = event.button.y;
                    fprintf(guest.input, "touch %d %d %d\n", mouse_x, mouse_y, mouse_down);
                    if (!mouse_down) {
                        // The guest may exit in response to its Exit button.
                        fprintf(guest.input, "stats\n");
                        fflush(guest.input);
                        char reply[80];
                        if (!fgets(reply, sizeof(reply), guest.output)) running = false;
                    }
                } else if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_LOST
                    && mouse_down) {
                    mouse_down = false;
                    fprintf(guest.input, "touch -1 -1 0\n");
                }
            } while (running && SDL_PollEvent(&event));
        }
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
