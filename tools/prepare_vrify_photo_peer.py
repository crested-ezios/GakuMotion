"""Apply to a disposable copy of crested-ezios/gakumas-VRify v1.2.1+gaku.2."""
from hashlib import sha256
from pathlib import Path
import sys

def verified(path, digest):
    source = path.read_bytes().replace(b"\r\n", b"\n")
    if sha256(source).hexdigest() != digest.lower():
        raise ValueError(f"Expected unmodified v1.2.1+gaku.2: {path}")
    return source.decode()

root = Path(sys.argv[1])
live = root / "src/vr/LivePause.cpp"
host = root / "src/host/GakuVrifyPlugin.cpp"
s = verified(live, "5F0C7A7A7876E18B2AAF4BDB7B60B37E07A7B836837096A46552F6A9ECEE83B8")
h = verified(host, "E0A4A0D76CB7ABF77F1009D7A3046E5018B5D541A38D56F8CC9EEAE62F163312")
header = live.with_name("LivePhotoPeer.hpp")
if header.exists():
    raise FileExistsError(header)
s = s.replace('#include <Windows.h>', '''#include <Windows.h>
#define VRIFY_LIVE_PHOTO
#include "LivePhotoPeer.hpp"''')
s = s.replace("void AutoPhotoMoveNextDetour(void* self, void* methodInfo) {",
              "void SharedPhoto(void* self, void* methodInfo, AutoPhotoMoveNextFn next) {")
s = s.replace("if (g_autoPhotoMoveNextOrig != nullptr) g_autoPhotoMoveNextOrig(self, methodInfo);",
              "if (next) next(self, methodInfo);")
i = s.index("\n}", s.index("void SharedPhoto(")) + 2
s = s[:i] + """

void InnerPhoto(void* self, void* info) {
    LivePhotoPeer::dispatch(self, info, g_autoPhotoMoveNextOrig);
}
void AutoPhotoMoveNextDetour(void* self, void* info) {
    SharedPhoto(self, info, InnerPhoto);
}
""" + s[i:]
s = s.replace("g_autoPhotoHookReady = GakumasVR::Hooks::CreateAndEnable(",
              """g_autoPhotoHookReady = LivePhotoPeer::connect(
            reinterpret_cast<void*>(moveNext->function), SharedPhoto, [&] {
            return GakumasVR::Hooks::CreateAndEnable(""")
s = s.replace('"LiveScenePresenter.AutoPhotoAsync.MoveNext");',
              '"LiveScenePresenter.AutoPhotoAsync.MoveNext");\n        });')
s = s.replace("if (g_autoPhotoHookReady)", "if (g_autoPhotoHookReady && LivePhotoPeer::available())")
s = s.replace("if (!g_autoPhotoHookReady)", "if (!g_autoPhotoHookReady || !LivePhotoPeer::available())")
s += "\nvoid ResetLivePhotoPeer() { LivePhotoPeer::reset(); }\n"
h = "void ResetLivePhotoPeer();\n" + h.replace("GakumasVR::Hooks::Shutdown();",
        "::ResetLivePhotoPeer();\n    GakumasVR::Hooks::Shutdown();")
header.write_bytes((Path(__file__).resolve().parents[1] / "src/LivePhotoPeer.hpp").read_bytes())
live.write_text(s, encoding="utf-8", newline="\n")
host.write_text(h, encoding="utf-8", newline="\n")
