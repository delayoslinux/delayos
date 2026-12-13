// DelayOS (round 18): Firefox defaults, read at every start next to Arch's vendor.js (same folder). Only defaults: a value the
// user sets in about:config or the settings wins.
//
// The session (open tabs, form text) is saved every 60 s instead of every 15 s: a quarter of the writes to the
// profile on the SSD and of the wake-ups of an idle browser. After a crash the last minute of tab changes can be
// missing from the restored session (the pages themselves are not affected).
pref("browser.sessionstore.interval", 60000);
// On a PC that runs out of memory (2-4 GB), Firefox unloads background tabs instead of the kernel killing a
// content process (or the game next to it). The tab reloads when it is selected again.
pref("browser.tabs.unloadOnLowMemory", true);
