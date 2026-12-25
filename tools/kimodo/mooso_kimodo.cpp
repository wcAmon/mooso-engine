// mooso-kimodo：帶「關鍵幀約束」的 Kimodo 取樣器（引擎的動作鍛造工具 mooso forge 用的工作程式）。
//
// 引擎本體是純 C++、沒有任何相依；這支小程式是唯一連結 kimodo.cpp（GGML 版的 NVIDIA Kimodo，文字→動作）的地方，
// 只有要在算力夠的機器上「鍛造」動作時才需要建它（scripts/build-kimodo.sh）。沒有它，遊戲照樣用程序化動作。
//
// kimodo.cpp 的公開 API 只收文字；它內部有條件取樣器（每一幀、每一個特徵都可以指定觀測值與遮罩）。
// 這支程式直接連結那些內部函式，讓引擎能指定「某一幀雙手在哪裡、骨盆在哪裡、面向哪裡」，其餘交給模型生成。
// 不修改 kimodo.cpp 的任何檔案。
//
//   mooso-kimodo encode TEXT.gguf      stdin 每行：PROMPT.txt \t OUT.f32
//   mooso-kimodo sample MODEL.gguf     stdin 每行（tab 分隔）：
//       seed steps frames text_cfg constraint_cfg heading pull[,root_pull] release EMB.f32 OBS.f32|- MASK.f32|- OUT_DIR
//   每個要求回一行：OK…… 或 ERR\t原因
//
//   OBS／MASK 是 [frames, 369] 的 F32，值是「未正規化」的動作表示：
//       smooth_root xyz(3) heading cos,sin(2) joint pos(30*3, xz 相對 smooth_root) global rot 6D(30*6) vel(30*3) contacts(4)
//   pull：每一步把預測的 x0 往觀測值拉多少（0 = 只靠 CFG，1 = 完全覆寫）；release：最後幾步放手，讓模型把接縫修順。
//   root_pull：根（前 5 維：smooth_root 與 heading）另外用這個強度；不寫就和 pull 相同。
//   走、跑這類循環用「pull 0、root_pull 1」：人一定跟著根的路線走，身體怎麼動完全交給模型。
//   輸出：OUT_DIR/root_positions.f32 [T,3]、local_rotations_xyzw.f32 [T,30,4]、contacts.f32 [T,4]（SOMA 骨架，公尺，面向 +Z）
#include "denoiser.hpp"
#include "diffusion.hpp"
#include "ggml_weights.hpp"
#include "llm_text_encoder.hpp"
#include "motion_decode.hpp"
#include "skeleton.hpp"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

// ggml_weights.cpp 為了和 PyTorch 逐位元對齊，會關掉 Vulkan 的 cooperative matrix 與 fp16。
// build-kimodo.sh 把那個檔案裡的 setenv 改名成這個函式：設了 KMD_FAST=1 就不關，速度快很多，姿勢差異很小。
extern "C" int kmd_setenv(const char *name, const char *value, int overwrite) noexcept {
    return std::getenv("KMD_FAST") ? 0 : setenv(name, value, overwrite);
}

namespace kimodo::detail {
// denoiser.cpp 裡有這個函式，但沒有寫進標頭檔。
std::expected<std::vector<float>, std::string> run_separated_cfg_denoiser_conditioned(
    const ggml_motion_weights &weights, std::span<const float> motion,
    std::span<const float> embedding, std::span<const float> observed,
    std::span<const float> observed_mask, float timestep, float heading,
    float text_weight, float constraint_weight, std::size_t frames);
}

namespace {
namespace fs = std::filesystem;
using namespace kimodo::detail;

std::vector<float> read_f32(const fs::path &path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("cannot open " + path.string());
    const auto bytes = static_cast<std::size_t>(in.tellg());
    if (bytes % sizeof(float)) throw std::runtime_error("not an F32 file: " + path.string());
    std::vector<float> v(bytes / sizeof(float));
    in.seekg(0);
    in.read(reinterpret_cast<char *>(v.data()), static_cast<std::streamsize>(bytes));
    if (!in) throw std::runtime_error("short read " + path.string());
    return v;
}
void write_f32(const fs::path &path, const float *data, std::size_t n) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char *>(data), static_cast<std::streamsize>(n * sizeof(float)));
    if (!out) throw std::runtime_error("cannot write " + path.string());
}
std::vector<std::string> split(const std::string &line) {
    std::vector<std::string> f;
    std::string s;
    std::istringstream in(line);
    while (std::getline(in, s, '\t')) f.push_back(s);
    return f;
}
template <class T> T need(std::expected<T, std::string> v) {
    if (!v) throw std::runtime_error(v.error());
    return std::move(*v);
}
void need(const std::expected<void, std::string> &v) {
    if (!v) throw std::runtime_error(v.error());
}
std::string one_line(std::string s) {
    for (char &c : s) if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    return s;
}

int encode(const char *text) {
    auto enc = need(llm_text_encoder::load(text));
    for (std::string line; std::getline(std::cin, line);) try {
        const auto f = split(line);
        if (f.size() != 2) throw std::runtime_error("encode needs PROMPT.txt and OUT.f32");
        std::ifstream in(f[0]);
        std::string prompt{std::istreambuf_iterator<char>(in), {}};
        if (prompt.empty()) throw std::runtime_error("empty prompt " + f[0]);
        const auto e = need(enc->encode(prompt));
        write_f32(f[1], e.data(), e.size());
        std::cout << "OK\n" << std::flush;
    } catch (const std::exception &e) { std::cout << "ERR\t" << one_line(e.what()) << '\n' << std::flush; }
    return 0;
}

int sample(const char *model) {
    auto w = need(ggml_motion_weights::load(model));
    const auto *sk = find_skeleton(w->skeleton_key());
    if (!sk) throw std::runtime_error("unknown skeleton");
    const std::size_t D = w->motion_dim();
    const auto gm = need(w->f32_values("stats.global_root.mean")), gs = need(w->f32_values("stats.global_root.std"));
    const auto bm = need(w->f32_values("stats.body.mean")), bs = need(w->f32_values("stats.body.std"));
    const auto scale = [](float s) { return std::sqrt(s * s + 1.e-5F); };
    for (std::string line; std::getline(std::cin, line);) try {
        const auto f = split(line);
        if (f.size() != 12) throw std::runtime_error("sample needs 12 fields");
        const auto seed = std::stoull(f[0]);
        const auto steps = static_cast<unsigned>(std::stoul(f[1]));
        const std::size_t T = std::stoul(f[2]);
        const float text_cfg = std::stof(f[3]), con_cfg = std::stof(f[4]), heading = std::stof(f[5]);
        const auto comma = f[6].find(',');
        const float pull = std::stof(f[6].substr(0, comma));
        const float root_pull = comma == std::string::npos ? pull : std::stof(f[6].substr(comma + 1));
        const auto release = static_cast<unsigned>(std::stoul(f[7]));
        const auto emb = read_f32(f[8]);
        if (emb.size() != 4096 || T < 2 || T > 300 || !steps) throw std::runtime_error("bad request");
        std::vector<float> obs(T * D, 0.F), mask(T * D, 0.F);
        if (f[9] != "-") {
            obs = read_f32(f[9]);
            mask = read_f32(f[10]);
            if (obs.size() != T * D || mask.size() != T * D) throw std::runtime_error("constraint size does not match frames");
            for (std::size_t t = 0; t < T; ++t) for (std::size_t d = 0; d < D; ++d) {
                float &v = obs[t * D + d];
                v = d < 5 ? (v - gm[d]) / scale(gs[d]) : (v - bm[d - 5]) / scale(bs[d - 5]);
            }
        }
        std::mt19937_64 rng(seed);
        std::normal_distribution<float> normal(0.F, 1.F);
        std::vector<float> x(T * D), next(T * D);
        for (float &v : x) v = normal(rng);
        const auto sched = need(make_cosine_schedule(1000, steps));
        for (unsigned i = steps; i-- > 0;) {
            auto clean = need(run_separated_cfg_denoiser_conditioned(*w, x, emb, obs, mask,
                static_cast<float>(sched.use_timesteps[i]), heading, text_cfg, con_cfg, T));
            if ((pull > 0.F || root_pull > 0.F) && i >= release)
                for (std::size_t k = 0; k < clean.size(); ++k) clean[k] += (k % D < 5 ? root_pull : pull) * mask[k] * (obs[k] - clean[k]);
            need(ddim_step(sched, i, x.data(), clean.data(), next.data(), x.size()));
            x.swap(next);
        }
        const auto dec = need(decode_motion(x, T, *sk, gm, gs, bm, bs));
        // 腳掌接觸（左踵、左趾、右踵、右趾）也留下來，之後鎖腳用。
        std::vector<float> contacts(T * 4);
        for (std::size_t t = 0; t < T; ++t) for (std::size_t c = 0; c < 4; ++c) {
            const std::size_t d = D - 4 + c;
            contacts[t * 4 + c] = x[t * D + d] * scale(bs[d - 5]) + bm[d - 5];
        }
        const fs::path out = f[11];
        fs::create_directories(out);
        write_f32(out / "root_positions.f32", dec.root_positions.data(), dec.root_positions.size());
        write_f32(out / "local_rotations_xyzw.f32", dec.local_xyzw.data(), dec.local_xyzw.size());
        write_f32(out / "contacts.f32", contacts.data(), contacts.size());
        std::cout << "OK\t" << T << '\t' << sk->joints() << '\n' << std::flush;
    } catch (const std::exception &e) { std::cout << "ERR\t" << one_line(e.what()) << '\n' << std::flush; }
    return 0;
}
} // namespace

int main(int argc, char **argv) try {
    const std::string mode = argc == 3 ? argv[1] : "";
    if (mode == "encode") return encode(argv[2]);
    if (mode == "sample") return sample(argv[2]);
    std::cerr << "usage: mooso-kimodo encode TEXT.gguf | mooso-kimodo sample MODEL.gguf   (requests on stdin)\n";
    return 2;
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
