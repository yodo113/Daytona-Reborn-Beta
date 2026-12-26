#!/bin/sh
set -eu
umask 077
D=$(mktemp -d)
trap 'rm -f "$D/key" "$D/cert" "$D/config"; rmdir "$D"' EXIT
cat > "$D/config" <<'EOT'
[req]
distinguished_name=dn
x509_extensions=ext
prompt=no
[dn]
CN=relay.test
[ext]
subjectAltName=DNS:relay.test
basicConstraints=critical,CA:TRUE
EOT
"$2" req -x509 -newkey rsa:2048 -nodes -days 1 -config "$D/config" -keyout "$D/key" -out "$D/cert" >/dev/null 2>&1
"$1" "$D/cert" "$D/key"
