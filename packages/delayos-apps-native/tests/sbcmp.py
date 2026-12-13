#!/usr/bin/python3 -I
# 하는 일: 설정 앱 뒷단 함수 하나를 파이썬(sb, syskit)과 C++(delay-settings-sbcli)로 불러 결과가 같은지 비교해요.
#          sbcmp.py <sbcli 경로> "appearance.state" '[]'   (값을 바꾸는 함수는 넣지 마세요: 두 번 불려요)
# 부르는 곳: VM 에서 개발자 / S6 시험.
import json, subprocess, sys
sys.path[:0] = ["/usr/share/delayos/apps/settings", "/usr/share/delayos/apps/syskit", "/usr/share/delayos/apps/common"]
cli, name = sys.argv[1], sys.argv[2]
args = json.loads(sys.argv[3]) if len(sys.argv) > 3 else []
mod, fn = name.rsplit(".", 1)
import importlib
m = importlib.import_module(mod if mod in ("pkgs",) else "sb." + mod)
py = json.loads(json.dumps(getattr(m, fn)(*args)))
cc = json.loads(subprocess.run([cli, name, json.dumps(args)], capture_output=True, text=True).stdout or "null")
if py == cc:
    print("SAME", name)
    sys.exit(0)
print("DIFF", name)
print(" py:", json.dumps(py, ensure_ascii=False)[:3000])
print(" cc:", json.dumps(cc, ensure_ascii=False)[:3000])
sys.exit(1)
