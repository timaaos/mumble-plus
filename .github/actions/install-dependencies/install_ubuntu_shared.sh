#!/usr/bin/env bash

set -e
set -x

source "$( dirname "$0" )/common.sh"

# Bound stalled transfers and package-manager lock waits on hosted runners.
apt_sources=()
apt_get() {
	local limit=$1
	shift
	sudo env DEBIAN_FRONTEND=noninteractive timeout --kill-after=15s "$limit" apt-get "${apt_sources[@]}" \
		-o Acquire::Retries=2 \
		-o Acquire::http::Timeout=30 \
		-o Acquire::https::Timeout=30 \
		-o DPkg::Lock::Timeout=60 \
		"$@"
}

# A slow mirror can keep sending data without ever hitting the HTTP timeout.
# Only interrupt downloads. APT reuses completed archives on the second pass.
install_packages() {
	if ! apt_get 2m update || ! apt_get 4m install --download-only "$@"; then
		echo "::warning::Retrying Ubuntu downloads using the main archive"
		sources=$(mktemp -d)
		trap 'rm -rf "$sources"' EXIT
		chmod 755 "$sources"
		mirror=archive.ubuntu.com/ubuntu
		if [[ $(dpkg --print-architecture) == arm64 ]]; then
			mirror=ports.ubuntu.com/ubuntu-ports
		fi
		for file in /etc/apt/sources.list /etc/apt/sources.list.d/*.{sources,list}; do
			[[ -f "$file" ]] || continue
			sed -E "s#https?://azure[.]archive[.]ubuntu[.]com/ubuntu(-ports)?#https://$mirror#g" "$file" > "$sources/${file##*/}"
		done
		apt_sources=(-o Dir::Etc::sourcelist=- -o "Dir::Etc::sourceparts=$sources")
		apt_get 2m update
		apt_get 7m install --download-only "$@"
	fi
	apt_get 0 install --no-download "$@"
}

# Both runner architectures build native binaries. The next workflow step
# supplies Qt (including Multimedia) so only install its system dependencies.
echo "Installing native build and test dependencies"
install_packages -y --no-install-recommends \
	"${MUMBLE_CC:-gcc}" "${MUMBLE_CXX:-g++}" \
	build-essential \
	ninja-build \
	pkg-config \
	ffmpeg \
	libavcodec-dev \
	libavutil-dev \
	libswscale-dev \
	libx11-xcb1 \
	libxkbcommon-dev \
	libgl1-mesa-dev \
	libxkbcommon-x11-0 \
	libxcb-icccm4 \
	libxcb-keysyms1 \
	libxcb-shape0 \
	libxcb-xinerama0 \
	libwayland-client0 \
	libwayland-cursor0 \
	libwayland-egl1 \
	weston \
	libxcb-cursor0 \
	xvfb \
	xauth \
	libboost-dev \
	libssl-dev \
	libprotobuf-dev \
	python3-protobuf \
	protobuf-compiler \
	libprotoc-dev \
	libcap-dev \
	libxi-dev \
	libasound2-dev \
	libasound2-plugins \
	libogg-dev \
	libsndfile1-dev \
	libgif-dev \
	libopus-dev \
	libspeechd-dev \
	libavahi-compat-libdnssd-dev \
	libzeroc-ice-dev \
	zsync \
	appstream \
	libpoco-dev \
	nlohmann-json3-dev \
	libcli11-dev \
	libmysqlclient-dev \
	libpq-dev \
	libsoci-dev \
	libutfcpp-dev \
	libsqlite3-dev

echo "Configuring test databases"
# MySQL and PostgreSQL are pre-installed on GitHub-hosted runners.
# Set them up for the Mumble tests
echo -e "[mysqld]\nlog-bin-trust-function-creators = 1" | sudo tee -a /etc/mysql/my.cnf

sudo systemctl enable mysql.service
sudo systemctl start mysql.service

sudo systemctl enable postgresql.service
sudo systemctl start postgresql.service

configure_database_tables "mysql" "postgresql"
