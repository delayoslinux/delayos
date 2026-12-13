# 하는 일: 셸 스크립트가 보여 줄 글의 언어를 정해요. lt 에 한국어 문장과 영어 문장을 주면 맞는 쪽이 $LT에 들어가요.
# 부르는 곳: 실행하지 않고 source(.)로 불러 써요 (delay-edition, delay-medium, delay-update-notify, delay-cpu-opt 등 여러 스크립트).
# DelayOS: language of the texts that shell scripts show (notifications, dialogs, terminal output).
# Sourced, not run (POSIX sh and bash). docs/en/i18n.md
#
#   . /usr/lib/delayos/delay-lang.sh
#   lt "설치를 마쳤습니다" "Installation finished"; notify-send "DelayOS" "$LT"
#   lt "%s개를 지웠습니다" "Removed %s"; printf "$LT\n" "$n"
#   if [ "$DELAY_KO" = 1 ]; then ...Korean block...; fi
#
# The UI language: the first of DELAYOS_LANG, LANGUAGE, LC_ALL, LC_MESSAGES, LANG that is set and not C/POSIX
# (a Plasma session has e.g. LANGUAGE=ko:en_US; the first item counts); with none of them (a service started
# without a locale) LANG= of /etc/locale.conf; nothing at all: English, the default of DelayOS.
#   DELAY_LANG  the locale code, e.g. en_US, ko_KR, pt_BR
#   DELAY_KO    1 in a Korean session (the Korean source text is shown), else 0
#   DELAY_TR    the translation table of another language than English/Korean, if there is one:
#               /usr/share/delayos/i18n/<ll_CC>.json, <ll-CC>.json or <ll>.json (keys: the Korean source texts)
# lt KO EN sets $LT: Korean session -> KO; English -> EN with no process at all; another language -> its
# DELAY_TR entry for KO (one awk run), else EN.
# Source it before a script sets LC_ALL=C for its own parsing (C/POSIX values are skipped anyway).

if [ -z "${DELAY_LANG:-}" ]; then
  DELAY_LANG=
  for _dl_c in "${DELAYOS_LANG:-}" "${LANGUAGE:-}" "${LC_ALL:-}" "${LC_MESSAGES:-}" "${LANG:-}"; do
    _dl_c=${_dl_c%%:*}
    case $_dl_c in
      ""|C|C.*|POSIX) ;;
      *) DELAY_LANG=$_dl_c; break ;;
    esac
  done
  if [ -z "$DELAY_LANG" ] && [ -r /etc/locale.conf ]; then
    while IFS='=' read -r _dl_k _dl_c; do
      [ "$_dl_k" = LANG ] && DELAY_LANG=$_dl_c
    done < /etc/locale.conf
  fi
  DELAY_LANG=${DELAY_LANG#\"}; DELAY_LANG=${DELAY_LANG%%[.@\"]*}
  case $DELAY_LANG in ""|C|POSIX) DELAY_LANG=en_US ;; esac
  unset _dl_c _dl_k
fi
case $DELAY_LANG in ko*) DELAY_KO=1 ;; *) DELAY_KO=0 ;; esac
if [ -z "${DELAY_TR+x}" ]; then
  DELAY_TR=
  _dl_ll=${DELAY_LANG%%[_-]*}
  case $_dl_ll in
    ko|en) ;;
    *)
      # 주의(성능): 이걸 바꾸면 느려져요 — tr 로 바꾸면 이 파일을 읽는 스크립트마다 프로세스가 두 개씩 떠요 (한국어·영어가 아닌 언어에서).
      # every "_" becomes "-" (pt_BR -> pt-BR) with parameter expansion, which POSIX sh has too; this was
      # printf | tr, two processes in every script that sources this file (expected: 2 forks less each)
      _dl_d=$DELAY_LANG
      while :; do case $_dl_d in *_*) _dl_d=${_dl_d%%_*}-${_dl_d#*_} ;; *) break ;; esac; done
      for _dl_c in "$DELAY_LANG" "$_dl_d" "$_dl_ll"; do
        if [ -r "/usr/share/delayos/i18n/$_dl_c.json" ]; then DELAY_TR=/usr/share/delayos/i18n/$_dl_c.json; break; fi
      done
      ;;
  esac
  unset _dl_c _dl_ll _dl_d
fi

lt() {
  if [ "$DELAY_KO" = 1 ]; then
    LT=$1
  elif [ -n "$DELAY_TR" ]; then
    LT=$(DELAY_K=$1 awk '
      BEGIN { k = ENVIRON["DELAY_K"]; gsub(/\\/, "\\\\", k); gsub(/"/, "\\\"", k); gsub(/\n/, "\\n", k); gsub(/\t/, "\\t", k)
              p = "\"" k "\": \"" }
      { s = $0; sub(/^[ \t]+/, "", s)
        if (index(s, p) == 1) {
          v = substr(s, length(p) + 1); sub(/",?[ \t\r]*$/, "", v)
          out = ""
          while ((i = index(v, "\\")) > 0) {
            c = substr(v, i + 1, 1)
            out = out substr(v, 1, i - 1) (c == "n" ? "\n" : c == "t" ? "\t" : c)
            v = substr(v, i + 2)
          }
          printf "%s", out v; found = 1; exit
        } }
      END { if (!found) exit 1 }' "$DELAY_TR") || LT=$2
  else
    LT=$2
  fi
}
