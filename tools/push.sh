#!/usr/bin/env bash
# Upload files to /SD/facey64 on a C64 Ultimate (Git Bash or Linux).
#
# usage: push.sh [--run] [file...]    default files: hello.wav play.prg
#   --run    start the last .prg after uploading
#   C64U_IP  overrides the address
#   password is read from ~/c64.pwd
set -euo pipefail

ip="${C64U_IP:-10.0.0.89}"
run=0
if [[ "${1:-}" == "--run" ]]; then run=1; shift; fi
(( $# )) || set -- hello.wav play.prg
pw="$(tr -d '\r\n' < "$HOME/c64.pwd")"

# the password goes to curl on stdin, not on the command line
prg=""
for file in "$@"; do
    name="$(basename "$file")"
    printf 'user = "anonymous:%s"\n' "$pw" |
        curl -sS --fail -K - --ftp-create-dirs -T "$file" "ftp://$ip/SD/facey64/$name"
    echo "uploaded /SD/facey64/$name"
    [[ "$name" == *.prg ]] && prg="$name"
done

if (( run )) && [[ -n "$prg" ]]; then
    printf 'header = "X-Password: %s"\n' "$pw" |
        curl -sS --fail -K - -X PUT "http://$ip/v1/runners:run_prg?file=/SD/facey64/$prg"
    echo
fi
