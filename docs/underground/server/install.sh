#!/bin/bash
# Installs or updates the server on Ubuntu 24.04. Run it as: sudo ./install.sh
# Running it again with a newer package updates the program and keeps the game, its settings and its history.
set -euo pipefail
[ "$(id -u)" = 0 ] || { echo "Run it with sudo / Ejecútalo con sudo: sudo ./install.sh"; exit 1; }
HERE=$(cd "$(dirname "$0")" && pwd)
DATA=/var/lib/openttd
ask() { local answer; read -r -p "$1" answer </dev/tty; echo "$answer"; }

echo "== Programs / Programas"
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq --no-install-recommends libcurl4t64 libpng16-16t64 liblzma5 zlib1g libgomp1 python3 ffmpeg iproute2 >/dev/null

echo "== Game / Juego"
id openttd >/dev/null 2>&1 || useradd --system --home-dir "$DATA" --shell /usr/sbin/nologin openttd
systemctl stop openttd openttd-backoffice 2>/dev/null || true
rm -rf /opt/openttd.new
cp -r "$HERE/game" /opt/openttd.new
cp -r "$HERE/backoffice" /opt/openttd.new/backoffice
install -m 755 "$HERE/start.sh" /opt/openttd.new/start.sh
chmod 755 /opt/openttd.new/openttd
chown -R root:root /opt/openttd.new
rm -rf /opt/openttd.old
[ ! -d /opt/openttd ] || mv /opt/openttd /opt/openttd.old
mv /opt/openttd.new /opt/openttd
install -d -o openttd -g openttd -m 750 "$DATA"
install -d -o openttd -g openttd "$DATA/backoffice" "$DATA/save"

if [ ! -f "$DATA/openttd.cfg" ]; then
	name=$(ask "Name of the server / Nombre del servidor: ")
	password=$(ask "Password to join, empty for none / Clave para jugar, vacía si no quieres: ")
	size=$(ask "Map size 1024, 2048 or 4096 / Tamaño del mapa [2048]: ")
	case "$size" in 1024) log=10;; 4096) log=12;; *) log=11;; esac
	sed "s/^map_x = .*/map_x = $log/; s/^map_y = .*/map_y = $log/" "$HERE/openttd.cfg" > "$DATA/openttd.cfg"
	printf '[version]\nini_version = 8\n\n[network]\nserver_name = "%s"\nclient_name = Server\n' "${name//\"/}" > "$DATA/private.cfg"
	printf '[version]\nini_version = 8\n\n[network]\nserver_password = "%s"\n' "${password//\"/}" > "$DATA/secrets.cfg"
	chown openttd:openttd "$DATA"/*.cfg
	chmod 600 "$DATA"/*.cfg
fi
if [ ! -f "$DATA/backoffice/data/users.json" ]; then
	echo "== User of the backoffice / Usuario de la página"
	user=$(ask "Name / Nombre [admin]: ")
	until runuser -u openttd -- env PYTHONDONTWRITEBYTECODE=1 python3 /opt/openttd/backoffice/backoffice.py --game "$DATA" --set-user "${user:-admin}" </dev/tty; do :; done
fi

echo "== Services / Servicios"
install -m 644 "$HERE/openttd.service" "$HERE/openttd-backoffice.service" /etc/systemd/system/
systemctl daemon-reload
systemctl enable -q openttd openttd-backoffice

if [ ! -f "$DATA/.domain" ]; then
	echo "== Page / Página"
	echo "The page needs a domain that points to this server, to have HTTPS."
	echo "La página necesita un dominio que apunte a este servidor, para tener HTTPS."
	domain=$(ask "Domain, empty for none / Dominio, vacío si no tienes: ")
	[[ "$domain" =~ ^[A-Za-z0-9.-]+$ ]] || domain=
	echo "$domain" > "$DATA/.domain"
	if [ -n "$domain" ]; then
		if ! command -v caddy >/dev/null && ss -Hltn '( sport = :80 or sport = :443 )' | grep -q .; then
			# Another web server is at work here: leave it alone.
			echo "This computer already has a web server. Add the site to it, passing it on to http://127.0.0.1:8080"
			echo "with the headers X-Forwarded-For and X-Forwarded-Proto. See README.txt."
			echo "Ya hay un servidor web. Agrégale el sitio, apuntando a http://127.0.0.1:8080 (ver LEEME.txt)."
		else
			had_caddy=1
			command -v caddy >/dev/null || { had_caddy=; apt-get install -y -qq --no-install-recommends caddy >/dev/null; }
			# Only the page of the example is replaced; sites of others are kept.
			[ -n "$had_caddy" ] || : > /etc/caddy/Caddyfile
			printf '%s {\n\tencode gzip\n\treverse_proxy 127.0.0.1:8080\n}\n' "$domain" > /etc/caddy/openttd.caddy
			grep -q 'openttd.caddy' /etc/caddy/Caddyfile || printf '\nimport /etc/caddy/openttd.caddy\n' >> /etc/caddy/Caddyfile
			systemctl enable -q caddy
			systemctl restart caddy
		fi
	fi
fi
domain=$(cat "$DATA/.domain")

echo "== Firewall / Cortafuegos"
# Only add what the game needs. A firewall that is off stays off: turning it on could close ports of other programs.
if command -v ufw >/dev/null && ufw status | grep -q '^Status: active'; then
	ufw allow 3979/tcp >/dev/null
	ufw allow 3979/udp >/dev/null
	[ -z "$domain" ] || { ufw allow 80/tcp >/dev/null; ufw allow 443/tcp >/dev/null; }
	echo "Opened / Abiertos: 3979${domain:+, 80, 443}"
else
	echo "The firewall (ufw) is off; nothing was changed. / El cortafuegos (ufw) está apagado; no se cambió nada."
fi

systemctl start openttd-backoffice openttd
address=$(hostname -I | awk '{print $1}')
echo
echo "Ready / Listo. Players join / Los jugadores entran a: $address:3979"
if [ -n "$domain" ]; then
	echo "Backoffice: https://$domain"
else
	echo "Backoffice, from your computer / desde tu computador:"
	echo "  ssh -L 8080:127.0.0.1:8080 ${SUDO_USER:-root}@$address"
	echo "  http://127.0.0.1:8080"
fi
