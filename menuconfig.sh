#!/bin/sh
# menuconfig.sh - interactive ReactOS build configuration (OpenWrt/kconfig
# style). The host tool is built in the source tree, while selections and the
# generated CMake fragment are owned by one output tree.

REACTOS_SOURCE_DIR=$(cd "$(dirname "$0")" && pwd -P)
REACTOS_START_DIR=$(pwd -P)
REACTOS_DEFAULT_BUILD_DIR="$REACTOS_SOURCE_DIR/output-Clang-amd64-debug"

LNTCONFIG_DIR="$REACTOS_SOURCE_DIR/.lntconfig"
LNTCONFIG_BIN="$LNTCONFIG_DIR/lntconfig"
LNTCONFIG_BUILD="$REACTOS_SOURCE_DIR/sdk/tools/lntconfig/build.sh"
LNTCONFIG_DEF="$REACTOS_SOURCE_DIR/sdk/cmake/lntconfig.def"

# Trees configured before lntconfig was named keep their state in .rosconfig.
lntconfig_migrate_dir() {
	[ -d "$1/.rosconfig" ] && [ ! -e "$1/.lntconfig" ] || return 0
	mv "$1/.rosconfig" "$1/.lntconfig" || return 1
	rm -f "$1/.lntconfig/rosconfig" "$1/.lntconfig/rosconfig.exe" "$1/.lntconfig/rosconfig.compiler" \
		"$1"/.lntconfig/rosconfig*.o "$1"/.lntconfig/rosconfig*.obj
	if [ -f "$1/.lntconfig/overrides.cmake" ]; then
		sed 's/ROSCONFIG_/LNTCONFIG_/g' "$1/.lntconfig/overrides.cmake" > "$1/.lntconfig/overrides.cmake.new" &&
			mv "$1/.lntconfig/overrides.cmake.new" "$1/.lntconfig/overrides.cmake"
	fi
}
lntconfig_migrate_dir "$REACTOS_SOURCE_DIR"
lntconfig_migrate_dir "$REACTOS_START_DIR"

fail() {
	echo "menuconfig.sh: $*" >&2
	exit 1
}

usage() {
	echo "Usage: ./menuconfig.sh [--build-dir <output-directory>] [--self-test]" >&2
	echo "Default build directory: $REACTOS_DEFAULT_BUILD_DIR" >&2
	exit 2
}

lntconfig_file_get() {
	[ -f "$1" ] || return 0
	sed -n "s/^$2=//p" "$1" | head -n 1
}

cmake_cache_get() {
	[ -f "$1" ] || return 0
	sed -n "s/^$2:[^=]*=//p" "$1" | head -n 1
}

infer_build_identity() {
	INFERRED_ARCH=
	INFERRED_BUILD_TYPE=
	INFERRED_TOOLCHAIN=
	BUILD_TARGET=

	BUILD_NAME=$(basename "$1")
	BUILD_NAME=${BUILD_NAME%-docker}
	BUILD_NAME=${BUILD_NAME%-sln}
	case "$BUILD_NAME" in
		output-Clang-*)
			INFERRED_TOOLCHAIN=clang
			BUILD_TARGET=${BUILD_NAME#output-Clang-}
			;;
		output-GCC-*|output-MinGW-*)
			INFERRED_TOOLCHAIN=gcc
			BUILD_TARGET=${BUILD_NAME#output-GCC-}
			BUILD_TARGET=${BUILD_TARGET#output-MinGW-}
			;;
		output-VS-*|output-MSVC-*)
			INFERRED_TOOLCHAIN=msvc
			BUILD_TARGET=${BUILD_NAME#output-VS-}
			BUILD_TARGET=${BUILD_TARGET#output-MSVC-}
			;;
		*)
			return
			;;
	esac

	case "$BUILD_TARGET" in
		*-debug)
			INFERRED_ARCH=${BUILD_TARGET%-debug}
			INFERRED_BUILD_TYPE=Debug
			;;
		*-release)
			INFERRED_ARCH=${BUILD_TARGET%-release}
			INFERRED_BUILD_TYPE=Release
			;;
	esac
	case "$INFERRED_ARCH" in
		amd64|i386|arm64|arm|riscv64|loongarch64|ppc) ;;
		*)
			INFERRED_ARCH=
			INFERRED_BUILD_TYPE=
			INFERRED_TOOLCHAIN=
			;;
	esac
}

[ -x "$LNTCONFIG_BUILD" ] || fail "missing $LNTCONFIG_BUILD"
"$LNTCONFIG_BUILD" "$LNTCONFIG_DIR" "$LNTCONFIG_BIN" || fail "failed to build the lntconfig tool"

if [ "$#" -eq 1 ] && [ "$1" = "--self-test" ]; then
	exec "$LNTCONFIG_BIN" --self-test
fi
[ "$#" -eq 0 ] || [ "$#" -eq 2 ] || usage

if [ "$#" -eq 2 ]; then
	[ "$1" = "--build-dir" ] || usage
	case "$2" in
		/*) BUILD_DIR=$2 ;;
		*) BUILD_DIR="$REACTOS_START_DIR/$2" ;;
	esac
else
	case "$(basename "$REACTOS_START_DIR")" in
		output-*) BUILD_DIR=$REACTOS_START_DIR ;;
		*) BUILD_DIR=$REACTOS_DEFAULT_BUILD_DIR ;;
	esac
fi

[ ! -e "$BUILD_DIR" ] || [ -d "$BUILD_DIR" ] || fail "build path is not a directory: $BUILD_DIR"
if [ -d "$BUILD_DIR" ]; then
	BUILD_DIR=$(cd "$BUILD_DIR" && pwd -P)
fi
[ "$BUILD_DIR" != "$REACTOS_SOURCE_DIR" ] || fail "run from an output directory or pass --build-dir output-<toolchain>-<arch>-<type>"

lntconfig_migrate_dir "$BUILD_DIR"

LNTCONFIG_STATE_DIR="$BUILD_DIR/.lntconfig"
LNTCONFIG_CACHE="$LNTCONFIG_STATE_DIR/config.cache"
LNTCONFIG_OVERRIDES="$LNTCONFIG_STATE_DIR/overrides.cmake"
CMAKE_CACHE="$BUILD_DIR/CMakeCache.txt"

infer_build_identity "$BUILD_DIR"

ARCH=$(cmake_cache_get "$CMAKE_CACHE" ARCH)
[ -n "$ARCH" ] || ARCH=$(lntconfig_file_get "$LNTCONFIG_CACHE" ARCH)
[ -n "$ARCH" ] || ARCH=$INFERRED_ARCH
case "$ARCH" in
	amd64|i386|arm64|arm|riscv64|loongarch64|ppc) ;;
	*) fail "cannot determine a valid target architecture for $BUILD_DIR" ;;
esac

BUILD_TYPE=$(cmake_cache_get "$CMAKE_CACHE" CMAKE_BUILD_TYPE)
[ -n "$BUILD_TYPE" ] || BUILD_TYPE=$(lntconfig_file_get "$LNTCONFIG_CACHE" BUILD_TYPE)
[ -n "$BUILD_TYPE" ] || BUILD_TYPE=$INFERRED_BUILD_TYPE
case "$BUILD_TYPE" in
	Debug|Release) ;;
	*) fail "cannot determine Debug or Release configuration for $BUILD_DIR" ;;
esac

TOOLCHAIN_FILE=$(cmake_cache_get "$CMAKE_CACHE" CMAKE_TOOLCHAIN_FILE)
case "$TOOLCHAIN_FILE" in
	*toolchain-clang.cmake) TOOLCHAIN=clang ;;
	*toolchain-gcc.cmake) TOOLCHAIN=gcc ;;
	*toolchain-msvc.cmake) TOOLCHAIN=msvc ;;
	*) TOOLCHAIN=$(lntconfig_file_get "$LNTCONFIG_CACHE" TOOLCHAIN) ;;
esac
[ -n "$TOOLCHAIN" ] || TOOLCHAIN=$INFERRED_TOOLCHAIN
case "$TOOLCHAIN" in
	clang|gcc|msvc) ;;
	*) fail "cannot determine the toolchain for $BUILD_DIR" ;;
esac

if [ ! -d "$BUILD_DIR" ]; then
	echo "Creating output configuration directory: $BUILD_DIR"
	mkdir -p "$BUILD_DIR" || fail "could not create output directory: $BUILD_DIR"
	BUILD_DIR=$(cd "$BUILD_DIR" && pwd -P)
	lntconfig_migrate_dir "$BUILD_DIR"
	LNTCONFIG_STATE_DIR="$BUILD_DIR/.lntconfig"
	LNTCONFIG_CACHE="$LNTCONFIG_STATE_DIR/config.cache"
	LNTCONFIG_OVERRIDES="$LNTCONFIG_STATE_DIR/overrides.cmake"
fi

MENU_DIR=$(mktemp -d "${TMPDIR:-/tmp}/libernt-menuconfig.XXXXXX") || fail "could not create a temporary menuconfig directory"
MENU_CACHE="$MENU_DIR/config.cache"
trap 'rm -rf "$MENU_DIR"' 0 1 2 3 15
if [ -f "$LNTCONFIG_CACHE" ]; then
	cp "$LNTCONFIG_CACHE" "$MENU_CACHE" || fail "could not prepare the menuconfig cache"
fi
"$LNTCONFIG_BIN" --def "$LNTCONFIG_DEF" --cache "$MENU_CACHE" --defaults --set "ARCH=$ARCH" --set "TOOLCHAIN=$TOOLCHAIN" --set "BUILD_TYPE=$BUILD_TYPE" || fail "could not initialize the menuconfig cache"

"$LNTCONFIG_BIN" --def "$LNTCONFIG_DEF" --cache "$MENU_CACHE" --menu
menu_status=$?
if [ "$menu_status" -ne 0 ]; then
	[ "$menu_status" -eq 130 ] && echo "menuconfig.sh: cancelled; configuration was not regenerated." >&2
	exit "$menu_status"
fi

MENU_ARCH=$(lntconfig_file_get "$MENU_CACHE" ARCH)
MENU_TOOLCHAIN=$(lntconfig_file_get "$MENU_CACHE" TOOLCHAIN)
MENU_BUILD_TYPE=$(lntconfig_file_get "$MENU_CACHE" BUILD_TYPE)
if [ "$MENU_ARCH" != "$ARCH" ] || [ "$MENU_TOOLCHAIN" != "$TOOLCHAIN" ] || [ "$MENU_BUILD_TYPE" != "$BUILD_TYPE" ]; then
	case "$MENU_ARCH" in
		amd64|i386|arm64|arm|riscv64|loongarch64|ppc) ;;
		*) fail "menuconfig selected an unsupported architecture: $MENU_ARCH" ;;
	esac
	case "$MENU_TOOLCHAIN" in
		clang) MENU_ENVIRONMENT=Clang ;;
		gcc) MENU_ENVIRONMENT=GCC ;;
		msvc) MENU_ENVIRONMENT=VS ;;
		*) fail "menuconfig selected an unsupported toolchain: $MENU_TOOLCHAIN" ;;
	esac
	case "$MENU_BUILD_TYPE" in
		Debug) MENU_TYPE_SUFFIX=debug ;;
		Release) MENU_TYPE_SUFFIX=release ;;
		*) fail "menuconfig selected an unsupported build type: $MENU_BUILD_TYPE" ;;
	esac
	ARCH=$MENU_ARCH
	TOOLCHAIN=$MENU_TOOLCHAIN
	BUILD_TYPE=$MENU_BUILD_TYPE
	BUILD_DIR="$(dirname "$BUILD_DIR")/output-$MENU_ENVIRONMENT-$ARCH-$MENU_TYPE_SUFFIX"
	LNTCONFIG_STATE_DIR="$BUILD_DIR/.lntconfig"
	LNTCONFIG_CACHE="$LNTCONFIG_STATE_DIR/config.cache"
	LNTCONFIG_OVERRIDES="$LNTCONFIG_STATE_DIR/overrides.cmake"
	CMAKE_CACHE="$BUILD_DIR/CMakeCache.txt"
	CACHED_ARCH=$(cmake_cache_get "$CMAKE_CACHE" ARCH)
	[ -z "$CACHED_ARCH" ] || [ "$CACHED_ARCH" = "$ARCH" ] || fail "$BUILD_DIR is configured for $CACHED_ARCH, not $ARCH"
	echo "The selected target is built in $BUILD_DIR."
fi

mkdir -p "$LNTCONFIG_STATE_DIR" || fail "could not create $LNTCONFIG_STATE_DIR"
cp "$MENU_CACHE" "$LNTCONFIG_CACHE" || fail "could not store the menuconfig selections in $LNTCONFIG_CACHE"
rm -rf "$MENU_DIR"
trap - 0 1 2 3 15
"$LNTCONFIG_BIN" --def "$LNTCONFIG_DEF" --cache "$LNTCONFIG_CACHE" --defaults --set "ARCH=$ARCH" --set "TOOLCHAIN=$TOOLCHAIN" --set "BUILD_TYPE=$BUILD_TYPE" || fail "could not write $LNTCONFIG_CACHE"
"$LNTCONFIG_BIN" --def "$LNTCONFIG_DEF" --cache "$LNTCONFIG_CACHE" --generate "$LNTCONFIG_OVERRIDES" || fail "could not write $LNTCONFIG_OVERRIDES"

echo ""
echo "Configuration stored in $LNTCONFIG_CACHE."
echo "Re-run configure.sh for this output tree to apply these settings"
echo "(command-line flags and -D options still take precedence)."
