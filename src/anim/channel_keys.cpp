#include "anim/channel_keys.h"

#include <algorithm>
#include <cmath>

namespace anim {
namespace {

// format.md section 9: CUBICSPLINE is resampled at this rate.
constexpr float kResampleRate = 60.0f;

// Cubic Hermite spline of glTF 2.0 appendix C between keys k and k + 1.
void EvaluateCubic(const std::vector<float>& output, const std::vector<float>& times, size_t k,
                   float time, size_t components, float* out) {
    const float span = times[k + 1] - times[k];
    const float s = (time - times[k]) / span;
    const float s2 = s * s;
    const float s3 = s2 * s;
    const float* from = output.data() + (3 * k + 1) * components;
    const float* outTangent = output.data() + (3 * k + 2) * components;
    const float* inTangent = output.data() + (3 * (k + 1)) * components;
    const float* to = output.data() + (3 * (k + 1) + 1) * components;
    for (size_t c = 0; c < components; ++c) {
        out[c] = (2 * s3 - 3 * s2 + 1) * from[c] + span * (s3 - 2 * s2 + s) * outTangent[c] +
                 (-2 * s3 + 3 * s2) * to[c] + span * (s3 - s2) * inTangent[c];
    }
}

void Normalise(float* q) {
    const float length = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (length > 0.0f) {
        for (int i = 0; i < 4; ++i) {
            q[i] /= length;
        }
    }
}

void Resample(const std::vector<float>& times, const std::vector<float>& output,
              size_t components, ChannelKeys& keys) {
    const float first = times.front();
    const float last = times.back();
    size_t k = 0;
    for (int n = 0;; ++n) {
        const float time = std::min(first + static_cast<float>(n) / kResampleRate, last);
        while (k + 2 < times.size() && times[k + 1] <= time) {
            ++k;
        }
        keys.times.push_back(time);
        const size_t at = keys.values.size();
        keys.values.resize(at + components);
        if (times.size() == 1) {
            std::copy_n(output.data() + components, components, keys.values.data() + at);
        } else {
            EvaluateCubic(output, times, k, time, components, keys.values.data() + at);
        }
        if (components == 4) {
            Normalise(keys.values.data() + at);
        }
        if (time >= last) {
            break;
        }
    }
}

// The key at or before the time, and the blend towards the next one.
size_t Locate(const ChannelKeys& keys, float time, float& blend, bool& exact) {
    const auto upper = std::upper_bound(keys.times.begin(), keys.times.end(), time);
    exact = false;
    blend = 0.0f;
    if (upper == keys.times.begin()) {
        exact = true;
        return 0;
    }
    const size_t k = static_cast<size_t>(upper - keys.times.begin()) - 1;
    if (keys.times[k] == time || k + 1 == keys.times.size() || keys.step) {
        exact = true;
        return k;
    }
    blend = (time - keys.times[k]) / (keys.times[k + 1] - keys.times[k]);
    return k;
}

}  // namespace

bool ReadChannel(const cgltf_animation_sampler& sampler, size_t components, ChannelKeys& keys,
                 std::string& error) {
    const cgltf_accessor* input = sampler.input;
    const cgltf_accessor* output = sampler.output;
    const bool cubic = sampler.interpolation == cgltf_interpolation_type_cubic_spline;
    if (!input || !output || input->count == 0 ||
        output->count != input->count * (cubic ? 3 : 1) ||
        cgltf_num_components(output->type) != components) {
        error = "a sampler's input and output do not match";
        return false;
    }
    std::vector<float> times(input->count);
    for (cgltf_size i = 0; i < input->count; ++i) {
        cgltf_accessor_read_float(input, i, &times[i], 1);
        if (!std::isfinite(times[i]) || (i > 0 && times[i] <= times[i - 1])) {
            error = "sampler key times do not increase";
            return false;
        }
    }
    std::vector<float> values(output->count * components);
    for (cgltf_size i = 0; i < output->count; ++i) {
        cgltf_accessor_read_float(output, i, values.data() + i * components, components);
    }
    keys.components = components;
    if (cubic) {
        Resample(times, values, components, keys);
        return true;
    }
    keys.step = sampler.interpolation == cgltf_interpolation_type_step;
    keys.times = std::move(times);
    keys.values = std::move(values);
    return true;
}

std::vector<float> MergedTimes(const ChannelKeys* a, const ChannelKeys* b) {
    std::vector<float> times;
    if (a) {
        times = a->times;
    }
    if (b && b->times != times) {
        times.insert(times.end(), b->times.begin(), b->times.end());
        std::sort(times.begin(), times.end());
        times.erase(std::unique(times.begin(), times.end()), times.end());
    }
    return times;
}

void SampleRotation(const ChannelKeys& keys, float time, float* out) {
    float blend = 0.0f;
    bool exact = false;
    const size_t k = Locate(keys, time, blend, exact);
    const float* a = keys.values.data() + k * 4;
    if (exact) {
        std::copy_n(a, 4, out);
        return;
    }
    const float* b = a + 4;
    float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    const float sign = dot < 0.0f ? -1.0f : 1.0f;
    dot = std::min(std::fabs(dot), 1.0f);
    float wa = 1.0f - blend;
    float wb = blend;
    if (dot < 0.9995f) {
        const float angle = std::acos(dot);
        const float sine = std::sin(angle);
        wa = std::sin((1.0f - blend) * angle) / sine;
        wb = std::sin(blend * angle) / sine;
    }
    for (int i = 0; i < 4; ++i) {
        out[i] = wa * a[i] + wb * sign * b[i];
    }
    Normalise(out);
}

void SampleVector(const ChannelKeys& keys, float time, float* out) {
    float blend = 0.0f;
    bool exact = false;
    const size_t k = Locate(keys, time, blend, exact);
    const float* a = keys.values.data() + k * 3;
    for (int i = 0; i < 3; ++i) {
        out[i] = exact ? a[i] : a[i] + (a[i + 3] - a[i]) * blend;
    }
}

}  // namespace anim
