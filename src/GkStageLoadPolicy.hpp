#pragma once

#include "GkInjectionPolicy.hpp"
#include "../include/GakuStageApi.h"
#include <string>
#include <string_view>

namespace GakuMotion::stage_load
{
    // Independent venues replace the active room, not the Photography presenter.
    // Additive bundles leave the original room active and use normal admission.
    inline bool MatchesVenue(const injection::OwnerSnapshot& owner, std::string_view presenter,
        std::string_view active, bool ownsBackground, const GakuStageStatusSnapshot& stage) noexcept
    {
        return ownsBackground && owner.AllowedContext() == injection::Context::Photography &&
            presenter == "Photography" && stage.apiVersion == kGakuStageApiVersion && stage.enabled &&
            stage.sourceKind == GAKU_STAGE_SOURCE_NATIVE_LIVE &&
            (stage.mountStatus == GAKU_STAGE_STATUS_LOADING || stage.mountStatus == GAKU_STAGE_STATUS_LOADED) &&
            !active.empty() && active.size() < sizeof(stage.activeStageId) &&
            stage.activeStageId[active.size()] == 0 &&
            active == std::string_view(stage.activeStageId, active.size());
    }
    inline bool IsTarget(std::string_view key) noexcept
    {
        return key == "env_3d_live_all001-00-noon" ||
            key == "env_3d_prod_hifstage-00-00-noon" ||
            key == "env_3d_live_courtyard-00-00-noon";
    }

    // A rewritten resource-name request is not proof of a completed load.
    // Admission additionally requires the exact live owner and Active Scene.
    // No managed object or asynchronous operation is retained here.
    struct Receipt
    {
        injection::OwnerSnapshot owner;
        std::string target;

        std::string nativeKey;
        injection::OwnerSnapshot nativeOwner;
        void Clear() { owner = {}; target.clear(); nativeKey.clear(); nativeOwner = {}; }
        void RecordNative(const injection::OwnerSnapshot& current, std::string_view key)
        {
            if (current.AllowedContext() != injection::Context::Photography ||
                !(key.starts_with("env_3d_photo_") || key.starts_with("env_3d_adv_"))) return;
            nativeOwner = current;
            nativeKey = key;
        }
        bool Record(const injection::OwnerSnapshot& current, std::string_view key)
        {
            if (current.AllowedContext() != injection::Context::Photography || !IsTarget(key)) return false;
            owner = current;
            target = key;
            return true;
        }
        void Observe(const injection::OwnerSnapshot& current, bool ownerUnloaded = false)
        {
            if (ownerUnloaded) { Clear(); return; }
            if (!current.Valid()) return;
            if (!owner.SameOwner(current)) { owner = {}; target.clear(); }
            if (!nativeOwner.SameOwner(current)) { nativeOwner = {}; nativeKey.clear(); }
        }
        injection::Context Context(std::string_view activeScene, std::string_view presenterScene,
            const injection::OwnerSnapshot& current) const noexcept
        {
            const auto native = injection::PreviewContext(activeScene, presenterScene, current);
            if (native != injection::Context::Unknown) return native;
            if (!nativeKey.empty() && nativeKey == activeScene && presenterScene == "Photography" &&
                nativeOwner.SameOwner(current)) return injection::Context::Photography;
            return !target.empty() && IsTarget(target) && activeScene == target &&
                presenterScene == "Photography" && owner.SameOwner(current) &&
                current.role == injection::OwnerRole::Photography
                ? injection::Context::Photography : injection::Context::Unknown;
        }
    };

    // Unity-thread only; GUI selection uses StageManager's mutex separately.
    inline Receipt receipt;

    // Cache the observed presenter, never a lease on an independently mounted venue.
    // A successful Stage lookup is not a Motion resource-rewrite receipt.
    template<class StatusReader>
    inline injection::Context ResolvePreview(const Receipt& rewrite, const injection::OwnerSnapshot& owner,
        std::string_view presenter, std::string_view active, StatusReader readOwnedStatus)
    {
        const auto original = rewrite.Context(active, presenter, owner);
        if (original != injection::Context::Unknown || active.empty() || presenter != "Photography" ||
            owner.AllowedContext() != injection::Context::Photography) return original;
        GakuStageStatusSnapshot stage{};
        return readOwnedStatus(stage) && MatchesVenue(owner, presenter, active, true, stage)
            ? injection::Context::Photography : injection::Context::Unknown;
    }
}
