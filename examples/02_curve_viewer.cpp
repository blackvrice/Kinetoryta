// 2. Animation Curve Viewer — 이징 · 키프레임 곡선을 샘플링해 SVG 로 쓴다 (렌더러 없이 브라우저로 본다).
//    kinetoryta_example_curve_viewer [out.svg]
#include "common/ExampleRig.hpp"

#include <fstream>

#include <kinetoryta/curve/Curve.hpp>
#include <kinetoryta/curve/CurveOps.hpp>
#include <kinetoryta/curve/Easing.hpp>

using namespace kinetoryta;

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : "curves.svg";
    std::ofstream svg(path);
    const Easing shown[] = {Easing::Linear,     Easing::EaseInOut, Easing::CubicOut, Easing::ElasticOut,
                            Easing::BounceOut,  Easing::BackInOut, Easing::ExpoIn,   Easing::CircInOut};
    const char* names[] = {"Linear", "EaseInOut", "CubicOut", "ElasticOut", "BounceOut", "BackInOut", "ExpoIn", "CircInOut"};
    svg << "<svg xmlns='http://www.w3.org/2000/svg' width='840' height='460' font-family='sans-serif' font-size='12'>\n";
    for (int i = 0; i < 8; ++i) {
        const int ox = 10 + (i % 4) * 205, oy = 10 + (i / 4) * 220;
        svg << "<rect x='" << ox << "' y='" << oy << "' width='190' height='190' fill='none' stroke='#ccc'/>\n";
        svg << "<text x='" << ox + 5 << "' y='" << oy + 15 << "'>" << names[i] << "</text>\n<polyline fill='none' stroke='#36c' points='";
        const Ease e(shown[i]);
        for (int k = 0; k <= 100; ++k) {
            const f32 t = static_cast<f32>(k) / 100.f;
            svg << static_cast<f32>(ox + 20) + t * 150 << ',' << static_cast<f32>(oy + 170) - e(t) * 120 << ' ';
        }
        svg << "'/>\n";
    }
    svg << "</svg>\n";
    std::printf("wrote %s\n", path);

    // 키프레임 곡선: 자동 접선 · 가중 접선 · 외삽 · 굽기 (bake) · 단순화
    Curve<f32> c;
    c.addKey(0.f, 0.f);
    c.addKey(1.f, 1.f);
    c.addKey(2.f, 0.5f);
    c.postExtrapolation = Extrapolation::Cycle;
    for (f32 t = 0.f; t <= 4.f; t += 0.5f) {
        std::printf("curve(%.1f) = %.3f\n", t, c.evaluate(t));
    }
    EXAMPLE_CHECK(std::abs(c.evaluate(3.f) - c.evaluate(1.f)) < 1e-5f); // 주기 2
    return 0;
}
