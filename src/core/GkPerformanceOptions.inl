		// Web validation and Unity execution share a single bounded command set.
		bool ValidEffect(std::string_view k, double v) const
		{
			if (!std::isfinite(v)) return false;
			if (k=="audioSeek") return performancePanel.live && effects.sources &&
				v>=0 && v<effects.audioDuration;
			if (k=="key" || k=="fill" || k=="rim") return v>=0 && v<=actorLightingMax;
			if (k=="weight") return v>=0 && v<=1;
			if (k=="keyX" || k=="keyY" || k=="rimX" || k=="rimY") return std::abs(v)<=180;
			if (k=="keyColor" || k=="fillColor" || k=="rimColor")
				return v>=0 && v<=16777215 && std::floor(v)==v;
			if (v!=0 && v!=1) return false;
			if (k=="paraffin" || k=="autoProps") return performancePanel.active;
			return k=="dof" || k=="wind" || k=="graph" || k=="alignment" || k=="bgm" ||
				k=="voice" || k=="se" || k=="lighting" || k=="sample" || k=="resetLight" ||
				k=="alignVmd" || k=="diagnose" || k=="arms";
		}

		void SetPerformanceOption(std::string_view k,double value)
		{
			const bool on=value!=0;
			const float v=static_cast<float>(value);
			auto& e=effects;
			auto& st=actorLightingStyle;
			auto& light=actorLightingStrengths;
			if (k=="dof") (performancePanel.live ? e.liveDof : e.photoDof)=on;
			else if (k=="paraffin") e.paraffin=on;
			else if (k=="wind") e.suppressWind=on;
			else if (k=="autoProps") e.autoProps=on;
			else if (k=="graph") config.independentActorGraph=on;
			else if (k=="arms") config.sleeveMuscleDiagnostics=on;
			else if (k=="alignment") config.photographySwingRenderAlignment=on;
			else if (k=="bgm") e.muteBgm=on;
			else if (k=="voice") e.muteVoice=on;
			else if (k=="se") { guiMuteNativeSoundEffects.store(on); QueueMuteNativeSoundEffects(on); }
			else if (k=="lighting") { fixedActorLighting=on; fixedActorLightingNotice.clear(); }
			else if (k=="sample") {
				if (auto* actor=sceneActorRegistry.Find(player.controller.targetActor)) {
					actorLightingSampleActor=actor->token;
					actorLightingSampleOwner=performancePanel.owner;
				} else performancePanel.notice="请先绑定主角色";
			}
			else {
				if (k=="resetLight") { light={}; st={}; actorLightingSampled=false; fixedActorLightingNotice.clear(); }
				else if (k=="key") light.key=v;
				else if (k=="fill") light.fill=v;
				else if (k=="rim") light.rim=v;
				else if (k=="weight") st.weight=v;
				else if (k=="keyX") st.keyAngle.x=v;
				else if (k=="keyY") st.keyAngle.y=v;
				else if (k=="rimX") st.rimAngle.x=v;
				else if (k=="rimY") st.rimAngle.y=v;
				else if (k=="keyColor" || k=="fillColor" || k=="rimColor") {
					const unsigned rgb=static_cast<unsigned>(value);
					st.colors[k=="keyColor"?0:k=="fillColor"?1:2]={
						((rgb>>16)&255)/255.f,((rgb>>8)&255)/255.f,(rgb&255)/255.f};
				} else return;
				++actorLightingStyleRevision;
			}
		}
