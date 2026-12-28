#!/usr/bin/env bash

set -e
set -x

source "$( dirname "$0" )/common.sh"

# Bound stalled transfers and package-manager lock waits on hosted runners.
apt_get() {
	sudo env DEBIAN_FRONTEND=noninteractive apt-get \
		-o Acquire::Retries=2 \
		-o Acquire::http::Timeout=30 \
		-o Acquire::https::Timeout=30 \
		-o DPkg::Lock::Timeout=60 \
		"$@"
}

echo "Refreshing Ubuntu package indexes"
apt_get update

# Both runner architectures build native binaries. The next workflow step
# supplies Qt (including Multimedia) so only install its system dependencies.
echo "Installing native build and test dependencies"
apt_get install -y --no-install-recommends \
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
