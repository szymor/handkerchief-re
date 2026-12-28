// fuzz SECONDS SEED OUT FILE.HDK...: damages the original's saves in many ways; each must be refused or play on for a while.
#include "common.h"
using namespace hdk;
int main(int n, char** v)
{
    std::mt19937 r(unsigned(atoi(v[2])));
    Assets as(game_dir());
    std::vector<Bytes> files;
    for (int i = 4; i < n; ++i) files.push_back(read_file(v[i]));
    const std::string tmp = std::string(v[3]) + "/fuzz.tmp", last = std::string(v[3]) + "/fuzz.last";
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(atoi(v[1]));
    int refused = 0, played = 0;
    std::map<std::string, int> why;
    double worst = 0;
    Canvas c;
    while (std::chrono::steady_clock::now() < end) {
        Bytes d = files[r() % files.size()];
        for (int k = 1 + int(r() % 3); k--;) {
            const size_t at = r() % d.size();
            switch (r() % 5) {
                case 0:
                    d[at] ^= uint8_t(1 << r() % 8);
                    break;
                case 1:
                    d[at] = uint8_t(r());
                    break;
                case 2:
                    for (size_t i = 0; i < 4 && at + i < d.size(); ++i) d[at + i] = r() & 1 ? 0xff : 0x7f;
                    break;
                case 3:
                    if (r() % 4 == 0)
                        d.resize(at + 1);
                    else
                        d[at] = 0;
                    break;
                default:
                    if (at + 4 < d.size()) {
                        const uint32_t x = r() % 3 ? r() % 40 : r();
                        std::copy_n(reinterpret_cast<const uint8_t*>(&x), 4, d.begin() + long(at));
                    }
            }
        }
        {
            std::ofstream o(last, std::ios::binary);
            o.write(reinterpret_cast<char*>(d.data()), long(d.size()));
        }
        std::error_code e;
        std::filesystem::rename(last, tmp, e);
        const auto t0 = std::chrono::steady_clock::now();
        try {
            Machine m(as.exe);
            SoundQueue q;
            auto p = Import::load(read_save(tmp, as.root), as, m, q);
            for (int t = 0; t < 40; ++t) p->step(c, t & 8 ? uint32_t(r() & 0xff) : 0), q.take(), m.present();
            try {
                Machine m2(as.exe);
                SoundQueue q2;
                Snapshot::load(Snapshot::save(*p), as, m2, q2);
            } catch (const FormatError& x) {
                ++why[std::string("own save: ") + x.what()];
            }
            ++played;
        } catch (const FormatError& x) {
            ++refused;
        }
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        if (s > worst) worst = s;
    }
    printf("played %d refused %d slowest %.2f s\n", played, refused, worst);
    for (auto& [w, k] : why) printf("  %d %s\n", k, w.c_str());
    return why.empty() && refused && played ? 0 : 1;
}
