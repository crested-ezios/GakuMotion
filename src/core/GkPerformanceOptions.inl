		// Web validation and Unity execution share a single bounded command set.
		bool ValidEffect(std::string_view k, double v) const
		{
			if (!std::isfinite(v)) return false;
			if (k=="moveSlot") return v>=0 && v<64 && v==std::floor(v) && HasSlot(int(v)) && HasSlot(effects.armSlot);
            if (k=="armSlot") return v>=0 && v<64 && v==std::floor(v) && HasSlot(int(v));
            if (k=="aux") return v>=0 && v<int(kAuxModeCount) && std::floor(v)==v;
            if (k=="share") return std::abs(v)<=1;
            if (k=="axis") return !effects.lockAxis && std::abs(v)<=90;
            if (k=="audioSeek") return performancePanel.live && effects.sources &&
				v>=0 && v<effects.audioDuration;
			if (k=="key" || k=="fill" || k=="rim") return v>=0 && v<=actorLightingMax;
			if (k=="weight") return v>=0 && v<=1;
			if (k=="keyX" || k=="keyY" || k=="rimX" || k=="rimY") return std::abs(v)<=180;
			if (k=="keyColor" || k=="fillColor" || k=="rimColor")
				return v>=0 && v<=16777215 && std::floor(v)==v;
			if (v!=0 && v!=1) return false;
			if (k=="paraffin") return performancePanel.writable && effects.paraffinReady &&
				(!performancePanel.live || performancePanel.active);
			if (k=="autoProps") return performancePanel.active;
			if (k=="clockTrial") return false;
            return k=="initialize" || k=="resetSkin" || k=="lockAxis" || k=="wrist" || k=="history" ||
                k=="autoDof" || k=="armReset" || k=="dof" || k=="wind" || k=="graph" || k=="alignment" || k=="bgm" ||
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
			if (k=="initialize") e.initialize=on;
            else if (k=="resetSkin") { e.resetSkin=on; if (!on) e.resetAfter.clear(); }
            else if (k=="autoDof") (performancePanel.live ? e.liveDof : e.photoDof)=true;
            else if (k=="armSlot") { e.armSlot=int(v); e.wrist.clear(); e.wristRequested=false; }
            else if (k=="moveSlot") {
                int from=e.armSlot, to=int(v);
                if (!formation.active || !HasSlot(from) || !HasSlot(to)) return;
                const int step=from<to ? 1 : -1;
                for (int i=from;;i+=step) {
                    if (!formation.slots[i].occupied) {performancePanel.notice="仅支持连续有人位置";return;}
                    if (i==to) break;
                }
                while (from!=to && SwapSlots(from,from+step)) from+=step;
                e.armSlot=from; e.wrist.clear(); e.wristRequested=false;
            }
            else if (k=="lockAxis") e.lockAxis=on;
            else if (k=="wrist") {
                if (!TrackForSlot(e.armSlot) || player.state==PlaybackState::Stopped) {e.wrist="请先为此位置载入动作";return;}
                e.wristRequested=true; e.wrist="等待下一次姿态写入"; }
            else if (k=="aux") {
                config.auxMode=int(v);
                player.controller.SetAuxDriveMode(int(v));
                for (auto& pair:formationTracks) if (pair.second) pair.second->controller.SetAuxDriveMode(int(v));
            }
            else if (k=="share" || k=="axis" || k=="armReset") {
                if (!HasSlot(e.armSlot) || e.armSlot>=64 || (e.lockAxis && k!="share")) return;
                auto& slots=config.forearmSlots;
                if (int(slots.size())<=e.armSlot) slots.resize(e.armSlot+1);
                auto& arm=slots[e.armSlot];
                if (k=="share") arm.share=v;
                else if (k=="axis") arm.degrees=v;
                else arm={0,45};
            }
            else if (k=="dof") (performancePanel.live ? e.liveDof : e.photoDof)=on;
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

        bool ChangeMotionFolder(const std::string& path,bool add,std::string& error)
        {
            if (configRoot.empty() || path.empty() || path.size()>4096 || path.find('\0')!=std::string::npos ||
                config.path.empty() || libraryScan.valid() || importBusy || cameraImportBusy) {
                error="目录无效或曲库忙，请稍后再试"; return false;
            }
            auto next=config.motionFolders;
            auto found=std::find_if(next.begin(),next.end(),[&](const auto& item){ return MotionPathEqualsUtf8(item,path); });
            if (add) {
                std::error_code ec;
                auto dir=MotionPathFromUtf8(path).lexically_normal();
                if (!dir.is_absolute() || !std::filesystem::is_directory(dir,ec) || ec || next.size()>=32 ||
                    MotionPathEqualsUtf8(MotionPathToUtf8(dir),motionsRoot) || found!=next.end()) {
                    error="请选择可访问且未添加的绝对目录，最多 32 个"; return false;
                }
                next.push_back(MotionPathToUtf8(dir));
            } else {
                if (found==next.end()) {error="目录列表已变化";return false;}
                next.erase(found);
            }
            jsonlite::Value list; list.type=jsonlite::Type::Array;
            for (const auto& item:next) {
                jsonlite::Value v; v.type=jsonlite::Type::String; v.stringValue=item;
                list.arrayItems.push_back(std::move(v));
            }
            std::string text;
            SerializeJsonValue(list,text);
            if (!WriteTrackInfoJsonAtomically(MotionPathFromUtf8(configRoot+"/motion-folders.json"),text,error)) return false;
            config.motionFolders=std::move(next);
            folderQueue.clear();
            BeginLibraryRefresh();
            return true;
        }
