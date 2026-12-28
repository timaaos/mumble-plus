#!/usr/bin/env bash

set -e
set -x

os=$1
build_type=$2
arch=$3

# Turn variables into lowercase
os="${os,,}"
# only consider name up to the hyphen
os=$(echo "$os" | sed 's/-.*//')
build_type="${build_type,,}"
arch="${arch,,}"


OS_SPECIFIC_CMAKE_OPTIONS="-Dvideo=ON -Dvideo-codec=ON"

if ! [[ "$build_type" = "static" ]]; then
	OS_SPECIFIC_CMAKE_OPTIONS="$OS_SPECIFIC_CMAKE_OPTIONS -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=cmake/mumble_dependency_provider.cmake"
fi

case "$os" in
	"ubuntu")
		if [[ -n "$QT_ROOT_DIR" ]]; then
			OS_SPECIFIC_CMAKE_OPTIONS="$OS_SPECIFIC_CMAKE_OPTIONS -DQt6_DIR=$QT_ROOT_DIR/lib/cmake/Qt6"
		fi
		OS_SPECIFIC_CMAKE_OPTIONS="$OS_SPECIFIC_CMAKE_OPTIONS -Ddatabase-sqlite-tests=ON"
		OS_SPECIFIC_CMAKE_OPTIONS="$OS_SPECIFIC_CMAKE_OPTIONS -Ddatabase-mysql-tests=ON"
		OS_SPECIFIC_CMAKE_OPTIONS="$OS_SPECIFIC_CMAKE_OPTIONS -Ddatabase-postgresql-tests=ON"
		;;
	"windows")
		if ! [[ "$arch" = "x86_64" ]]; then
			echo "Unsupported architecture '$arch'"
			exit 1
		fi

		eval "$( "C:/vcvars-bash/vcvarsall.sh" x64 )"

		PATH="$PATH:/C/WixSharp"
		echo "PATH=$(cygpath --windows --path "$PATH")" >> "$GITHUB_ENV"

		OS_SPECIFIC_CMAKE_OPTIONS="$OS_SPECIFIC_CMAKE_OPTIONS -Ddatabase-sqlite-tests=ON"
		OS_SPECIFIC_CMAKE_OPTIONS="$OS_SPECIFIC_CMAKE_OPTIONS -Ddatabase-mysql-tests=ON"
		OS_SPECIFIC_CMAKE_OPTIONS="$OS_SPECIFIC_CMAKE_OPTIONS -Ddatabase-postgresql-tests=OFF"
		OS_SPECIFIC_CMAKE_OPTIONS="$OS_SPECIFIC_CMAKE_OPTIONS -Dpackaging=ON"
		OS_SPECIFIC_CMAKE_OPTIONS="$OS_SPECIFIC_CMAKE_OPTIONS -Dasio=ON"
		OS_SPECIFIC_CMAKE_OPTIONS="$OS_SPECIFIC_CMAKE_OPTIONS -Dg15=ON"

		if [[ "$MUMBLE_SKIP_MSI_REBUILD" = "ON" ]]; then
			OS_SPECIFIC_CMAKE_OPTIONS="$OS_SPECIFIC_CMAKE_OPTIONS -Dskip-msi-rebuild=ON"
		fi

		if [[ -n "$MUMBLE_USE_ELEVATION" ]]; then
			OS_SPECIFIC_CMAKE_OPTIONS="$OS_SPECIFIC_CMAKE_OPTIONS -Delevation=ON"
		fi
		;;
	"macos")
		OS_SPECIFIC_CMAKE_OPTIONS="$OS_SPECIFIC_CMAKE_OPTIONS -Ddatabase-sqlite-tests=ON"
		OS_SPECIFIC_CMAKE_OPTIONS="$OS_SPECIFIC_CMAKE_OPTIONS -Ddatabase-mysql-tests=OFF"
		OS_SPECIFIC_CMAKE_OPTIONS="$OS_SPECIFIC_CMAKE_OPTIONS -Ddatabase-postgresql-tests=ON"
		OS_SPECIFIC_CMAKE_OPTIONS="$OS_SPECIFIC_CMAKE_OPTIONS -DCMAKE_OSX_ARCHITECTURES=$arch"
		;;
	*)
		echo "OS $os is not supported"
		exit 1
		;;
esac


buildDir="${GITHUB_WORKSPACE}/build"

mkdir -p "$buildDir"

cd "$buildDir"

vcpkg_options=()
if [[ "$build_type" = "static" ]]; then
    vcpkg_options=(
        "-DPKG_CONFIG_ARGN=--static"
        "-DCMAKE_TOOLCHAIN_FILE=$MUMBLE_ENVIRONMENT_DIR/scripts/buildsystems/vcpkg.cmake"
        "-DVCPKG_TARGET_TRIPLET=$MUMBLE_VCPKG_TRIPLET"
        "-DIce_HOME=$MUMBLE_ENVIRONMENT_DIR/installed/$MUMBLE_VCPKG_TRIPLET"
    )
fi

gif_options=()
if [[ -n "$GIF_LIBRARY" ]]; then
    gif_options+=("-DGIF_INCLUDE_DIR=$GIF_INCLUDE_DIR" "-DGIF_LIBRARY=$GIF_LIBRARY")
fi
cmake -G Ninja \
	  -S "$GITHUB_WORKSPACE" \
	  -DCMAKE_BUILD_TYPE=$BUILD_TYPE \
	  -DBUILD_NUMBER=$MUMBLE_BUILD_NUMBER \
	  -DCMAKE_C_COMPILER=$MUMBLE_CC \
	  -DCMAKE_CXX_COMPILER=$MUMBLE_CXX \
	  $OS_SPECIFIC_CMAKE_OPTIONS \
	  "${gif_options[@]}" \
	  $CMAKE_OPTIONS \
      -DCMAKE_UNITY_BUILD=ON \
	  -Ddisplay-install-paths=ON \
	  $ADDITIONAL_CMAKE_OPTIONS \
	  "${vcpkg_options[@]}"

# Actually build
cmake --build . --config $BUILD_TYPE

if [[ "$os" = "macos" ]]; then
	# Build the .dmg file
	cd ..
	RELEASE_VERSION="$(./scripts/mumble-version.py).${MUMBLE_BUILD_NUMBER}"
	./macx/scripts/osxdist.py --version ${RELEASE_VERSION} --source-dir . --binary-dir "$buildDir"
fi
