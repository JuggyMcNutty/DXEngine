# The Xbox 360's answer to --version, which no launcher there can ask the
# engine (one title runs at a time): written beside DXEngine.xex as the
# engine prints it -- "DXEngine <version>" and "features: <list>" -- from
# the version header the build wrote and GameApp.cpp's Features, for
# DXLauncher's title to read in its place (its platform/xbox360/process.c).
# cmake -DHEADER=<dxe_version.h> -DSOURCE=<GameApp.cpp> -DOUT=<file> -P
file(STRINGS "${HEADER}" version_line REGEX "#define DXE_VERSION ")
string(REGEX REPLACE ".*#define DXE_VERSION \"([^\"]*)\".*" "\\1" version "${version_line}")
file(STRINGS "${SOURCE}" features_line REGEX "static const char\\* const Features = ")
string(REGEX REPLACE ".*Features = \"([^\"]*)\".*" "\\1" features "${features_line}")
if(NOT version OR NOT features)
	message(FATAL_ERROR "no DXE_VERSION in ${HEADER} or no Features in ${SOURCE}")
endif()
file(WRITE "${OUT}" "DXEngine ${version}\nfeatures: ${features}\n")
