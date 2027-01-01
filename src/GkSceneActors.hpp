#pragma once
#include "GkCharacterNames.hpp"
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace GakuMotion
{
	struct SceneActorObservation
	{
		void* actor{nullptr}; // Main-thread identity only; GUI never receives it.
		int instanceId{0};
		std::string character;
		std::string displayName{};
		std::string faceName{};
		std::string presetName{};
		std::string shortName{};
	};
	inline std::string GakuActorsPresetName(const std::string& name)
	{
		const std::string marker=" | GakuActors[", suffix="] | preset:";
		const auto pos=name.find(marker);
		if(pos==std::string::npos||pos==0||pos>32)return {};
		for(size_t i=0;i<pos;++i)if(!((name[i]>='a'&&name[i]<='z')||(name[i]>='0'&&name[i]<='9')))return {};
		const auto end=name.find(suffix,pos+marker.size());
		if(end==std::string::npos||end==pos+marker.size())return {};
		for(size_t i=pos+marker.size();i<end;++i)if(!((name[i]>='0'&&name[i]<='9')||(i==pos+marker.size()&&name[i]=='-')))return {};
		const auto label=name.substr(end+suffix.size());
		if(label.empty()||label.size()>160)return {};
		for(unsigned char c:label)if(c<32)return {};
		return label;
	}
	// Actors names the GameObject External_<label>_<signed controller ID>.
	// As in Stage, underscores inside the label are significant.
	inline std::string ExternalActorLabel(const std::string& name, int instance)
	{
		if (!instance || !name.starts_with("External_")) return {};
		const auto suffix = "_" + std::to_string(instance);
		if (!name.ends_with(suffix) || name.size() <= 9 + suffix.size()) return {};
		auto label = name.substr(9, name.size() - 9 - suffix.size());
		for (unsigned char c : label) if (c < 32 || c == '/' || c == '\\' || c == 127) return {};
		label.erase(0, label.find_first_not_of(' '));
		label.erase(label.find_last_not_of(' ') + 1);
		return label;
	}
	inline std::string ActorNamePrefix(const std::string& name, size_t limit)
	{
		if (name.size() <= limit) return name;
		while (limit && (static_cast<unsigned char>(name[limit]) & 0xc0) == 0x80) --limit;
		return name.substr(0, limit);
	}
	inline void ApplyExternalActorLabel(SceneActorObservation& item, const std::string& label)
	{
		// Keep the host face and character code for fitting, never for the external label.
		item.presetName = item.displayName = ActorNamePrefix(label, 95);
		item.shortName = ActorNamePrefix(label, 47);
	}
	struct SceneActorEntry : SceneActorObservation { uint64_t token{0}; };
	struct GuiSceneActor
	{
		uint64_t token{0};
		std::string label;
		bool selected{false};
		std::string character{};
		std::string displayName{};
		std::string shortName{};
	};

	/// Resolves display name for UI/bridge metadata without changing FormatSceneActorLabel.
	inline std::string ResolveSceneActorDisplayName(const SceneActorObservation& item)
	{
		if (!item.presetName.empty()) return item.presetName;
		if (!item.displayName.empty()) return item.displayName;
		if (!item.character.empty())
		{
			if (const char* cn = LookupIdolChineseName(item.character.c_str())) return cn;
			return item.character;
		}
		return {};
	}

	/// Resolves compact idol card name (short given name -> preset -> displayName -> fallback).
	inline std::string ResolveSceneActorShortName(const SceneActorObservation& item)
	{
		if (!item.shortName.empty()) return item.shortName;
		if (!item.presetName.empty()) return item.presetName;
		if (!item.character.empty())
		{
			if (const char* sn = LookupIdolShortName(item.character.c_str())) return sn;
		}
		if (!item.displayName.empty()) return item.displayName;
		if (!item.character.empty())
		{
			if (const char* cn = LookupIdolChineseName(item.character.c_str())) return cn;
			return item.character;
		}
		return "未识别角色";
	}

	/// Formats a scene actor's UI display label, preferring any user preset name.
	inline std::string FormatSceneActorLabel(const SceneActorObservation& item, size_t oneBasedIndex)
	{
		const std::string name = !item.presetName.empty() ? item.presetName
			: !item.displayName.empty() ? item.displayName + " (" + item.character + ")"
			: item.character.empty() ? "未识别角色"
			: FormatIdolDisplayName(item.character.c_str());
		return name + " · " + std::to_string(oneBasedIndex);
	}

	struct GuiActorProp
	{
		uint64_t actorToken{};
		std::string rootName, propName, actorLabel;
		int instanceId{};
		bool active{}, controllable{}, hidden{};
		bool timeline{};
		int modelId{};
		std::string modelName;
		bool timelineLight{};
	};
	inline std::string ActorPropKey(const GuiActorProp& prop)
	{
		return std::to_string(prop.actorToken) + "|" + std::to_string(prop.instanceId) +
			"|" + prop.rootName + "/" + prop.propName;
	}

	// One surviving callback cannot vouch for the rest of a Stage cast.
	class StageCastCallbacks
	{
		struct Stamp { uint64_t token; int frame; };
		std::vector<Stamp> stamps_;
		uint64_t epoch_{};
	public:
		void Observe(uint64_t epoch, const SceneActorEntry* entry, int frame)
		{
			if (epoch != epoch_) { stamps_.clear(); epoch_ = epoch; }
			if (!entry || frame < 0) return;
			for (auto& stamp : stamps_)
				if (stamp.token == entry->token) { stamp.frame = frame; return; }
			stamps_.push_back({entry->token, frame});
		}
		bool Current(uint64_t epoch, size_t count, int frame) const
		{
			return epoch == epoch_ && count && stamps_.size() == count &&
				std::all_of(stamps_.begin(), stamps_.end(), [frame](const Stamp& stamp) {
					return frame >= stamp.frame && frame - stamp.frame <= 2;
				});
		}
		// At the census deadline, validate each silent actor independently.
		// Without a running actor, keep the normal discovery path.
		template<class Verify>
		bool VerifySilent(uint64_t epoch, const std::vector<SceneActorEntry>& cast, int frame, Verify verify) const
		{
			if (epoch != epoch_ || frame < 0) return false;
			bool running = false;
			for (const auto& actor : cast)
			{
				const auto stamp = std::find_if(stamps_.begin(), stamps_.end(),
					[&](const Stamp& s) { return s.token == actor.token; });
				if (stamp != stamps_.end() && stamp->frame > frame) return false;
				if (stamp != stamps_.end() && frame - stamp->frame <= 2)
					running = true;
				else if (!actor.actor || !actor.instanceId || !verify(actor))
					return false;
			}
			return running;
		}
	};

	class SceneActorRegistry
	{
		std::vector<SceneActorEntry> entries_;
		uint64_t epoch_{1}, nextToken_{1};
	public:
		uint64_t Epoch() const { return epoch_; }
		const auto& Entries() const { return entries_; }
		const SceneActorEntry* RefreshExternalLabel(void* actor, const std::string& name)
		{
			for (auto& item : entries_) if (item.actor == actor)
			{
				const auto label = ExternalActorLabel(name, item.instanceId);
				if (!label.empty()) ApplyExternalActorLabel(item, label);
				return &item;
			}
			return nullptr;
		}
		void Clear() { entries_.clear(); ++epoch_; }
		const SceneActorEntry* Find(void* actor) const
		{
			for (const auto& item : entries_) if (item.actor == actor) return &item;
			return nullptr;
		}
		const SceneActorEntry* FindByToken(uint64_t token) const
		{
			if (!token) return nullptr;
			for (const auto& item : entries_) if (item.token == token) return &item;
			return nullptr;
		}
		void* Resolve(uint64_t token, uint64_t epoch) const
		{
			if (epoch != epoch_) return nullptr;
			for (const auto& item : entries_) if (item.token == token) return item.actor;
			return nullptr;
		}
		void Publish(const std::vector<SceneActorObservation>& observations)
		{
			std::vector<SceneActorEntry> next;
			for (const auto& observation : observations)
			{
				if (!observation.actor || !observation.instanceId ||
					std::any_of(next.begin(), next.end(), [&](const auto& item) { return item.actor == observation.actor; })) continue;
				const auto* old = Find(observation.actor);
				SceneActorEntry entry;
				static_cast<SceneActorObservation&>(entry) = observation;
				if (entry.shortName.empty()) entry.shortName = ResolveSceneActorShortName(entry);
				entry.token = old && old->instanceId == observation.instanceId ? old->token : nextToken_++;
				next.push_back(std::move(entry));
			}
			// Preserve stable order even when Unity's find result changes order.
			std::sort(next.begin(), next.end(), [](const auto& a, const auto& b) { return a.token < b.token; });
			bool changed = next.size() != entries_.size();
			if (!changed) for (size_t i = 0; i < next.size(); ++i) changed |= next[i].token != entries_[i].token;
			if (changed) ++epoch_;
			entries_ = std::move(next);
		}
	};
}
