# 하는 일: 설정 앱의 파이썬 뒷단 묶음(sb)이에요. 여기서는 스레드가 번갈아 도는 간격만 짧게 맞춰요.
# 부르는 곳: 설정 화면이 "sb.<모듈>.<함수>" 를 처음 부를 때 syskit.py 의 Bridge 가 불러와요.
"""Settings backends (called from QML through syskit.Bridge.call). Each function returns JSON-able data."""
import sys

# The backends run in a thread pool (syskit.Bridge.call), and some are a lot of Python at once (parsing every
# .desktop file for 기본 앱 / 설치된 앱). The GUI thread needs the interpreter lock for each call it makes
# into Python (every page's refresh(), each answer delivered): with the default 5 ms switch interval it
# waited up to 5 ms per call behind such a backend (seen as 30 to 50 ms first frames of 기본 앱). 0.5 ms
# keeps the window's own Python calls short; the backends only lose a little throughput.
# 주의(성능): 이걸 바꾸면 느려져요 — 화면 쪽이 뒷단 작업 뒤에서 기다리는 시간을 5ms에서 0.5ms로 줄여 줘요.
if sys.getswitchinterval() > 0.0005:
    sys.setswitchinterval(0.0005)
