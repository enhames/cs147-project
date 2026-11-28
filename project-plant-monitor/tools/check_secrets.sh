#!/usr/bin/env bash
# Pre-push security check: ensures no secrets or setInsecure() exist in tracked files.
# Usage: bash tools/check_secrets.sh
set -u
found=0

for label in "Wi-Fi password" "MQTT password" "MQTT username"; do
  read -r -s -p "$label (Enter to skip): " value </dev/tty; echo
  [ -z "$value" ] && continue
  if git grep -n -I -F -e "$value" -- . ; then
    echo "FOUND $label in a tracked file above. Remove it before pushing."
    found=1
  fi
done

if git grep -n -I -e 'setInsecure' -- 'src/*' 'include/*' ; then
  echo "FOUND setInsecure(): broker certificate must be verified with setCACert()."
  found=1
fi

if git ls-files --error-unmatch flows_cred.json >/dev/null 2>&1; then
  echo "FOUND tracked flows_cred.json: remove it from Git immediately."
  found=1
fi

[ $found -eq 0 ] && echo "OK: no secrets or setInsecure() found in tracked files."
exit $found
