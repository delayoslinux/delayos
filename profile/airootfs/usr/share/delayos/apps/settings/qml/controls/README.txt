Settings-only versions of the DelaySys row controls, measured against the reference Settings
(docs/ko/ui-spec.md §8, docs/reports/settings-redesign/). They keep the DelaySys API and names;
a Settings page imports DelaySys first and this directory last, so these win.
Every file here ends its imports with `import "."` for the same reason.
Glyphs: ../glyphs (chevrons, search, close, nav-*).

They are built for page-open speed (every page is mostly these): no Layouts inside a row, parts that are
rarely shown made on demand (dropdown list, dialog card, button icon/spinner, row chevron/app icon,
search flash). SIcon stays the DelaySys one (Kirigami.Icon): Qt's IconImage is 10x cheaper to create but
made every show of a kept page cost 15 ms (it reloads when its visibility changes), measured.
SToggle / SDropdown / SSlider never write their bound property on input: the page keeps its binding,
the control shows the new value until the page's state follows (sync() drops a refused change).
Durations go through Theme.ms() when DelayUI has it (KDE animation speed, 0 = no motion).
Motion helpers (opacity / translation only, Theme tokens, nothing when Theme.motion is 0): SListIn (rows of a
Repeater that arrive after loading, only when the list was empty) and SSwapIn (content replaced in place).
