#!/bin/bash
# systemd-sleep hook: queue camera recovery after resume without blocking it.
[ "${1:-}" = "post" ] || exit 0
case "${2:-}" in
    suspend|hibernate|hybrid-sleep|suspend-then-hibernate) ;;
    *) exit 0 ;;
esac
/usr/bin/systemctl --no-block start acer-camera-resume.service >/dev/null 2>&1 || true
exit 0
