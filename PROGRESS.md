
## 2026-12-03 (later): languages, credits, recovery session
- README.md (English) / README.ko.md with Credits (UI inspired by FlowOS, clean-room from public videos; tuning inspired by CachyOS) and a Recovery section.
- New SDDM session "Plasma (stock, recovery)" (`delay-stock-session`, DELAY_STOCK=1 skips the DelayOS env scripts, own XDG_CONFIG_HOME ~/.config/delay-stock). Not yet tested in a real login.
- i18n: app texts use qsTr + compiled .qm (tools/i18n.py ts + lrelease). A Python QTranslator DEADLOCKS (GIL vs QML loader thread): never use one. DelayStrap verified in English in a VM. Other apps + shared widgets (toggle "켬/끔") are next.
- Boot menu Korean/English + delay-livelang; delay-postinstall switches the installed system to English/US keyboard (unverified in a real install).
- docs split into docs/ko and docs/en (en: secure-boot, eac-linux-v2, release, i18n); `docs/NAME.md` references across the repo were rewritten to docs/ko/NAME.md.
- delay-eac and delay-bench messages: English default, Korean when the locale is ko.
