#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace GakuMotion::live_aspect
{
    using Projection = std::array<float, 16>;

    inline bool ProjectionMatchesAspect(const Projection& projection, float aspect)
    {
        for (float value : projection)
            if (!std::isfinite(value)) return false;
        return projection[0] > 0 && projection[5] > 0 &&
            std::abs(projection[5] / projection[0] - aspect) < 0.005f;
    }

    inline float PhysicalVerticalScale(float focalLength, float sensorHeight)
    {
        if (!std::isfinite(focalLength) || !std::isfinite(sensorHeight) ||
            focalLength <= 0.f || sensorHeight <= 0.f) return 0.f;
        const float scale = 2.f * focalLength / sensorHeight;
        return std::isfinite(scale) ? scale : 0.f;
    }

    // Only retain Unity IDs and equality tokens across render passes. A video
    // cut can switch RawImages while keeping the same parent Canvas.
    class MovieCanvases
    {
        struct Entry { int id; uintptr_t identity; bool aligned{}; };
        std::vector<Entry> entries;
    public:
        struct Binding { void* canvas{}; int mode{}; void* camera{}; bool active{}; };

        void Clear() { entries.clear(); }
        size_t Size() const { return entries.size(); }

        void Add(int id, void* canvas)
        {
            if (!id || !canvas) return;
            for (const auto& entry : entries) if (entry.id == id) return;
            entries.push_back({id, reinterpret_cast<uintptr_t>(canvas)});
        }

        // Re-evaluate the camera binding on both edges. On release only the
        // canvases updated by this pass may follow the restored projection.
        template<class Lookup, class Align>
        unsigned Sync(void* camera, bool release, Lookup lookup, Align align)
        {
            unsigned updated = 0;
            for (auto& entry : entries) {
                if (release != entry.aligned) continue;
                entry.aligned = false;
                const Binding current = lookup(entry.id);
                constexpr int screenSpaceCamera = 1;
                if (!camera || current.camera != camera || !current.active || current.mode != screenSpaceCamera ||
                    reinterpret_cast<uintptr_t>(current.canvas) != entry.identity || !align(current.canvas)) continue;
                entry.aligned = !release;
                ++updated;
            }
            return updated;
        }
    };

    struct LensSample
    {
        float focal{};
        std::array<float,2> sensor{};

        float Aspect() const { return sensor[1] > 0.f ? sensor[0] / sensor[1] : 0.f; }
        float Vertical() const { return PhysicalVerticalScale(focal, sensor[1]); }

        bool MatchesNative(const Projection& before, float native) const
        {
            return ProjectionMatchesAspect(before,native) && std::abs(Aspect()-native)<.005f &&
                Vertical()>0.f && std::abs(Vertical()-before[5])<.005f;
        }
    };

    inline bool ExpandLiveCameraProjection(Projection& projection, float cameraAspect,
        float originalAspect, float outputAspect, const LensSample& lens = {})
    {
        if (!std::isfinite(originalAspect) || !std::isfinite(outputAspect) ||
            outputAspect <= 0.f || originalAspect <= outputAspect) return false;
        const bool wideCamera = std::abs(cameraAspect - originalAspect) < 0.005f;
        const bool wideMatrix = ProjectionMatchesAspect(projection, originalAspect);
        if (wideCamera ? !wideMatrix : !(std::abs(cameraAspect - outputAspect) < .005f)) return false;
        if (!wideMatrix && !ProjectionMatchesAspect(projection, outputAspect)) return false;

        // A wide matrix already has the right horizontal framing. Once Unity
        // switches the sensor too, the projection can briefly use a default FOV
        // while the live focal length keeps animating. Never cache that ratio.
        const float sourceAspect = wideMatrix ? projection[5] / projection[0] : originalAspect;
        const float vertical = lens.Vertical();
        const bool liveSensor = std::abs(lens.Aspect()-originalAspect)<.005f ||
            std::abs(lens.Aspect()-outputAspect)<.005f;
        const float x = wideMatrix ? projection[0] :
            (liveSensor && vertical > 0.f ? vertical : projection[5]) / sourceAspect;
        const float y = x * outputAspect;
        if (!(x > 0.f && y > 0.f) || !std::isfinite(x) || !std::isfinite(y)) return false;
        projection[0] = x;
        projection[5] = y;
        // Unity column-major. Keep horizontal offsets and the optical center
        // in pixels while the viewport grows equally above and below it.
        projection[9] *= outputAspect / sourceAspect;
        projection[13] *= outputAspect / sourceAspect;
        return true;
    }
}
