  # Only standard VGA. Real GPUs and safe graphics retain the normal boot path.
  case " $(cat /proc/cmdline) " in
    *" nomodeset "*|*" plymouth.enable=0 "*|*" bochs.modeset=0 "*) ;;
    *" splash "*)
      for card in /sys/bus/pci/devices/*/modalias; do
        [ -r "$card" ] || continue
        read -r alias < "$card" || continue
        case "$alias" in
          pci:v00001234d00001111sv*|pci:v00004321d00001111sv*)
            insmod /usr/lib/delay-bochs.ko 2>/dev/null || :
            break ;;
        esac
      done ;;
  esac