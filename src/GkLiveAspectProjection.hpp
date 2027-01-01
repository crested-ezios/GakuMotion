#pragma once
#include <array>
#include <cmath>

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
