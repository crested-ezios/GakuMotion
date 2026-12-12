"""Export the validated 99-vertex Getcha upper-twist trial weight transfer."""

import argparse
from hashlib import sha256
from pathlib import Path

import numpy as np


DONOR = "RightForeArm_H"
TWIST = "RightUpperArmTwist"
VERTEX_COUNT = 17135
BONE_COUNT = 110
TRANSFER_COUNT = 99
FRAMES = np.arange(629.0, 639.25, 0.25)


def collect_transfer(baseline, candidate):
    names = baseline["baseline_names"].tolist()
    if len(names) != BONE_COUNT or len(set(names)) != BONE_COUNT or DONOR not in names:
        raise ValueError("Expected the original school uniform's bone palette")
    if candidate["names"].tolist() != [*names, TWIST]:
        raise ValueError("The candidate must append only the upper-arm twist bone")
    for expected, observed in (
        (FRAMES, baseline["frames"]),
        (FRAMES, candidate["frames"]),
        (baseline["baseline_bind"], candidate["bind"][:BONE_COUNT]),
        (baseline["baseline_world"], candidate["candidate_world"][:, :BONE_COUNT]),
    ):
        if not np.array_equal(expected, observed):
            raise ValueError("The candidate changes the checked source window or an existing bone")
    slots = baseline["baseline_groups"]
    stock = baseline["baseline_weights"]
    new_slots = candidate["groups"]
    new_weights = candidate["weights"]
    if (slots.shape != (VERTEX_COUNT, 4) or stock.shape != slots.shape or
            new_slots.shape != (VERTEX_COUNT, 5) or new_weights.shape != new_slots.shape):
        raise ValueError("Unexpected original or candidate vertex influence shape")
    if (not np.issubdtype(slots.dtype, np.integer) or
            not np.issubdtype(new_slots.dtype, np.integer) or
            np.any(slots < 0) or np.any(slots >= BONE_COUNT) or
            np.any(new_slots < 0) or np.any(new_slots > BONE_COUNT) or
            not np.isfinite(stock).all() or not np.isfinite(new_weights).all() or
            np.any(stock < 0) or np.any(new_weights < 0)):
        raise ValueError("Invalid skin influence data")
    if (not np.array_equal(new_slots[:, :4], slots) or
            np.any((new_weights[:, 4] > 0) & (new_slots[:, 4] != BONE_COUNT))):
        raise ValueError("The candidate changes the existing palette slots")
    donor = slots == names.index(DONOR)
    donor_weight = np.sum(stock * donor, axis=1)
    transfer = new_weights[:, 4]
    removed = stock - new_weights[:, :4]
    if (np.any(removed[~donor] != 0) or np.any(removed < 0) or
            np.any(transfer > donor_weight) or
            not np.allclose(removed.sum(axis=1), transfer, atol=2e-8, rtol=0)):
        raise ValueError("The candidate must transfer exactly the original right elbow helper weight")
    picked = np.flatnonzero(transfer)
    if len(picked) != TRANSFER_COUNT:
        raise ValueError(f"Expected {TRANSFER_COUNT} nonzero transfers, got {len(picked)}")
    return picked, transfer[picked].astype(np.float32)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", required=True, type=Path,
                        help="Blender chain-input.npz containing the original skin")
    parser.add_argument("--candidate", required=True, type=Path,
                        help="localized-candidate.npz containing the staged weight transfer")
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    with np.load(args.baseline, allow_pickle=False) as baseline, np.load(args.candidate, allow_pickle=False) as candidate:
        ids, weights = collect_transfer(baseline, candidate)
    text = f"GKUpperTwist01 {TRANSFER_COUNT}\n"
    text += "".join(f"{vertex} {weight:.9g}\n" for vertex, weight in zip(ids, weights))
    payload = text.encode("ascii")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(payload)
    print(f"Wrote {len(ids)} transfers to {args.output}")
    print(f"SHA-256 {sha256(payload).hexdigest()}")


if __name__ == "__main__":
    main()
