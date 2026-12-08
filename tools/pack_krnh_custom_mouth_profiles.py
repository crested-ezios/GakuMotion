"""Pack the experimental Krnh MMD mouth profiles into C++20 static data."""

from __future__ import annotations

import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import struct


ROOT = Path(__file__).resolve().parents[1]
PAYLOAD = ROOT / "data/krnh_custom_mouth_profiles.json"
HEADER = ROOT / "src/GkKrnhCustomMouthData.hpp"
SCHEMA = "krnh_custom_mouth_profiles/1"
SOURCE_SHA256 = "1ef1487b4824046f4e52c745f110e5119fc67ee042da64b8b7bdf131b0caec86"
SOURCE_EVIDENCE_SHA256 = "55d23688726ab70bb1c52cad10df69d5495cea39245a9dddc45d5fd6cc9244d7"
BASE_PAYLOAD_SHA256 = "a4ac80cbe2c051aa40e3271e6349336f912fc2bc17b5534271a618577691e17d"
FACE = "mdl_chr_krnh-base-0000_face"
VOWELS = ["a", "i", "u", "e", "o"]
GESTURES = [("Despair", "絶望"), ("Angry", "怒り口"), ("Call", "おーい")]


def require(condition, message):
    if not condition:
        raise ValueError(message)


def from_candidate(path):
    raw = path.read_bytes()
    require(hashlib.sha256(raw).hexdigest() == SOURCE_SHA256, "candidate SHA-256 mismatch")
    candidate = json.loads(raw)
    require(candidate["schema"] == "krnh_miku_surrogate_runtime_research/1", "candidate schema mismatch")
    require(candidate["frame_independent"] is True, "candidate must be frame-independent")
    require(candidate["custom_source_evidence_sha256"] == SOURCE_EVIDENCE_SHA256,
            "custom source evidence fingerprint mismatch")
    profiles = []
    for _, key in GESTURES:
        profile = candidate["profiles"][key]
        require(profile["vowel_axis"] == VOWELS, f"{key}: invalid vowel axis")
        profiles.append({
            "face_key": key,
            "recipe_sha256": profile["recipe_sha256"],
            "shape_names": profile["shapes"],
            "vowel_knots": profile["vowel_amplitudes"],
            "gesture_knots": profile["gesture_amplitudes"],
            "delta_rows": [row for vowel in profile["residual_deltas"] for knot in vowel for row in knot],
        })
    return {
        "schema": SCHEMA,
        "face_name": candidate["face"],
        "candidate_sha256": SOURCE_SHA256,
        "custom_source_evidence_sha256": SOURCE_EVIDENCE_SHA256,
        "base_table_payload_sha256": BASE_PAYLOAD_SHA256,
        "vowel_axis": VOWELS,
        "profiles": profiles,
    }


def finite_number(value):
    return type(value) in (int, float) and math.isfinite(value)


def valid_knots(knots):
    return (len(knots) >= 2 and all(map(finite_number, knots))
            and knots[0] == 0 and knots[-1] == 1
            and all(first < second for first, second in zip(knots, knots[1:])))


def validate(payload):
    for key, expected in [
        ("schema", SCHEMA), ("face_name", FACE), ("candidate_sha256", SOURCE_SHA256),
        ("custom_source_evidence_sha256", SOURCE_EVIDENCE_SHA256),
        ("base_table_payload_sha256", BASE_PAYLOAD_SHA256), ("vowel_axis", VOWELS),
    ]:
        require(payload[key] == expected, f"unexpected {key}")
    profiles = payload["profiles"]
    require([profile["face_key"] for profile in profiles] == [key for _, key in GESTURES],
            "invalid gesture keys or order")
    for profile in profiles:
        key = profile["face_key"]
        shapes = profile["shape_names"]
        vowel_knots = profile["vowel_knots"]
        gesture_knots = profile["gesture_knots"]
        rows = profile["delta_rows"]
        require(re.fullmatch(r"[a-f0-9]{64}", profile["recipe_sha256"]), f"{key}: invalid recipe hash")
        require(shapes and len(set(shapes)) == len(shapes)
                and all(re.fullmatch(r"b_mouth\.mouth_\d{3}", shape) for shape in shapes),
                f"{key}: invalid shape names")
        require(valid_knots(vowel_knots) and valid_knots(gesture_knots), f"{key}: invalid knots")
        require(len(rows) == len(VOWELS) * len(vowel_knots) * len(gesture_knots), f"{key}: invalid row count")
        require(all(len(row) == len(shapes) and all(finite_number(v) and -1 <= v <= 1 for v in row)
                    for row in rows), f"{key}: invalid residual row")
        require(not any(any(row) for row in rows[::len(gesture_knots)]), f"{key}: gesture zero has a residual")
        stride = len(vowel_knots) * len(gesture_knots)
        shared_neutral = rows[:len(gesture_knots)]
        require(all(rows[i:i + len(gesture_knots)] == shared_neutral for i in range(0, len(rows), stride)),
                f"{key}: vowel zero differs across planes")


def json_text(value):
    return json.dumps(value, ensure_ascii=False, allow_nan=False)


def payload_text(payload):
    lines = ["{"]
    for key, value in payload.items():
        if key != "profiles":
            lines.append(f"  {json_text(key)}: {json_text(value)},")
    lines.append('  "profiles": [')
    for profile in payload["profiles"]:
        lines.append("    {")
        for key, value in profile.items():
            if key != "delta_rows":
                lines.append(f"      {json_text(key)}: {json_text(value)},")
        lines.append('      "delta_rows": [')
        lines.append(",\n".join(f"        {json_text(row)}" for row in profile["delta_rows"]))
        lines.extend(["      ]", "    },"])
    lines[-1] = "    }"
    return "\n".join(lines + ["  ]", "}", ""])


def cpp_float(value):
    rounded = struct.unpack("<f", struct.pack("<f", value))[0]
    text = format(rounded, ".9g")
    return text + ("f" if "." in text or "e" in text else ".0f")


def header_text(payload):
    lines = [
        "// Generated by tools/pack_krnh_custom_mouth_profiles.py.",
        "#pragma once", "", "#include <array>", "#include <cstddef>", "#include <span>", "",
        "namespace GakuMotion::krnh_custom_mouth {", "",
        "enum class Gesture : std::size_t { Despair, Angry, Call };", "",
        "struct Profile {",
        "    const char* faceKey;",
        "    std::span<const char* const> shapeNames;",
        "    std::span<const float> vowelKnots, gestureKnots, deltas;",
        "};", "",
        f"inline constexpr char kFaceName[] = {json_text(payload['face_name'])};",
        f"inline constexpr char kBaseTablePayloadSha256[] = {json_text(payload['base_table_payload_sha256'])};",
        "",
        "// Deltas are ordered by vowel (a, i, u, e, o), vowel knot, gesture knot, and shape.",
    ]
    for (name, _), profile in zip(GESTURES, payload["profiles"]):
        shapes = profile["shape_names"]
        rows = profile["delta_rows"]
        vowel_knots = profile["vowel_knots"]
        gesture_knots = profile["gesture_knots"]
        lines.extend([
            f"inline constexpr std::array<const char*, {len(shapes)}> k{name}Shapes{{",
            *(f"    {json_text(shape)}," for shape in shapes),
            "};",
            f"inline constexpr std::array<float, {len(vowel_knots)}> k{name}VowelKnots{{",
            "    " + ", ".join(map(cpp_float, vowel_knots)) + ",",
            "};",
            f"inline constexpr std::array<float, {len(gesture_knots)}> k{name}GestureKnots{{",
            "    " + ", ".join(map(cpp_float, gesture_knots)) + ",",
            "};",
            f"inline constexpr std::array<float, {len(rows) * len(shapes)}> k{name}Deltas{{",
            *("    " + ", ".join(map(cpp_float, row)) + "," for row in rows),
            "};", "",
        ])
    lines.append(f"inline constexpr std::array<Profile, {len(GESTURES)}> kProfiles{{{{")
    for name, key in GESTURES:
        lines.append(f"    {{{json_text(key)}, k{name}Shapes, k{name}VowelKnots, k{name}GestureKnots, k{name}Deltas}},")
    return "\n".join(lines + ["}};", "", "}  // namespace GakuMotion::krnh_custom_mouth", ""])


def write_or_check(path, content, check):
    data = content.encode("utf-8")
    if check:
        require(path.read_bytes() == data, f"{path.name} is stale")
    else:
        path.write_bytes(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--from-candidate", type=Path, help="derive the JSON from the verified offline candidate")
    parser.add_argument("--check", action="store_true", help="verify generated files without writing them")
    args = parser.parse_args()
    try:
        payload = from_candidate(args.from_candidate) if args.from_candidate else json.loads(PAYLOAD.read_bytes())
        validate(payload)
        if args.from_candidate:
            write_or_check(PAYLOAD, payload_text(payload), args.check)
        write_or_check(HEADER, header_text(payload), args.check)
    except (KeyError, OSError, TypeError, ValueError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
