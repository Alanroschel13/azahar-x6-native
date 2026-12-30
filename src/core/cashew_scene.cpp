// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <fmt/format.h>
#include <lodepng.h>
#include <sys/stat.h>
#include "common/logging/log.h"
#include "core/cashew_recomp/native/runtime.h"
#include "core/cashew_scene.h"
#include "core/core.h"
#include "core/frontend/framebuffer_layout.h"
#include "core/hle/kernel/process.h"
#include "core/loader/loader.h"
#include "video_core/gpu.h"
#include "video_core/renderer_base.h"

namespace Core::CashewScene {

namespace {
constexpr unsigned kWidth = 800, kHeight = 480; // tela de cima (400x240) em 2x
// Poucas capturas por sessão: cada uma sincroniza com a GPU (uma pausa curta na emulação)
constexpr unsigned kFirstFrames = 30 * 60;      // a primeira depois de ~1 min de jogo
constexpr unsigned kEveryFrames = 30 * 300;     // depois, a cada ~5 min
constexpr unsigned kBusyTimeout = 30 * 20;      // pedido que não voltou em ~20 s é dado como perdido
unsigned frames = 0;
unsigned next_at = kFirstFrames;
unsigned busy_since = 0;
std::atomic<bool> busy{false};

/// Cena de verdade: nem escura, nem de uma cor só (tela de carregamento ou transição)
bool LooksLikeAScene(const std::vector<u8>& bgra) {
    const std::size_t n = bgra.size() / 4;
    if (n == 0) return false;
    double sum = 0, sum2 = 0;
    for (std::size_t i = 0; i < n; i += 7) {
        const double y = 0.299 * bgra[i * 4 + 2] + 0.587 * bgra[i * 4 + 1] + 0.114 * bgra[i * 4 + 0];
        sum += y;
        sum2 += y * y;
    }
    const double count = static_cast<double>((n + 6) / 7);
    const double mean = sum / count;
    const double dev = std::sqrt(std::max(0.0, sum2 / count - mean * mean));
    return mean > 28.0 && dev > 18.0;
}

void Capture() {
    auto& system = Core::System::GetInstance();
    if (!system.IsPoweredOn()) return;
    const auto process = system.Kernel().GetCurrentProcess();
    if (!process || !process->codeset) return;
    const u64 program_id = process->codeset->program_id;
    const std::string dir = CashewRecomp::Native::Runtime::PrivateDir();
    if (dir.empty() || (program_id >> 32) != 0x00040000) return;
    if (busy.load()) {
        // O renderizador ignora um pedido se já havia outro pendente (sem chamar a volta): não trava para sempre
        if (frames - busy_since < kBusyTimeout) return;
    }
    busy.store(true);
    busy_since = frames;

    struct State {
        std::vector<u8> pixels;
    };
    auto state = std::make_shared<State>();
    state->pixels.resize(static_cast<std::size_t>(kWidth) * kHeight * 4);
    const auto layout = Layout::SingleFrameLayout(kWidth, kHeight, false, false);
    system.GPU().Renderer().RequestScreenshot(
        state->pixels.data(),
        [state, dir, program_id](bool invert_y) {
            // A codificação vai para outra thread: a emulação não espera
            std::thread([state, dir, program_id, invert_y]() {
                if (LooksLikeAScene(state->pixels)) {
                    std::vector<u8> rgb(static_cast<std::size_t>(kWidth) * kHeight * 3);
                    for (unsigned y = 0; y < kHeight; y++) {
                        const unsigned sy = invert_y ? kHeight - 1 - y : y;
                        const u8* src = state->pixels.data() + static_cast<std::size_t>(sy) * kWidth * 4;
                        u8* dst = rgb.data() + static_cast<std::size_t>(y) * kWidth * 3;
                        for (unsigned x = 0; x < kWidth; x++) {
                            dst[x * 3 + 0] = src[x * 4 + 2];
                            dst[x * 3 + 1] = src[x * 4 + 1];
                            dst[x * 3 + 2] = src[x * 4 + 0];
                        }
                    }
                    std::vector<u8> png;
                    if (lodepng::encode(png, rgb, kWidth, kHeight, LCT_RGB, 8) == 0) {
                        const std::string folder = dir + "/cashew_scenes";
                        mkdir(folder.c_str(), 0700);
                        const std::string path = fmt::format("{}/{:016X}.png", folder, program_id);
                        const std::string tmp = path + ".tmp";
                        if (std::FILE* f = std::fopen(tmp.c_str(), "wb")) {
                            const bool ok = std::fwrite(png.data(), 1, png.size(), f) == png.size();
                            std::fclose(f);
                            if (ok) std::rename(tmp.c_str(), path.c_str());
                            else std::remove(tmp.c_str());
                        }
                    }
                }
                busy.store(false);
            }).detach();
        },
        layout);
}
} // namespace

void OnGameFrame() {
    if (++frames < next_at) return;
    next_at = frames + kEveryFrames;
    Capture();
}

void Reset() {
    frames = 0;
    next_at = kFirstFrames;
    busy_since = 0;
    busy.store(false);
}

} // namespace Core::CashewScene
