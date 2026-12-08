// The loader copies this domain service table. No new loader ABI or DLL export
// is needed, and the resident functions reject mutations after shutdown.
template<class Function>
GakuMotion::control::v0::Error ControlCall(Function&& function) noexcept
{
	try { return function(GakuMotion::Core::Instance()); }
	catch (...) { return GakuMotion::control::v0::Error::Failed; }
}

GakuStatus PublishControlApi()
{
	using namespace GakuMotion::control::v0;
	const Api service{Version, sizeof(Api),
		[](uint32_t size, State* output) { return ControlCall([&](auto& core) { return core.ReadControlState(size, output); }); },
		[](uint32_t size, Capabilities* output) { return ControlCall([&](auto& core) { return core.ReadControlCapabilities(size, output); }); },
		[](uint64_t revision, uint32_t index, uint32_t size, Motion* output) {
			return ControlCall([&](auto& core) { return core.ReadControlMotion(revision, index, size, output); }); },
		[](const Command* command, uint64_t* ticket) {
			if (ticket) *ticket = 0;
			return ControlCall([&](auto& core) { return core.SubmitControl(command, ticket); }); },
		[](uint64_t ticket, uint32_t size, Result* output) { return ControlCall([&](auto& core) { return core.PollControl(ticket, size, output); }); },
		[](uint64_t ticket) { return ControlCall([&](auto& core) { return core.ReleaseControl(ticket); }); }};
	return GakuMotion::host::api.registerService(GakuMotion::host::api.hostContext, ServiceName, sizeof(service), &service);
}

template<class Function>
GakuMotion::control::v1::Error ControlV1Call(Function&& function) noexcept
{
	try { return function(GakuMotion::Core::Instance()); }
	catch (...) { return GakuMotion::control::v1::Error::Failed; }
}

GakuStatus PublishControlV1Api()
{
	using namespace GakuMotion::control::v1;
	const Api service{Version, sizeof(Api),
		[](uint32_t size, State* output) { return ControlV1Call([&](auto& core) { return core.ReadControlV1State(size, output); }); },
		[](uint64_t revision, uint32_t index, uint32_t size, TrackInfo* output) {
			return ControlV1Call([&](auto& core) { return core.ReadControlV1Track(revision, index, size, output); }); },
		[](uint32_t size, FormationState* output) { return ControlV1Call([&](auto& core) { return core.ReadControlV1Formation(size, output); }); },
		[](uint64_t revision, uint32_t slotIndex, uint32_t size, FormationSlot* output) {
			return ControlV1Call([&](auto& core) { return core.ReadControlV1FormationSlot(revision, slotIndex, size, output); }); },
		[](uint32_t size, CameraState* output) { return ControlV1Call([&](auto& core) { return core.ReadControlV1Camera(size, output); }); },
		[](uint32_t size, StageState* output) { return ControlV1Call([&](auto& core) { return core.ReadControlV1Stage(size, output); }); },
		[](int32_t slotIndex, uint32_t size, FacialState* output) {
			return ControlV1Call([&](auto& core) { return core.ReadControlV1Facial(slotIndex, size, output); }); },
		[](uint32_t size, BoneState* output) { return ControlV1Call([&](auto& core) { return core.ReadControlV1BoneState(size, output); }); },
		[](uint64_t revision, uint32_t index, uint32_t size, BoneOverrideItem* output) {
			return ControlV1Call([&](auto& core) { return core.ReadControlV1BoneOverride(revision, index, size, output); }); },
		[](int32_t humanoidId, uint32_t size, BoneOverrideItem* output) {
			return ControlV1Call([&](auto& core) { return core.ReadControlV1BoneByHumanoidId(humanoidId, size, output); }); },
		[](uint32_t size, GazeState* output) { return ControlV1Call([&](auto& core) { return core.ReadControlV1Gaze(size, output); }); },
		[](uint32_t size, StudioState* output) { return ControlV1Call([&](auto& core) { return core.ReadControlV1Studio(size, output); }); },
		[](uint32_t size, ExperimentState* output) { return ControlV1Call([&](auto& core) { return core.ReadControlV1Experiments(size, output); }); },
		[](const Command* command, uint64_t* ticket) {
			if (ticket) *ticket = 0;
			return ControlV1Call([&](auto& core) { return core.SubmitControlV1(command, ticket); }); },
		[](uint64_t ticket, uint32_t size, Result* output) { return ControlV1Call([&](auto& core) { return core.PollControlV1(ticket, size, output); }); },
		[](uint64_t ticket) { return ControlV1Call([&](auto& core) { return core.ReleaseControlV1(ticket); }); }};
	return GakuMotion::host::api.registerService(GakuMotion::host::api.hostContext, ServiceName, sizeof(service), &service);
}

template<class Function>
GakuMotion::scene_nodes::v1::Status SceneNodesCall(bool mutation, Function&& function) noexcept
{
	using GakuMotion::scene_nodes::v1::Status;
	if (mutation && (!GakuMotion::host::mainThread.isMainThread ||
		!GakuMotion::host::mainThread.isMainThread(GakuMotion::host::mainThread.context)))
		return Status::WrongThread;
	try { return function(GakuMotion::Core::Instance()); }
	catch (...) { return Status::Failed; }
}

GakuStatus PublishSceneNodesApi()
{
	using namespace GakuMotion::scene_nodes::v1;
	const Api service{Version, sizeof(Api),
		[](uint32_t size, State* output) {
			return SceneNodesCall(false, [&](auto& core) { return core.stageManager.ReadSceneNodesState(size, output); }); },
		[](uint64_t revision, uint32_t index, uint32_t size, Node* output) {
			return SceneNodesCall(false, [&](auto& core) { return core.stageManager.ReadSceneNode(revision, index, size, output); }); },
		[](uint64_t revision, uint64_t* lease) {
			if (lease) *lease = 0;
			return SceneNodesCall(true, [&](auto& core) { return core.AcquireSceneNodes(revision, lease); }); },
		[](uint64_t lease, uint64_t revision, uint32_t count, const Visibility* values) {
			return SceneNodesCall(true, [&](auto& core) { return core.ApplySceneNodes(lease, revision, count, values); }); },
		[](uint64_t lease) {
			return SceneNodesCall(true, [&](auto& core) { return core.stageManager.ReleaseSceneNodes(lease); }); }};
	return GakuMotion::host::api.registerService(GakuMotion::host::api.hostContext,
		ServiceName, sizeof(service), &service);
}
