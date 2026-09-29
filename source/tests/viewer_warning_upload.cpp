#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "../viewer_warning_gl.h"
#include <iostream>

int main() {
    using namespace NukeViewerWarningUpload;
    int failures = 0;
    const auto check = [&](bool pass, const char* name) {
        std::cout << (pass ? "PASS: " : "FAIL: ") << name << '\n';
        if (!pass) ++failures;
    };
    QObject context, surface, other;
    QImage image(400, 20, QImage::Format_RGBA8888);
    image.fill(Qt::transparent);
    for (int y = 1; y < 19; ++y) for (int x = 0; x < 400; ++x)
        image.setPixelColor(x, y, QColor(255, 255, 255, (x * 37 + y * 29) % 256));
    const QImage original = image.copy();
    PendingMasks pending;
    check(pending.remember(&context, &surface, image, 100), "bounded RGBA warning mask accepted");
    check(pending.take(&other, &surface, 400, 20, image.constBits(), 101).isNull() &&
          pending.take(&context, &other, 400, 20, image.constBits(), 101).isNull(),
          "context and surface both belong to the authorizing draw");
    QImage changed = image.copy(); changed.setPixelColor(4, 4, Qt::black);
    check(pending.take(&context, &surface, 400, 20, changed.constBits(), 101).isNull() &&
          pending.take(&context, &surface, 399, 20, image.constBits(), 101).isNull(),
          "content and exact dimensions must match");
    QImage padded = pending.take(&context, &surface, 400, 20, image.constBits(), 101);
    check(padded.width() == 400 && padded.height() == 21 &&
          std::memcmp(padded.constScanLine(1), image.constBits(), size_t(image.sizeInBytes())) == 0 &&
          std::memcmp(padded.constScanLine(0), image.constScanLine(19), size_t(image.bytesPerLine())) == 0 &&
          image == original, "guard row preserves every source byte and caller image");
    check(pending.take(&context, &surface, 400, 20, image.constBits(), 102).isNull(), "mask consumed once");
    pending.remember(&context, &surface, image, 200);
    check(pending.take(&context, &surface, 400, 20, image.constBits(), 451).isNull(), "stale mask expires");
    pending.remember(&context, &surface, image, 500);
    check(pending.take(&context, &surface, 400, 20, image.constBits(), 499).isNull(), "backward clock does not retain mask");
    for (int i = 0; i < 20; ++i) pending.remember(&context, &surface, image, 600);
    check(pending.size() == 8, "pending mask storage is capped");
    pending.clear();
    image.setPixelColor(0, 0, Qt::white);
    check(!pending.remember(&context, &surface, image, 700), "nontransparent first row rejected");
    image = original.copy(); image.setPixelColor(0, 19, Qt::white);
    check(!pending.remember(&context, &surface, image, 700), "nontransparent last row rejected");
    image = original.copy(); image.setDevicePixelRatio(1.5);
    check(!pending.remember(&context, &surface, image, 700) &&
          !pending.remember(&context, &surface, original.convertToFormat(QImage::Format_ARGB32), 700),
          "different DPR and channel layout rejected");
    image = original.copy(); pending.remember(&context, &surface, image, 800);
    image.setPixelColor(3, 3, Qt::red);
    check(!pending.take(&context, &surface, 400, 20, original.constBits(), 801).isNull(),
          "snapshot survives host mutation without changing host image");

    const std::array<float, 20> vertices{{381,5.6666669845581055f,0,0,0,
        647.6666259765625f,5.6666669845581055f,0,1,0,
        647.6666259765625f,19,0,1,1,381,19,0,0,1}};
    std::array<float, 16> transform{{0.0019286402966827154f,0,0,0,0,-0.005076142027974129f,0,0,0,0,-1,0,-1,1,0,1}};
    const std::array<int,4> viewport{{0,0,1556,591}};
    check(needsGuardRow(vertices, transform, viewport, 400, 20), "measured Nuke quad has vertical texel-boundary sampling");
    auto centered = transform; centered[13] -= 1.0f / 591.0f;
    check(!needsGuardRow(vertices, centered, viewport, 400, 20), "normal texel-center sampling remains unchanged");
    auto scaled = transform; scaled[5] *= 1.5f;
    check(!needsGuardRow(vertices, scaled, viewport, 400, 20), "scaled glyph image remains unchanged");
    auto perspective = transform; perspective[3] = 0.001f;
    check(!needsGuardRow(vertices, perspective, viewport, 400, 20), "perspective interpolation remains unchanged");
    auto reversed = vertices; reversed[4] = 1;
    check(!needsGuardRow(reversed, transform, viewport, 400, 20), "different UV mapping remains unchanged");
    auto rotated = vertices; rotated[6] += 1;
    check(!needsGuardRow(rotated, transform, viewport, 400, 20), "non-axis-aligned quad remains unchanged");
    return failures ? 1 : 0;
}
