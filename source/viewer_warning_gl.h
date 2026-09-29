#pragma once

#include "viewer_warning_upload.h"
#include <QtGui/QOpenGLContext>
#include <QtGui/QOpenGLExtraFunctions>
#include <QtGui/QWindow>
#include <array>
#include <cmath>

namespace NukeViewerWarningUpload {
// Keep this restriction separate from the API reader so the actual sampling
// boundary, rather than just a GL filter setting, has a regression test.
inline bool needsGuardRow(const std::array<float, 20>& vertices,
                          const std::array<float, 16>& transform,
                          const std::array<int, 4>& viewport, int width, int height) {
    if (width < 1 || height < 2 || viewport[2] < 1 || viewport[3] < 1) return false;
    if (transform[3] != 0 || transform[7] != 0 || transform[11] != 0 || transform[15] != 1)
        return false; // The observed Viewer shader is orthographic.
    const float uv[8] = {0, 0, 1, 0, 1, 1, 0, 1};
    std::array<double, 8> screen{};
    for (size_t i = 0; i < 4; ++i) {
        const float* v = &vertices[i * 5];
        if (v[2] != vertices[2]) return false;
        if (v[3] != uv[i * 2] || v[4] != uv[i * 2 + 1]) return false;
        double clip[4]{};
        for (size_t j = 0; j < 4; ++j)
            clip[j] = transform[j] * double(v[0]) + transform[j + 4] * double(v[1]) +
                      transform[j + 8] * double(v[2]) + transform[j + 12];
        if (!std::isfinite(clip[3]) || std::abs(clip[3]) < 1e-9) return false;
        screen[i * 2] = viewport[0] + (clip[0] / clip[3] + 1) * viewport[2] / 2;
        screen[i * 2 + 1] = viewport[1] + (1 - clip[1] / clip[3]) * viewport[3] / 2;
        if (!std::isfinite(screen[i * 2]) || !std::isfinite(screen[i * 2 + 1])) return false;
    }
    const auto close = [](double a, double b) { return std::abs(a - b) < 0.001; };
    const double left = screen[0], top = screen[1];
    return close(screen[2], screen[4]) && close(left, screen[6]) &&
        close(top, screen[3]) && close(screen[5], screen[7]) &&
        // Nuke rounds the physical width for fractional display scaling. It
        // can differ by a fraction of a pixel; vertical sampling must be 1:1.
        std::abs(screen[2] - left - width) < 0.5 && close(screen[5] - top, height) &&
        close(top - std::floor(top), 0.5) && left >= viewport[0] && top >= viewport[1] &&
        screen[2] <= viewport[0] + viewport[2] && screen[5] <= viewport[1] + viewport[3];
}

class GlMasks final {
public:
    using Upload = void (APIENTRY*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*);
    using Draw = void (APIENTRY*)(GLenum, GLint, GLsizei);
    PendingMasks pending;
#ifdef NUKE_LOCALIZER_PROBE_BUILD
    int uploadStage = 0;
    int drawStage = 0;
#endif

private:
    struct Api {
        void (APIENTRY* integer)(GLenum, GLint*) = nullptr;
        void (APIENTRY* parameter)(GLenum, GLenum, GLint*) = nullptr;
        void (APIENTRY* level)(GLenum, GLint, GLenum, GLint*) = nullptr;
        void (APIENTRY* attrib)(GLuint, GLenum, GLint*) = nullptr;
        void (APIENTRY* pointer)(GLuint, GLenum, void**) = nullptr;
        void (APIENTRY* bindBuffer)(GLenum, GLuint) = nullptr;
        void (APIENTRY* bufferSize)(GLenum, GLenum, GLint*) = nullptr;
        void (APIENTRY* bufferData)(GLenum, qptrdiff, qptrdiff, void*) = nullptr;
        void (APIENTRY* program)(GLuint, GLenum, GLint*) = nullptr;
        void (APIENTRY* activeUniform)(GLuint, GLuint, GLsizei, GLsizei*, GLint*, GLenum*, char*) = nullptr;
        GLint (APIENTRY* uniformLocation)(GLuint, const char*) = nullptr;
        void (APIENTRY* uniformFloat)(GLuint, GLint, GLfloat*) = nullptr;
        void (APIENTRY* uniformInt)(GLuint, GLint, GLint*) = nullptr;

        bool load(QOpenGLContext* context) {
#define LOAD_GL(member, name) member = reinterpret_cast<decltype(member)>(context->getProcAddress(name))
            LOAD_GL(integer, "glGetIntegerv"); LOAD_GL(parameter, "glGetTexParameteriv");
            LOAD_GL(level, "glGetTexLevelParameteriv"); LOAD_GL(attrib, "glGetVertexAttribiv");
            LOAD_GL(pointer, "glGetVertexAttribPointerv"); LOAD_GL(bindBuffer, "glBindBuffer");
            LOAD_GL(bufferSize, "glGetBufferParameteriv"); LOAD_GL(bufferData, "glGetBufferSubData");
            LOAD_GL(program, "glGetProgramiv"); LOAD_GL(activeUniform, "glGetActiveUniform");
            LOAD_GL(uniformLocation, "glGetUniformLocation"); LOAD_GL(uniformFloat, "glGetUniformfv");
            LOAD_GL(uniformInt, "glGetUniformiv");
#undef LOAD_GL
            return integer && parameter && level && attrib && pointer && bindBuffer && bufferSize &&
                bufferData && program && activeUniform && uniformLocation && uniformFloat && uniformInt;
        }
        GLint value(GLenum name) const { GLint result = 0; integer(name, &result); return result; }
        bool packedCpuRgba() const {
            return value(GL_PIXEL_UNPACK_BUFFER_BINDING) == 0 && value(GL_UNPACK_ROW_LENGTH) == 0 &&
                value(GL_UNPACK_SKIP_ROWS) == 0 && value(GL_UNPACK_SKIP_PIXELS) == 0 &&
                value(GL_UNPACK_ALIGNMENT) == 4 && value(GL_UNPACK_SWAP_BYTES) == 0 &&
                value(GL_UNPACK_LSB_FIRST) == 0 && value(GL_ACTIVE_TEXTURE) == GL_TEXTURE0;
        }
    };
    struct Texture {
        QPointer<QOpenGLContext> context;
        QPointer<QWindow> surface;
        GLuint id = 0;
        QImage padded;
        quint64 created = 0;
    };
    std::deque<Texture> textures_;

    void prune(quint64 now) {
        pending.expire(now);
        textures_.erase(std::remove_if(textures_.begin(), textures_.end(), [now](const Texture& t) {
            return !t.context || !t.surface || now < t.created || now - t.created > 250;
        }), textures_.end());
    }
    static bool geometry(const Api& api, const QImage& image, int* reason) {
        if (reason) *reason = 10;
        if (api.value(GL_SAMPLER_BINDING) != 0) return false; // A sampler can override texture filtering.
        GLint min = 0, mag = 0, w = 0, h = 0, wrap = 0;
        api.parameter(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &min);
        api.parameter(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, &mag);
        api.parameter(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, &wrap);
        api.level(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
        api.level(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
        if (min != GL_NEAREST || mag != GL_NEAREST || wrap != GL_CLAMP_TO_EDGE ||
            w != image.width() || h + 1 != image.height()) return false;
        if (reason) *reason = 11;
        GLint buffers[2]{};
        for (GLuint index = 0; index < 2; ++index) {
            GLint enabled = 0, size = 0, type = 0, stride = 0;
            void* pointer = nullptr;
            api.attrib(index, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &enabled);
            api.attrib(index, GL_VERTEX_ATTRIB_ARRAY_SIZE, &size);
            api.attrib(index, GL_VERTEX_ATTRIB_ARRAY_TYPE, &type);
            api.attrib(index, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &stride);
            api.attrib(index, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &buffers[index]);
            api.pointer(index, GL_VERTEX_ATTRIB_ARRAY_POINTER, &pointer);
            // normalized affects integer/fixed-point conversion only. The
            // native Viewer sets it even for these GL_FLOAT attributes.
            if (!enabled || size != (index == 0 ? 3 : 2) || type != GL_FLOAT || stride != 20 ||
                quintptr(pointer) != (index == 0 ? 0u : 12u)) return false;
        }
        if (!buffers[0] || buffers[0] != buffers[1]) return false;
        if (reason) *reason = 12;
        const GLint program = api.value(GL_CURRENT_PROGRAM);
        GLint uniforms = 0;
        if (!program) return false;
        api.program(GLuint(program), GL_ACTIVE_UNIFORMS, &uniforms);
        if (uniforms != 2) return false;
        bool matrixFound = false, samplerFound = false;
        for (GLuint i = 0; i < 2; ++i) {
            char name[64]{}; GLint size = 0; GLenum type = 0;
            api.activeUniform(GLuint(program), i, 64, nullptr, &size, &type, name);
            matrixFound |= std::strcmp(name, "transform") == 0 && size == 1 && type == GL_FLOAT_MAT4;
            samplerFound |= std::strcmp(name, "textImage") == 0 && size == 1 && type == GL_SAMPLER_2D;
        }
        if (!matrixFound || !samplerFound) return false;
        if (reason) *reason = 13;
        const GLint matrixLocation = api.uniformLocation(GLuint(program), "transform");
        const GLint samplerLocation = api.uniformLocation(GLuint(program), "textImage");
        GLint sampler = -1;
        if (matrixLocation < 0 || samplerLocation < 0) return false;
        api.uniformInt(GLuint(program), samplerLocation, &sampler);
        if (sampler != 0) return false;
        if (reason) *reason = 14;
        std::array<float, 16> transform{};
        std::array<int, 4> viewport{};
        api.uniformFloat(GLuint(program), matrixLocation, transform.data());
        api.integer(GL_VIEWPORT, viewport.data());
        const GLint oldBuffer = api.value(GL_ARRAY_BUFFER_BINDING);
        api.bindBuffer(GL_ARRAY_BUFFER, GLuint(buffers[0]));
        GLint bytes = 0; api.bufferSize(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &bytes);
        std::array<float, 20> vertices{};
        if (bytes >= int(sizeof(vertices))) api.bufferData(GL_ARRAY_BUFFER, 0, sizeof(vertices), vertices.data());
        api.bindBuffer(GL_ARRAY_BUFFER, GLuint(oldBuffer));
        if (reason) *reason = 15;
        return bytes >= int(sizeof(vertices)) && needsGuardRow(vertices, transform, viewport, w, h);
    }

public:
    void clear() { pending.clear(); textures_.clear(); }
    bool hasTextures() const { return !textures_.empty(); }
    bool hasWork(quint64 now) { prune(now); return pending.size() || !textures_.empty(); }

    void uploaded(QOpenGLContext* context, QWindow* surface, GLenum target, GLint level,
                  GLint internal, GLsizei width, GLsizei height, GLint border, GLenum format,
                  GLenum type, const void* bytes, quint64 now) {
        prune(now);
#ifdef NUKE_LOCALIZER_PROBE_BUILD
        uploadStage = 1;
#endif
        if (!pending.size() && textures_.empty()) return;
        if (!context || !surface || context->isOpenGLES() || context->format().majorVersion() < 3 ||
            (context->format().majorVersion() == 3 && context->format().minorVersion() < 3) ||
            std::abs(surface->devicePixelRatio() - 1.5) > 0.001)
            return;
        Api api;
        if (!api.load(context)) return;
#ifdef NUKE_LOCALIZER_PROBE_BUILD
        uploadStage = 2;
#endif
        const GLuint texture = GLuint(api.value(GL_TEXTURE_BINDING_2D));
        // A reused texture name must never retain an earlier authorization.
        textures_.erase(std::remove_if(textures_.begin(), textures_.end(), [context, texture](const Texture& t) {
            return t.context == context && t.id == texture;
        }), textures_.end());
        if (!texture || target != GL_TEXTURE_2D || level != 0 || internal != GL_RGBA || border != 0 ||
            format != GL_RGBA || type != GL_UNSIGNED_BYTE || !api.packedCpuRgba()) return;
#ifdef NUKE_LOCALIZER_PROBE_BUILD
        uploadStage = 3;
#endif
        QImage padded = pending.take(context, surface, width, height, bytes, now);
        if (padded.isNull()) return;
#ifdef NUKE_LOCALIZER_PROBE_BUILD
        uploadStage = 4;
#endif
        if (textures_.size() == 8) textures_.pop_front();
        textures_.push_back({context, surface, texture, std::move(padded), now});
    }

    bool draw(QOpenGLContext* context, QWindow* surface, GLenum mode, GLint first, GLsizei count,
              quint64 now, Upload upload, Draw original, bool& drawIssued) {
        prune(now);
#ifdef NUKE_LOCALIZER_PROBE_BUILD
        drawStage = 1;
#endif
        if (textures_.empty()) return false;
        if (!context || !surface || !upload || !original || mode != GL_TRIANGLE_FAN || first != 0 || count != 4 ||
            std::abs(surface->devicePixelRatio() - 1.5) > 0.001) return false;
        Api api; if (!api.load(context)) return false;
#ifdef NUKE_LOCALIZER_PROBE_BUILD
        drawStage = 2;
#endif
        const GLuint texture = GLuint(api.value(GL_TEXTURE_BINDING_2D));
        for (auto it = textures_.begin(); it != textures_.end(); ++it) {
            if (it->context != context || it->surface != surface || it->id != texture) continue;
            QImage padded = std::move(it->padded);
            textures_.erase(it);
            int* reason = nullptr;
#ifdef NUKE_LOCALIZER_PROBE_BUILD
            drawStage = 3;
            reason = &drawStage;
#endif
            if (!api.packedCpuRgba() || !geometry(api, padded, reason)) return false;
            upload(GL_TEXTURE_2D, 0, GL_RGBA, padded.width(), padded.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, padded.constBits());
            struct RestoreTexture {
                Upload upload;
                const QImage& image;
                ~RestoreTexture() {
                    upload(GL_TEXTURE_2D, 0, GL_RGBA, image.width(), image.height() - 1, 0,
                        GL_RGBA, GL_UNSIGNED_BYTE, image.constScanLine(1));
                }
            } restore{upload, padded};
            drawIssued = true;
            original(mode, first, count);
            // RAII restores the exact original texture before the host reuses it.
            return true;
        }
        return false;
    }
};
} // namespace NukeViewerWarningUpload
