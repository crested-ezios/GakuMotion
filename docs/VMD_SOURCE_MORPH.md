# VMD source morph provider

`include/GakuVmdSourceMorph.h` defines the optional `gakumotion.vmd-source-morph` v1 service. It lets a separate plugin use GakuMotion's sampled clip channels to drive native morphs. The provider can publish from its own data during activation using GakuLoader alone. GakuMotion discovers the service through the host and retries when a provider activates later.

GakuMotion queries profiles by the actual face prefab name and checks each declared channel against the active clip or model. A profile declares exact UTF-8 source and output names, required channels, and the native morph family it owns. Each provider sees the current sample values in profile order with masks for uniquely bound channels. It computes the weights from immutable data. On successful evaluation, GakuMotion replaces the family and preserves other expressions. A refusal or invalid response leaves the frame's existing weights intact.

The ABI accepts any provider-declared sampled scalar channel names. The first consumer integrates it into mouth fitting and accepts the `b_mouth.mouth_` family. ActorReplacement uses the clip's existing V2 and custom MMD mouth channels, along with older authored-track markers. The existing VMD importer and clip recovery still own those source curves. This protocol consumes the scalar curves already present in the clip format.

Without a compatible profile, the existing KRM and legacy fit paths are still available. Old clips with only V1 curves can keep using a compatible KRM provider. The three custom gestures require the new provider and its paired data. GakuLoader registers one provider per service name for this version.

When changing the header, update the ActorReplacement copy and run `tools/check_contract_parity.ps1`.
