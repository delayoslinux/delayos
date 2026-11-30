"""Settings backends (called from QML through syskit.Bridge.call). Each function returns JSON-able data."""
import sys

# The backends run in a thread pool (syskit.Bridge.call), and some are a lot of Python at once (parsing every
# .desktop file for 기본 앱 / 설치된 앱). The GUI thread needs the interpreter lock for each call it makes
# into Python (every page's refresh(), each answer delivered): with the default 5 ms switch interval it
# waited up to 5 ms per call behind such a backend (seen as 30 to 50 ms first frames of 기본 앱). 0.5 ms
# keeps the window's own Python calls short; the backends only lose a little throughput.
if sys.getswitchinterval() > 0.0005:
    sys.setswitchinterval(0.0005)
