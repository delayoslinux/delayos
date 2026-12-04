#!/usr/bin/env bash
# Lists the inline Korean/English text pairs of the scripts (docs/en/i18n.md) as table lines
#    "Korean": "English",
# so translators of another language get the English reference for texts that are not in en.json:
#   shell:   lt "한국어" "English"          (/usr/lib/delayos/delay-lang.sh)
#   python:  T("한국어", "English")  _("한국어", "English")  (command-line tools, Calamares modules)
# Only pairs written as two plain double-quoted literals are found; blocks under `if [ "$DELAY_KO" = 1 ]` and
# pairs built from variables are not (list them by hand). A <lang>.json entry with the Korean text as key
# translates the pair: lt (shell) and i18n.T (python) look it up.
#   tools/i18n-pairs.sh [FILE_OR_DIR...]     default: profile/airootfs
set -euo pipefail
export LC_ALL=C.UTF-8
ROOT="${DELAYOS_REPO_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)}"
[[ $# -gt 0 ]] || set -- "$ROOT/profile/airootfs"
mapfile -d '' files < <(grep -rlIZE --exclude=*.json --exclude=*.qm -e '\blt "' -e '\b(T|_)\("' "$@" 2>/dev/null || true)
(( ${#files[@]} )) || exit 0
perl -CSD - "${files[@]}" <<'PERL'
use strict; use warnings;
my $S = qr/"((?:[^"\\\n]|\\.)*)"/;
my %seen;
for my $f (@ARGV) {
  open my $fh, "<:encoding(UTF-8)", $f or next; local $/; my $t = <$fh>; close $fh;
  while ($t =~ /(?:\blt\s+$S\s+$S|\b(?:T|_)\(\s*$S\s*,\s*$S\s*\))/g) {
    my ($k, $v) = defined $1 ? ($1, $2) : ($3, $4);
    next unless $k =~ /[\x{AC00}-\x{D7A3}]/;
    next if $seen{$k}++;
    print " \"$k\": \"$v\",\n";
  }
}
PERL
