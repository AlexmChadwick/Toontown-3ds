#pragma once
#include <cstdint>
#include <cstring>
namespace tt::render {
// Citro3D rows are stored w,z,y,x. This is world * dequantize, with no
// general 4x4 multiply: dequantize has only a diagonal and translation.
inline void dequantizeWorld(float out[16], const float world[16], const float scale[3], const float offset[3]) {
    for (int row = 0; row < 4; ++row) {
        const float* w = world + row * 4;
        float* q = out + row * 4;
        q[0] = w[3] * offset[0] + w[2] * offset[1] + w[1] * offset[2] + w[0];
        q[1] = w[1] * scale[2];
        q[2] = w[2] * scale[1];
        q[3] = w[3] * scale[0];
    }
}
// Valid only between beginWorld/endWorld. External citro2d draws invalidate it.
// Keep draw order: alpha surfaces and depth-biased facial layers are never sorted.
struct BatchState {
    const void* texture = nullptr;
    bool geometryValid = false;
    const void* geometry = nullptr;
    const void* frameA = nullptr;
    const void* frameB = nullptr;
    bool bindGeometry(const void* next) {
        if (geometryValid && geometry == next)
            return false;
        geometry = next;
        geometryValid = true;
        return true;
    }
    // The renderer invalidates geometry on every static/morph mode switch.
    bool bindMorph(const void* next, const void* a, const void* b) {
        if (geometryValid && geometry == next && frameA == a && frameB == b)
            return false;
        geometry = next;
        frameA = a;
        frameB = b;
        geometryValid = true;
        return true;
    }
    bool textureValid = false;
    bool uvShiftValid = false;
    float uvShift[2] = {};
    bool uploadUvShift(const float* next) {
        if (uvShiftValid && uvShift[0] == next[0] && uvShift[1] == next[1])
            return false;
        uvShift[0] = next[0];
        uvShift[1] = next[1];
        uvShiftValid = true;
        return true;
    }
    bool tintValid = false;
    bool baseTintActive = false;
    float tint[4] = {};
    int blend = -1;
    int layer = -1;
    int cull = -1;
    bool bindTexture(const void* next) {
        if (textureValid && texture == next)
            return false;
        texture = next;
        textureValid = true;
        return true;
    }
    bool uploadTint(const float* next, bool base = false) {
        // Only Renderer owns the base colour and invalidates this hint
        // on every write. Actor palettes can change at the same address.
        if (base && tintValid && baseTintActive) return false;
        baseTintActive = base;
        // Four exact words avoid a libc memcmp in every material batch.
        // memcpy of one word inlines without float aliasing or conversion.
        const auto bits = [](const float& value) {
            std::uint32_t word;
            static_assert(sizeof(word) == sizeof(value));
            std::memcpy(&word, &value, sizeof(word));
            return word;
        };
        if (tintValid && bits(tint[0]) == bits(next[0]) && bits(tint[1]) == bits(next[1]) &&
            bits(tint[2]) == bits(next[2]) && bits(tint[3]) == bits(next[3]))
            return false;
        std::memcpy(tint, next, sizeof(tint));
        tintValid = true;
        return true;
    }
};
} // namespace tt::render
